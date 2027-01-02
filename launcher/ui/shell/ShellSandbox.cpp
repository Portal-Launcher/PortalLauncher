// SPDX-License-Identifier: GPL-3.0-only
#include "ShellSandbox.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ModFolderModel.h"
#include "sandbox/BoxKeeper.h"
#include "sandbox/BoxSession.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

using Sandbox::Place;

const QString kOpen = QStringLiteral("sandbox.open.");
const QString kAllow = QStringLiteral("sandbox.allow.");
constexpr int kMostAsked = 3;

bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

BaseInstance* byId(const QString& id)
{
    return APPLICATION->instances() ? APPLICATION->instances()->getInstanceById(id) : nullptr;
}

QString stored(const QString& instanceId, const char* key)
{
    BaseInstance* instance = byId(instanceId);
    return instance && instance->settings()->contains(key) ? instance->settings()->get(key).toString() : QString();
}

Sandbox::Places placesOf(const BaseInstance* instance)
{
    Sandbox::Places out = Sandbox::Places::here();
    out.data = APPLICATION->dataRoot();
    out.instance = instance->instanceRoot();
    out.game = instance->gameRoot();
    for (int i = 0; i < APPLICATION->instances()->count(); i++)
        out.instances.append(APPLICATION->instances()->at(i)->instanceRoot());
    return out;
}

// The mod by its own name, where its file is one of the instance's.
QString nameOfMod(BaseInstance* instance, const QString& file)
{
    auto* minecraft = qobject_cast<MinecraftInstance*>(instance);
    if (minecraft && !file.isEmpty()) {
        for (const Resource* mod : minecraft->loaderModList()->allResources()) {
            if (mod->fileinfo().fileName().compare(file, Qt::CaseInsensitive) == 0 && !mod->name().isEmpty())
                return mod->name();
        }
    }
    return file;
}

QString who(BaseInstance* instance, const QStringList& files)
{
    if (files.isEmpty())
        return GameSandbox::tr("Something in the game");
    const QString first = nameOfMod(instance, files.first());
    return files.size() == 1 ? first : GameSandbox::tr("%1 and %Ln more", "", static_cast<int>(files.size()) - 1).arg(first);
}

// The worst first.
int rank(Place place)
{
    switch (place) {
        case Place::SignIn:
            return 0;
        case Place::Browser:
            return 1;
        case Place::Startup:
            return 2;
        case Place::Discord:
            return 3;
        case Place::Steam:
            return 4;
        case Place::OtherInstance:
            return 6;
        case Place::Launcher:
            return 7;
        default:
            return 8;
    }
}

QString titleOf(Place place, const QString& path, const QString& mod)
{
    switch (place) {
        case Place::SignIn:
            return GameSandbox::tr("%1 tried to read a sign-in").arg(mod);
        case Place::Browser:
            return GameSandbox::tr("%1 tried to read a browser's files").arg(mod);
        case Place::Startup:
            return GameSandbox::tr("%1 tried to reach what starts with Windows").arg(mod);
        case Place::Discord:
            return GameSandbox::tr("%1 tried to read Discord's files").arg(mod);
        case Place::Steam:
            return GameSandbox::tr("%1 tried to read Steam's files").arg(mod);
        case Place::OtherInstance:
            return GameSandbox::tr("%1 tried to read another instance").arg(mod);
        case Place::Launcher:
            return GameSandbox::tr("%1 tried to read Portal's files").arg(mod);
        default:
            return GameSandbox::tr("%1 couldn't open %2").arg(mod, QFileInfo(path).fileName());
    }
}

QJsonArray written(BaseInstance* instance, const Sandbox::BoxSession::Said& said)
{
    struct Line {
        int rank;
        QJsonObject json;
    };
    QList<Line> lines;
    for (const auto& one : said.places) {
        const int place = rank(one.place);
        lines.append({ place, QJsonObject{ { "title", titleOf(one.place, one.path, who(instance, one.mods)) },
                                           { "detail", QDir::toNativeSeparators(one.path) },
                                           { "folder", one.folder },
                                           { "danger", place < 5 },
                                           { "known", !one.mods.isEmpty() } } });
    }
    for (qsizetype i = 0; i < said.programs.size(); i++) {
        const QString mod = said.programMods.value(i);
        lines.append({ 5, QJsonObject{ { "title", GameSandbox::tr("%1 tried to start %2").arg(who(instance, mod.isEmpty() ? QStringList() : QStringList{ mod }), said.programs.at(i)) },
                                       { "detail", GameSandbox::tr("Programs stay closed unless you allow them.") },
                                       { "danger", false },
                                       { "known", !mod.isEmpty() } } });
    }
    for (const quint16 port : said.ports) {
        lines.append({ 9, QJsonObject{ { "title", GameSandbox::tr("Something in the game wanted to talk to a program on this PC") },
                                       { "detail", GameSandbox::tr("Port %1").arg(port) },
                                       { "danger", false },
                                       { "known", false } } });
    }
    std::stable_sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.rank < b.rank; });
    QJsonArray out;
    for (const Line& line : std::as_const(lines))
        out.append(line.json);
    return out;
}

}  // namespace

