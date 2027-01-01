// SPDX-License-Identifier: GPL-3.0-only
#include "PlayWayIn.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaMethod>
#include <QMimeData>
#include <QPointer>
#include <QTimer>
#include <QtConcurrentRun>

#include <utility>

#include "Application.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "discover/DiscoverFetch.h"
#include "playflow/ProtocolKey.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

using PlayFlow::Pasted;

WayIn* WayIn::s_current = nullptr;

namespace {

[[maybe_unused]] bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

QVariantMap action(const QString& key, const QString& title, const QString& hint, const QString& icon)
{
    return QVariantMap{ { "key", key }, { "title", title }, { "hint", hint }, { "icon", icon } };
}

QString shortName(const QString& text, int most = 40)
{
    return text.size() > most ? text.left(most - 1) + QChar(0x2026) : text;
}

QString fileNameOf(const QString& pathOrUrl)
{
    const QString path = QUrl(pathOrUrl).isLocalFile() || !pathOrUrl.contains(QStringLiteral("://")) ? pathOrUrl : QUrl(pathOrUrl).path();
    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? pathOrUrl : name;
}

}  // namespace

WayIn::WayIn(App* app, Library* library, QObject* parent) : QObject(parent), m_app(app), m_library(library)
{
    s_current = this;
    // Off the first frame: a registry look is quick, but it is not needed to draw anything.
    QTimer::singleShot(3000, this, &WayIn::claimLinkHandler);
}

WayIn::~WayIn()
{
    if (s_current == this)
        s_current = nullptr;
}

WayIn* WayIn::current()
{
    return s_current;
}

// portal:// opens this copy of Portal. The installer says so in the registry; a copied build
// or a zip never ran it, and a second copy may have taken the scheme over. Only for the current
// user, only portal:// (modrinth:// belongs to whoever the person gave it to), and never from a
// scripted run or a throwaway data folder, so a test never points the scheme at a build tree.
void WayIn::claimLinkHandler()
{
#ifdef Q_OS_WIN
    if (scripted() || QFileInfo::exists(QDir(APPLICATION->dataRoot()).filePath(QStringLiteral(".portal-fixture"))))
        return;
    const QString program = QCoreApplication::applicationFilePath();
    (void)QtConcurrent::run([program] {
        QString error;
        if (PlayFlow::ProtocolKey::ensure(QStringLiteral("Software\\Classes"), QStringLiteral("portal"), QStringLiteral("URL:Portal Launcher link"), program, &error))
            qInfo() << "portal:// links now open" << program;
        else if (!error.isEmpty())
            qWarning() << "Could not register portal:// links:" << error;
    });
#endif
}

