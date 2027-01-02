// SPDX-License-Identifier: GPL-3.0-only
#include "BoxSession.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QUrl>

#include <utility>

#include "Application.h"
#include "BoxKeeper.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "settings/SettingsObject.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Sandbox {

namespace {

constexpr qsizetype kMostDenied = 60;
constexpr qint64 kBetweenLinks = 1500;

QHash<QString, BoxSession*>& sessions()
{
    static QHash<QString, BoxSession*> all;
    return all;
}

bool inFront([[maybe_unused]] qint64 pid)
{
#ifdef Q_OS_WIN
    DWORD owner = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &owner);
    return pid > 0 && owner == static_cast<DWORD>(pid);
#else
    return false;
#endif
}

}  // namespace

std::shared_ptr<BoxSession> BoxSession::start(MinecraftInstance* instance)
{
    if (!supported() || !instance->settings()->get("Sandbox").toBool())
        return {};
    Keeper::makeWay();
    auto out = std::make_shared<BoxSession>(instance);
    sessions().insert(instance->id(), out.get());
    return out;
}

BoxSession* BoxSession::of(const QString& instanceId)
{
    return sessions().value(instanceId);
}

BoxSession::BoxSession(MinecraftInstance* instance)
    : m_instance(instance), m_id(instance->id()), m_box(APPLICATION->dataRoot(), instance->instanceRoot()), m_helpers(instance->settings()->get("SandboxHelpers").toBool())
{
    connect(&m_way, &BoxWay::said, this, &BoxSession::heard);
    connect(&m_way, &BoxWay::refused, this, [this](quint16 port) {
        if (!m_said.ports.contains(port) && m_said.ports.size() < 20)
            m_said.ports.append(port);
    });
    m_opened = m_box.open();
    if (!m_opened.ok())
        return;
    if (QString why; !m_way.open(m_box.name(), &why))
        m_opened = { .trouble = Trouble::System, .detail = why };

    m_places = Places::here();
    m_places.data = APPLICATION->dataRoot();
    m_places.instance = instance->instanceRoot();
    m_places.game = instance->gameRoot();
    m_places.home = QFileInfo(m_box.home()).absolutePath();
    auto* all = APPLICATION->instances();
    for (int i = 0; all && i < all->count(); i++)
        m_places.instances.append(all->at(i)->instanceRoot());
}

BoxSession::~BoxSession()
{
    if (sessions().value(m_id) == this)
        sessions().remove(m_id);
}

Ticket BoxSession::ticket() const
{
    return m_box.ticket(m_helpers);
}

QString BoxSession::agentOptions() const
{
    QString out = m_way.agentOption();
    if (m_helpers)
        out += QStringLiteral(",helpers=on");
    return out;
}

QStringList BoxSession::arguments() const
{
    const auto local = [](const QString& path) {
#ifdef Q_OS_WIN
        return QDir::toNativeSeparators(FS::getPathNameInLocal8bit(path));
#else
        return path;
#endif
    };
    QStringList out{ QStringLiteral("-Duser.home=") + local(m_box.home()), QStringLiteral("-Djava.io.tmpdir=") + local(m_box.temp()) };
    if (ownLibraries())
        out << QStringLiteral("-Dforgewrapper.librariesDir=") + QDir::toNativeSeparators(m_box.ownLibraries());
    return out;
}

bool BoxSession::ownLibraries() const
{
    // ForgeWrapper's name for its own start, whichever Forge it is. Only known once the instance has been read.
    const auto profile = m_instance ? m_instance->getPackProfile()->getProfile() : nullptr;
    return profile && profile->getMainClass().contains(QLatin1String("forgewrapper"), Qt::CaseInsensitive);
}

QStringList BoxSession::classPath(QStringList jars) const
{
    if (!ownLibraries())
        return jars;
    // Forge takes a library it finds in two places for two libraries.
    const QString from = QDir(QStringLiteral("libraries")).absolutePath();
    for (QString& jar : jars) {
        const QString path = QDir::cleanPath(QFileInfo(jar).absoluteFilePath());
        if (!isInside(path, from))
            continue;
        if (const QString own = m_box.ownLibraries() + path.mid(from.size()); QFileInfo::exists(own))
            jar = own;
    }
    return jars;
}

QStringList BoxSession::secrets() const
{
    const QDir data(m_places.data);
    QStringList out{ data.filePath(QStringLiteral("accounts.json")), data.filePath(BuildConfig.LAUNCHER_CONFIGFILE), data.filePath(QStringLiteral("portal/sandbox/boxes.json")) };
    for (const QString& other : m_places.instances) {
        if (!isInside(other, m_places.instance)) {
            out.append(QDir(other).filePath(QStringLiteral("instance.cfg")));
            break;
        }
    }
    out.append(m_places.profile);
    return out;
}