GameSandbox::GameSandbox(QObject* parent) : QObject(parent)
{
    if (auto* app = App::current()) {
        connect(app, &App::toastActionTriggered, this, &GameSandbox::pressed);
        connect(app, &App::toastLeft, this, [this](const QString& key) { m_asked.remove(key); });
    }
    if (auto* notices = NoticeCentre::get())
        connect(notices, &NoticeCentre::acted, this, &GameSandbox::acted);
    // What was open for a sandbox nobody uses any more is closed again in a while.
    const auto keep = [this](const Setting&, const QVariant&) { Sandbox::Keeper::lookIn(60 * 1000); };
    if (const auto setting = APPLICATION->settings()->getSetting(QStringLiteral("Sandbox")))
        connect(setting.get(), &Setting::SettingChanged, this, keep);
}

GameSandbox* GameSandbox::get()
{
    static QPointer<GameSandbox> one;
    if (!one)
        one = new GameSandbox(APPLICATION);
    return one;
}

bool GameSandbox::offered() const
{
    return Sandbox::supported();
}

void GameSandbox::touch()
{
    m_revision++;
    emit changed();
}

QStringList GameSandbox::folders(const QString& instanceId) const
{
    return Sandbox::readFolders(stored(instanceId, "SandboxFolders"));
}

QString GameSandbox::allow(const QString& instanceId, const QString& folder)
{
    BaseInstance* instance = byId(instanceId);
    if (!instance || !instance->settings()->contains("SandboxFolders"))
        return {};
    // Where it really is: a link would say one thing and open another.
    const QString real = QFileInfo(folder).canonicalFilePath();
    if (real.isEmpty() || !QFileInfo(real).isDir())
        return tr("This folder is not there any more.");
    QString why;
    if (!Sandbox::mayAllow(real, placesOf(instance), &why))
        return why;
    QStringList all = folders(instanceId);
    if (std::any_of(all.cbegin(), all.cend(), [&real](const QString& one) { return Sandbox::isInside(real, one); }))
        return {};
    // A folder around one that was there makes that one needless.
    all.removeIf([&real](const QString& one) { return Sandbox::isInside(one, real); });
    all.append(real);
    instance->settings()->set("SandboxFolders", Sandbox::keepFolders(all));
    touch();
    return {};
}

void GameSandbox::forget(const QString& instanceId, const QString& folder)
{
    BaseInstance* instance = byId(instanceId);
    if (!instance || !instance->settings()->contains("SandboxFolders"))
        return;
    QStringList all = folders(instanceId);
    all.removeAll(folder);
    instance->settings()->set("SandboxFolders", Sandbox::keepFolders(all));
    touch();
}

QString GameSandbox::choose(const QString& instanceId)
{
    if (scripted())
        return {};
    const QString folder = QFileDialog::getExistingDirectory(nullptr, tr("Choose a folder the game may use"), QDir::homePath());
    return folder.isEmpty() ? QString() : allow(instanceId, folder);
}

QVariantList GameSandbox::stopped(const QString& instanceId) const
{
    QVariantList out;
    const QStringList given = folders(instanceId);
    const QJsonArray all = QJsonDocument::fromJson(stored(instanceId, "SandboxStopped").toUtf8()).array();
    for (const QJsonValue& value : all) {
        QVariantMap one = value.toObject().toVariantMap();
        const QString folder = one.value(QStringLiteral("folder")).toString();
        if (!folder.isEmpty() && std::any_of(given.cbegin(), given.cend(), [&folder](const QString& open) { return Sandbox::isInside(folder, open); }))
            continue;
        out.append(one);
    }
    return out;
}

void GameSandbox::playWithout(InstanceItem* item)
{
    if (item && item->library())
        item->library()->launchWithoutSandbox(item);
}

void GameSandbox::watch(BaseInstance* instance)
{
    auto* session = instance ? Sandbox::BoxSession::of(instance->id()) : nullptr;
    if (!session)
        return;
    connect(session, &Sandbox::BoxSession::wantsOpened, this, [this, id = instance->id()](const QString& what, const QString& mod) { wasAsked(id, what, mod); });
}

void GameSandbox::wasAsked(const QString& instanceId, const QString& what, const QString& mod)
{
    BaseInstance* instance = byId(instanceId);
    // A mod that keeps asking is not a reason to cover the window with messages.
    if (!instance || !App::current() || m_asked.size() >= kMostAsked)
        return;
    const QUrl url(what);
    const bool folder = url.isLocalFile();
    const QString shown = folder ? QDir::toNativeSeparators(url.toLocalFile()) : url.host();
    const QString key = kOpen + QString::number(++m_asking);
    m_asked.insert(key, url);
    App::current()->toastAction(QStringLiteral("info"),
                                (folder ? tr("%1 wants to open a folder") : tr("%1 wants to open a web page")).arg(mod.isEmpty() ? instance->name() : nameOfMod(instance, mod)), shown,
                                tr("Open"), key);
}