QVariantMap WayIn::describe(const Pasted& read) const
{
    QVariantMap out{ { "kind", read.kindName() }, { "id", read.id }, { "type", read.type } };
    QVariantList actions;
    switch (read.kind) {
        case Pasted::Kind::Invite:
            out["title"] = tr("A shared pack invite");
            out["icon"] = QStringLiteral("ticket");
            actions.append(action(QStringLiteral("invite"), tr("Open the invite"), tr("See the pack before you join"), QStringLiteral("ticket")));
            break;
        case Pasted::Kind::Friend:
            out["title"] = tr("A friend link for %1").arg(read.id);
            out["icon"] = QStringLiteral("user-round-plus");
            actions.append(action(QStringLiteral("friend"), tr("Add %1 as a friend").arg(read.id), tr("On the Friends page"), QStringLiteral("user-round-plus")));
            break;
        case Pasted::Kind::Instance: {
            auto* item = qobject_cast<InstanceItem*>(m_library ? m_library->byId(read.id) : nullptr);
            const QString name = item ? item->name() : read.id;
            out["title"] = tr("A link to %1").arg(name);
            out["icon"] = QStringLiteral("play");
            actions.append(action(QStringLiteral("instance"), tr("Open %1").arg(shortName(name)), item ? tr("In your library") : tr("Not in your library"), QStringLiteral("play")));
            break;
        }
        case Pasted::Kind::Modpack:
            out["title"] = tr("The modpack %1").arg(read.id);
            out["icon"] = QStringLiteral("compass");
            actions.append(action(QStringLiteral("discover"), tr("Open %1 in Discover").arg(shortName(read.id)), tr("Modrinth modpack"), QStringLiteral("compass")));
            break;
        case Pasted::Kind::Project:
            out["title"] = tr("%1 on Modrinth").arg(read.id);
            out["icon"] = QStringLiteral("puzzle");
            actions.append(action(QStringLiteral("add"), tr("Add %1 to an instance").arg(shortName(read.id)), tr("Pick which one on its page"), QStringLiteral("puzzle")));
            break;
        case Pasted::Kind::Version:
            out["title"] = read.project.isEmpty() ? tr("One version of a Modrinth project") : tr("One version of %1").arg(read.project);
            out["icon"] = QStringLiteral("puzzle");
            actions.append(action(QStringLiteral("add"), read.project.isEmpty() ? tr("Add this version to an instance") : tr("Add this version of %1").arg(shortName(read.project)),
                                  tr("Pick which instance on its page"), QStringLiteral("puzzle")));
            break;
        case Pasted::Kind::ShareCode:
            out["title"] = tr("CurseForge share code %1").arg(read.id);
            out["icon"] = QStringLiteral("download");
            actions.append(action(QStringLiteral("import"), tr("Import share code %1").arg(read.id), tr("Makes a new instance from the shared profile"), QStringLiteral("download")));
            if (!read.inviteToo.isEmpty())
                actions.append(action(QStringLiteral("invite"), tr("Open %1 as an invite").arg(read.id), tr("If a friend sent it for a shared pack"), QStringLiteral("ticket")));
            break;
        case Pasted::Kind::PackFile:
            out["title"] = fileNameOf(read.id);
            out["icon"] = QStringLiteral("file-archive");
            actions.append(action(QStringLiteral("import"), tr("Import %1").arg(shortName(fileNameOf(read.id))), tr("Makes a new instance from it"), QStringLiteral("file-archive")));
            break;
        case Pasted::Kind::PackUrl:
            out["title"] = fileNameOf(read.id);
            out["icon"] = QStringLiteral("download");
            actions.append(action(QStringLiteral("import"), tr("Download and import %1").arg(shortName(fileNameOf(read.id))), tr("Makes a new instance from it"), QStringLiteral("download")));
            break;
        case Pasted::Kind::CurseForge:
            out["title"] = tr("%1 on CurseForge").arg(read.searchWords());
            out["icon"] = QStringLiteral("compass");
            actions.append(action(QStringLiteral("search"), tr("Find %1 in Discover").arg(shortName(read.searchWords())), tr("CurseForge"), QStringLiteral("compass")));
            break;
        case Pasted::Kind::GitHub:
            out["title"] = tr("%1 on GitHub").arg(read.id);
            out["icon"] = QStringLiteral("compass");
            actions.append(action(QStringLiteral("discover"), tr("Open %1").arg(shortName(read.id)), tr("See the modpacks in its releases"), QStringLiteral("compass")));
            break;
        case Pasted::Kind::CurseForgeId:
            out["title"] = tr("A project on CurseForge");
            out["icon"] = QStringLiteral("compass");
            actions.append(action(QStringLiteral("discover"), tr("Open it in Discover"), tr("CurseForge"), QStringLiteral("compass")));
            break;
        case Pasted::Kind::None:
            break;
    }
    out["actions"] = actions;
    out["hint"] = actions.isEmpty() ? QString() : actions.first().toMap().value("title");
    return out;
}

QVariantMap WayIn::read(const QString& text) const
{
    return describe(PlayFlow::readPasted(text));
}

QVariantMap WayIn::readDrop(const QVariantList& urls, const QString& text) const
{
    for (const QVariant& value : urls) {
        const Pasted read = PlayFlow::readUrl(value.toUrl());
        if (read.valid())
            return describe(read);
    }
    return read(text);
}