void BoxSession::heard(const QStringList& words)
{
    const QString kind = words.value(0);
    if (kind == QLatin1String("denied")) {
        wasDenied(words.value(1), words.value(2).left(200));
    } else if (kind == QLatin1String("program")) {
        const QString program = QFileInfo(QDir::fromNativeSeparators(words.value(1))).fileName().left(80);
        if (!program.isEmpty() && !m_said.programs.contains(program) && m_said.programs.size() < 20) {
            m_said.programs.append(program);
            m_said.programMods.append(words.value(2).left(200));
        }
    } else if (kind == QLatin1String("open")) {
        open(words.value(1), words.value(2).left(200));
    } else if (kind == QLatin1String("threads") && m_threads) {
        const auto done = std::exchange(m_threads, {});
        if (m_threadsFor)
            done(words.value(1).split(QLatin1Char('\n')));
    }
}

void BoxSession::wasDenied(const QString& path, const QString& mod)
{
    // Another computer is never looked at: Windows would sign in to it as the player, for a mod that only had to name it.
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
    const QFileInfo info(clean);
    if (path.size() > 1000 || clean.startsWith(QLatin1String("//")) || !info.isAbsolute())
        return;
    const Place place = placeOf(clean, m_places);
    // Windows and its programs are open to read, and nobody writes there without an administrator.
    if (place == Place::Own || place == Place::System)
        return;
    // Most of what Java cannot open is simply not there.
    if (!info.exists())
        return;
    // Libraries look for folders that may be there, C:\Temp and the like, and do without.
    if (place == Place::Elsewhere && mod.isEmpty() && info.isDir())
        return;
    const QString folder = place == Place::Elsewhere ? folderToAllow(clean, info.isDir(), m_places) : QString();
    for (Denied& one : m_said.places) {
        // One line for a folder, and one for a browser, however many files were tried.
        if (one.place == place && (place != Place::Elsewhere || (folder.isEmpty() ? one.path == clean : one.folder == folder))) {
            if (!mod.isEmpty() && !one.mods.contains(mod))
                one.mods.append(mod);
            return;
        }
    }
    if (m_said.places.size() < kMostDenied)
        m_said.places.append({ clean, place, mod.isEmpty() ? QStringList() : QStringList{ mod }, folder });
}

QUrl openable(const QString& what, const Places& places, const QStringList& allowed)
{
    const QUrl url(what, QUrl::StrictMode);
    if (url.isValid() && (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http")))
        return url.host().isEmpty() || !url.userInfo().isEmpty() ? QUrl() : url;
    const QString path = QDir::cleanPath(QDir::fromNativeSeparators(url.isLocalFile() ? url.toLocalFile() : what));
    const QFileInfo info(path);
    // Another computer is not even asked whether it is there, see wasDenied().
    if (path.startsWith(QLatin1String("//")) || !info.isAbsolute() || !info.exists())
        return {};
    // Where it really is, so a link in the game folder opens nothing else. A file is never opened, only the folder it is in:
    // what opens it could be a program, and the file as well.
    const QString real = info.isDir() ? info.canonicalFilePath() : QFileInfo(info.canonicalFilePath()).absolutePath();
    const auto within = [&real](const QString& folder) { return !folder.isEmpty() && isInside(real, QFileInfo(folder).canonicalFilePath()); };
    return within(places.game) || within(places.home) || std::any_of(allowed.begin(), allowed.end(), within) ? QUrl::fromLocalFile(real) : QUrl();
}

void BoxSession::open(const QString& what, const QString& mod)
{
    if (!m_instance)
        return;
    const QUrl url = openable(what, m_places, readFolders(m_instance->settings()->get("SandboxFolders").toString()));
    if (!url.isValid()) {
        qInfo().noquote() << "The game in the sandbox wanted something opened that it may not:" << what.left(300);
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool often = now - std::exchange(m_lastOpened, now) < kBetweenLinks;
    // Somebody who plays and clicks a link gets it. Out of the blue, it is asked.
    if (!often && inFront(m_pid))
        QDesktopServices::openUrl(url);
    else
        emit wantsOpened(url.toString(), mod);
}

bool BoxSession::askThreads(QObject* context, std::function<void(const QStringList&)> done)
{
    if (!m_way.connected() || !context)
        return false;
    m_threads = std::move(done);
    m_threadsFor = context;
    m_way.ask({ QStringLiteral("threads") });
    return true;
}

}  // namespace Sandbox