void GameSandbox::pressed(const QString& key)
{
    if (!key.startsWith(kOpen))
        return;
    const QUrl url = m_asked.take(key);
    if (url.isValid() && !scripted())
        QDesktopServices::openUrl(url);
}

void GameSandbox::over(const QString& instanceId)
{
    BaseInstance* instance = byId(instanceId);
    if (!instance || !Sandbox::supported() || !instance->settings()->contains("SandboxStopped"))
        return;
    auto* session = Sandbox::BoxSession::of(instanceId);
    if (!session) {
        invite(instance);
        return;
    }
    const QJsonArray list = written(instance, session->said());
    instance->settings()->set("SandboxStopped", list.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact)));
    touch();
    tell(instance, stopped(instanceId));
}

// One notice for a game, about the worst of it. The same again after the next game is old news.
void GameSandbox::tell(const BaseInstance* instance, const QVariantList& list)
{
    const QString key = QStringLiteral("sandbox.") + instance->id();
    QVariantList worth;
    for (const QVariant& one : list) {
        // Something that cannot be named and did no harm is on the instance's page, and no news.
        const QVariantMap map = one.toMap();
        if (map.value(QStringLiteral("danger")).toBool() || map.value(QStringLiteral("known")).toBool())
            worth.append(one);
    }
    if (worth.isEmpty()) {
        NoticeCentre::settle(key);
        return;
    }
    const QVariantMap first = worth.first().toMap();
    const bool danger = first.value(QStringLiteral("danger")).toBool();
    const QString folder = first.value(QStringLiteral("folder")).toString();
    QCryptographicHash stamp(QCryptographicHash::Sha1);
    for (const QVariant& one : std::as_const(worth))
        stamp.addData(one.toMap().value(QStringLiteral("title")).toString().toUtf8());

    Notices::Notice n;
    n.key = key;
    n.stamp = QString::fromLatin1(stamp.result().toHex());
    n.act = danger || !folder.isEmpty() ? Notices::Act::Fix : Notices::Act::See;
    n.weight = danger ? Notices::Weight::Now : Notices::Weight::Soon;
    n.icon = danger ? QStringLiteral("shield-alert") : QStringLiteral("shield");
    n.title = first.value(QStringLiteral("title")).toString();
    n.detail = danger ? tr("The sandbox stopped it in %1. If you don't know why it would, remove the mod.").arg(instance->name()) : tr("The sandbox stopped it in %1.").arg(instance->name());
    if (worth.size() > 1)
        n.detail += QLatin1Char(' ') + tr("%Ln more things were stopped.", "", static_cast<int>(worth.size()) - 1);
    n.page = QStringLiteral("instance");
    n.args = { { "id", instance->id() }, { "tab", "settings" }, { "setting", "sandbox" } };
    if (!danger && !folder.isEmpty() && worth.size() == 1) {
        n.button = tr("Allow folder");
        n.action = kAllow + instance->id() + QLatin1Char('|') + folder;
    } else {
        n.button = tr("Show");
    }
    n.at = QDateTime::currentMSecsSinceEpoch();
    NoticeCentre::tell(n);
}

void GameSandbox::acted(const QString& action, const QString& key)
{
    if (!action.startsWith(kAllow))
        return;
    const QString rest = action.mid(kAllow.size());
    const QString id = rest.section(QLatin1Char('|'), 0, 0);
    const QString folder = rest.section(QLatin1Char('|'), 1);
    const QString why = allow(id, folder);
    NoticeCentre::settle(key);
    if (auto* app = App::current()) {
        if (why.isEmpty())
            app->toast(QStringLiteral("success"), tr("The game may use %1").arg(QFileInfo(folder).fileName()), tr("From the next start on."));
        else
            app->toast(QStringLiteral("error"), tr("The folder stays closed"), why);
    }
}

// Said once, after the first game with mods in it.
void GameSandbox::invite(BaseInstance* instance)
{
    auto* settings = APPLICATION->settings();
    auto* minecraft = qobject_cast<MinecraftInstance*>(instance);
    if (!minecraft || settings->get("SandboxOffered").toBool() || instance->settings()->get("Sandbox").toBool() || minecraft->loaderModList()->size() == 0)
        return;
    settings->set("SandboxOffered", true);
    Notices::Notice n;
    n.key = QStringLiteral("sandboxOffer");
    n.stamp = QStringLiteral("1");
    n.act = Notices::Act::See;
    n.weight = Notices::Weight::Soon;
    n.icon = QStringLiteral("shield");
    n.title = tr("Keep mods out of your files");
    n.detail = tr("A mod can read everything on this PC. In the sandbox it only gets the game's folder.");
    n.button = tr("Take a look");
    n.page = QStringLiteral("settings");
    n.args = { { "section", "privacy" }, { "row", "sandbox" } };
    n.at = QDateTime::currentMSecsSinceEpoch();
    NoticeCentre::tell(n);
}

}  // namespace Portal