QVariantList WayIn::offers(const QString& text) const
{
    const QVariantMap seen = read(text);
    QVariantList out;
    for (const QVariant& a : seen.value("actions").toList()) {
        QVariantMap row = a.toMap();
        row["kind"] = seen.value("kind");
        out.append(row);
    }
    return out;
}

bool WayIn::act(const QString& text, const QString& actionKey)
{
    return run(PlayFlow::readPasted(text), actionKey);
}

bool WayIn::actOnDrop(const QVariantList& urls, const QString& text)
{
    for (const QVariant& value : urls) {
        const Pasted read = PlayFlow::readUrl(value.toUrl());
        if (read.valid())
            return run(read, QString());
    }
    return act(text);
}

bool WayIn::paste()
{
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    if (!data)
        return false;
    QVariantList urls;
    if (data->hasUrls()) {
        for (const QUrl& url : data->urls())
            urls.append(url);
    }
    if (actOnDrop(urls, data->text()))
        return true;
    if (m_app)
        m_app->toast(QStringLiteral("info"), tr("Nothing to add from the clipboard"),
#ifdef Q_OS_MACOS
                     tr("Copy a pack file, a link to Modrinth, CurseForge or GitHub, an invite link or a share code, then paste again."));
#else
                     tr("Copy a pack file, a link to Modrinth, CurseForge or GitHub, an invite link or a share code, then paste again."));
#endif
    return false;
}

void WayIn::open(const QUrl& url)
{
    // At start the window may not be listening yet; the link waits for it (a few seconds at most).
    if (!isSignalConnected(QMetaMethod::fromSignal(&WayIn::navigateRequested))) {
        m_waiting.append(url);
        if (m_waiting.size() == 1)
            QTimer::singleShot(250, this, &WayIn::openWaiting);
        return;
    }
    if (!run(PlayFlow::readUrl(url), QString()) && m_app)
        m_app->toast(QStringLiteral("warning"), tr("Portal cannot open that"), url.toString(QUrl::RemoveUserInfo | QUrl::RemoveQuery));
}

bool WayIn::play(const QString& instanceId, const QVariantMap& target)
{
    WayIn* way = s_current;
    if (!way || !way->m_library || !way->isSignalConnected(QMetaMethod::fromSignal(&WayIn::navigateRequested)))
        return false;
    // The classic window starts its games itself.
    if (Window::active() && Window::active()->behindClassic())
        return false;
    QObject* item = way->m_library->byId(instanceId);
    if (!item)
        return false;
    way->m_library->launch(item, target);
    return true;
}

void WayIn::openWaiting()
{
    if (!isSignalConnected(QMetaMethod::fromSignal(&WayIn::navigateRequested)) && ++m_waitedTurns < 60) {
        QTimer::singleShot(250, this, &WayIn::openWaiting);
        return;
    }
    const QList<QUrl> waiting = std::exchange(m_waiting, {});
    for (const QUrl& url : waiting) {
        if (!run(PlayFlow::readUrl(url), QString()) && m_app)
            m_app->toast(QStringLiteral("warning"), tr("Portal cannot open that"), url.toString(QUrl::RemoveUserInfo | QUrl::RemoveQuery));
    }
}

bool WayIn::run(const Pasted& read, const QString& actionKey)
{
    const QString key = actionKey.isEmpty() ? describe(read).value("actions").toList().value(0).toMap().value("key").toString() : actionKey;
    if (key.isEmpty())
        return false;
    switch (read.kind) {
        case Pasted::Kind::Invite:
            emit linkRequested(QStringLiteral("pack"), read.id);
            return true;
        case Pasted::Kind::Friend:
            emit linkRequested(QStringLiteral("friend"), read.id);
            return true;
        case Pasted::Kind::Instance:
            emit linkRequested(QStringLiteral("instance"), read.id);
            return true;
        case Pasted::Kind::Modpack:
            openProject(read.id, QStringLiteral("modpack"), QString(), false);
            return true;
        case Pasted::Kind::Project:
            openProject(read.id, read.type.isEmpty() ? QStringLiteral("mod") : read.type, QString(), true);
            return true;
        case Pasted::Kind::Version:
            if (!read.project.isEmpty())
                openProject(read.project, read.type, read.id, true);
            else
                openVersion(read.id);
            return true;
        case Pasted::Kind::ShareCode:
            if (key == QLatin1String("invite"))
                emit linkRequested(QStringLiteral("pack"), read.id);
            else
                emit importRequested(read.id);
            return true;
        case Pasted::Kind::PackFile:
            if (!QFileInfo::exists(read.id)) {
                if (m_app)
                    m_app->toast(QStringLiteral("warning"), tr("That file is not there"), read.id);
                return true;
            }
            emit importRequested(read.id);
            return true;
        case Pasted::Kind::PackUrl:
            emit importRequested(read.id);
            return true;
        case Pasted::Kind::CurseForge: {
            QVariantMap args{ { "query", read.searchWords() } };
            if (!read.type.isEmpty())
                args["type"] = read.type;
            emit navigateRequested(QStringLiteral("discover"), args);
            return true;
        }
        case Pasted::Kind::GitHub: {
            // Somebody with the address knows what it is. They are here for its releases.
            QVariantMap args{ { "projectId", QStringLiteral("gh:") + read.id }, { "type", "modpack" }, { "projectTab", "versions" } };
            if (!read.tag.isEmpty())
                args["release"] = read.tag;
            if (!read.file.isEmpty())
                args["file"] = read.file;
            emit navigateRequested(QStringLiteral("discover"), args);
            return true;
        }
        case Pasted::Kind::CurseForgeId:
            // Its page says what it is and offers the install; nothing is installed by opening a link.
            emit navigateRequested(QStringLiteral("discover"), QVariantMap{ { "projectId", QStringLiteral("cf:") + read.id } });
            return true;
        case Pasted::Kind::None:
            break;
    }
    return false;
}

// Discover knows a Modrinth project by its id. A link names it by its slug, so the id is
// looked up first (one read-only request); without an answer the slug is used as it is.
void WayIn::openProject(const QString& slugOrId, const QString& type, const QString& version, bool pick)
{
    QPointer<WayIn> self(this);
    const QUrl url(Discovery::modrinthBase() + QStringLiteral("/project/") + QString::fromUtf8(QUrl::toPercentEncoding(slugOrId)));
    Discovery::fetch(this, url, [self, slugOrId, type, version, pick](const Discovery::Reply& reply) {
        if (!self)
            return;
        const QJsonObject project = QJsonDocument::fromJson(reply.body).object();
        const QString id = reply.ok ? project.value(QStringLiteral("id")).toString() : QString();
        const QString known = reply.ok ? project.value(QStringLiteral("project_type")).toString() : QString();
        QVariantMap args{ { "projectId", id.isEmpty() ? slugOrId : id } };
        const QString shownType = !known.isEmpty() ? known : type;
        if (!shownType.isEmpty())
            args["type"] = shownType == QLatin1String("plugin") ? QStringLiteral("mod") : shownType;
        if (pick && shownType != QLatin1String("modpack")) {
            args["pick"] = true;
            if (!version.isEmpty())
                args["pickVersion"] = version;
        }
        emit self->navigateRequested(QStringLiteral("discover"), args);
    });
}

void WayIn::openVersion(const QString& versionId)
{
    QPointer<WayIn> self(this);
    const QUrl url(Discovery::modrinthBase() + QStringLiteral("/version/") + QString::fromUtf8(QUrl::toPercentEncoding(versionId)));
    Discovery::fetch(this, url, [self, versionId](const Discovery::Reply& reply) {
        if (!self)
            return;
        const QString project = QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("project_id")).toString();
        if (!reply.ok || project.isEmpty()) {
            if (self->m_app)
                self->m_app->toast(QStringLiteral("warning"), tr("Modrinth did not find that version"),
                                   reply.problem == QLatin1String("offline") ? tr("Portal could not reach Modrinth. Check the connection and try the link again.")
                                                                             : tr("The link may be old, or the version was taken down."));
            return;
        }
        self->openProject(project, QString(), versionId, true);
    });
}

}  // namespace Portal
