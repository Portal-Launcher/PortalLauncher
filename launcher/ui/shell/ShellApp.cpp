// SPDX-License-Identifier: GPL-3.0-only
#include "ShellApp.h"

#include <QClipboard>
#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QQuickWindow>
#include <QScreen>
#include <QWidget>
#include <QWindow>

#include "Application.h"
#include "BuildConfig.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "ShellLibrary.h"
#include "WebAddress.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/ShortcutUtils.h"
#include "minecraft/WorldList.h"
#include "portalsettings/HelpPages.h"
#include "ui/MainWindow.h"

namespace Portal {

App* App::s_current = nullptr;

App::App(Library* library, QObject* parent) : QObject(parent), m_library(library)
{
    s_current = this;
    qApp->installEventFilter(this);
}

App::~App()
{
    if (s_current == this)
        s_current = nullptr;
}

QString App::version() const
{
    return BuildConfig.printableVersionString();
}

void App::put(QObject* object, const QString& property, const QVariant& value) const
{
    if (object)
        object->setProperty(property.toUtf8().constData(), value);
}

QString App::helpUrl(const QString& article) const
{
    return PortalSettings::helpUrl(BuildConfig.WIKI_URL, BuildConfig.HELP_URL, article);
}

QString App::discordUrl() const
{
    return BuildConfig.DISCORD_URL;
}

QStringList App::pages() const
{
    // The classic window has the library, and a first run of its own.
    if (m_classic)
        return { QStringLiteral("home"), QStringLiteral("wardrobe"), QStringLiteral("instance"), QStringLiteral("settings"), QStringLiteral("friends"), QStringLiteral("discover"), QStringLiteral("stats") };
    return { QStringLiteral("home"), QStringLiteral("library"), QStringLiteral("wardrobe"), QStringLiteral("instance"), QStringLiteral("settings"), QStringLiteral("friends"), QStringLiteral("discover"), QStringLiteral("onboarding"), QStringLiteral("stats") };
}

void App::toast(const QString& kind, const QString& title, const QString& detail)
{
    if (m_headless)
        m_toastLog.append(QVariantMap{ { "kind", kind }, { "title", title }, { "detail", detail } });
    if (m_classic)
        emit classicToast(kind, title, detail, QString(), QString());
    else
        emit toastRequested(kind, title, detail);
}

void App::toastAction(const QString& kind, const QString& title, const QString& detail, const QString& actionLabel, const QString& actionKey)
{
    if (m_headless)
        m_toastLog.append(QVariantMap{ { "kind", kind }, { "title", title }, { "detail", detail }, { "action", actionLabel }, { "key", actionKey } });
    if (m_classic)
        emit classicToast(kind, title, detail, actionLabel, actionKey);
    else
        emit toastActionRequested(kind, title, detail, actionLabel, actionKey);
}

void App::openExternal(const QString& url)
{
    // Many of these were written by strangers, on a mod's page or inside its file. Only web pages open from here.
    if (!isWebAddress(QUrl(url))) {
        toast(QStringLiteral("warning"), tr("This link was not opened"), tr("It does not lead to a web page: %1").arg(url.left(200)));
        return;
    }
    emit externalRequested(url);
    if (m_headless)
        return;
    // No browser set, or the system refused: the link is not lost, it is put where it can be pasted.
    if (!DesktopServices::openWeb(QUrl(url))) {
        QGuiApplication::clipboard()->setText(url);
        toast(QStringLiteral("warning"), tr("Your browser did not open"), tr("The link is on your clipboard. Paste it into a browser: %1").arg(url));
    }
}

void App::openFolder(const QString& path)
{
    const QFileInfo folder(path);
    if (!folder.isDir()) {
        toast(QStringLiteral("warning"), tr("This folder is not there right now"), path);
        return;
    }
    if (m_headless) {
        qInfo() << "Scripted run, not opening" << path;
        return;
    }
    if (!DesktopServices::openPath(folder))
        toast(QStringLiteral("warning"), tr("The folder did not open"), path);
}

// The old main window is never shown in this mode, but it still owns the
// code for most multi-step flows. Selecting the instance there and firing
// the matching action reuses all of it without copying any.
void App::runOnMainWindow(const char* slot, const QString& instanceId)
{
    MainWindow* legacy = APPLICATION->legacyMainWindow();
    if (!legacy)
        return;
    if (m_window)
        legacy->setGeometry(m_window->geometry());
    if (!instanceId.isEmpty())
        QMetaObject::invokeMethod(legacy, "instanceSelectRequest", Qt::DirectConnection, Q_ARG(QString, instanceId));
    QMetaObject::invokeMethod(legacy, slot, Qt::QueuedConnection);
}

void App::makeShortcut(const QVariantMap& entry)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(entry.value(QStringLiteral("instanceId")).toString());
    if (!instance)
        return;
    const QString kind = entry.value(QStringLiteral("kind")).toString();
    const QString place = entry.value(QStringLiteral("name")).toString();
    QStringList args;
    if (kind == QLatin1String("world"))
        args = { QStringLiteral("--world"), entry.value(QStringLiteral("folder")).toString() };
    else if (kind == QLatin1String("server"))
        args = { QStringLiteral("--server"), entry.value(QStringLiteral("address")).toString() };
    const QString name = args.isEmpty() ? instance->name() : tr("%1 in %2", "a shortcut: the world or server, and the instance").arg(place, instance->name());
    const QString desktop = FS::getDesktopDir();
    if (m_headless || desktop.isEmpty() || !QFileInfo(desktop).isDir()) {
        qInfo() << "No shortcut made to" << name;
        if (!m_headless)
            toast(QStringLiteral("warning"), tr("No shortcut was made"), tr("This system has no desktop folder to put it in."));
        return;
    }
    const ShortcutUtils::Shortcut shortcut{ instance, name, args.isEmpty() ? tr("instance") : kind == QLatin1String("world") ? tr("world") : tr("server"),
                                            nullptr, args, QString(), ShortcutTarget::Desktop };
    // It says itself what went wrong.
    if (ShortcutUtils::createInstanceShortcut(shortcut, QDir(desktop).filePath(FS::RemoveInvalidFilenameChars(name))))
        toast(QStringLiteral("success"), tr("Shortcut on your desktop"), args.isEmpty() ? tr("It starts %1.").arg(instance->name()) : tr("It starts %1 and goes straight to %2.").arg(instance->name(), place));
}

void App::openLegacy(const QString& what, const QString& arg)
{
    emit legacyRequested(what, arg);
    if (m_headless) {
        qInfo() << "Scripted run, not opening" << what << arg;
        return;
    }

    static const QHash<QString, const char*> windowSlots = {
        { "create", "on_actionAddInstance_triggered" },
        { "import", "on_actionAddInstance_triggered" },
        { "launchers", "on_actionAddInstance_triggered" },
        { "browse", "on_actionAddInstance_triggered" },
        { "join", "on_actionJoinSharedPack_triggered" },
        { "share", "on_actionShareInstance_triggered" },
        { "invite", "on_actionInviteFriend_triggered" },
        { "copyShareLink", "on_actionCopyShareLink_triggered" },
        { "updatePack", "on_actionUpdatePack_triggered" },
        { "copy", "on_actionCopyInstance_triggered" },
        { "delete", "on_actionDeleteInstance_triggered" },
        { "export", "on_actionExportInstanceZip_triggered" },
        { "exportMrpack", "on_actionExportInstanceMrPack_triggered" },
        { "exportCurseForge", "on_actionExportInstanceFlamePack_triggered" },
        { "shortcut", "on_actionCreateInstanceShortcut_triggered" },
        { "changeIcon", "on_actionChangeInstIcon_triggered" },
        { "accounts", "on_actionManageAccounts_triggered" },
        { "skins", "on_actionManageSkins_triggered" },
        { "update", "checkForUpdates" },
        { "about", "on_actionAbout_triggered" },
        { "reclaim", "on_actionReclaimSpace_triggered" },
        { "instancesFolder", "on_actionViewInstanceFolder_triggered" },
        { "logsFolder", "on_actionViewLogsFolder_triggered" },
        { "reportBug", "on_actionReportBug_triggered" },
    };

    if (what == QLatin1String("settings")) {
        APPLICATION->ShowGlobalSettings(nullptr, arg);
        return;
    }
    if (what == QLatin1String("instanceSettings") || what == QLatin1String("edit")) {
        // arg is "<instance id>" or "<instance id>|<page>"
        const QStringList parts = arg.split(QLatin1Char('|'));
        if (MinecraftInstance* instance = APPLICATION->instances()->getInstanceById(parts.value(0)))
            APPLICATION->showInstanceWindow(instance, parts.value(1));
        return;
    }
    if (what == QLatin1String("folder")) {
        // "<instance id>" is the instance folder, "<instance id>/saves" a folder inside its game folder.
        const qsizetype slash = arg.indexOf(QLatin1Char('/'));
        if (slash < 0) {
            m_library->openFolder(m_library->byId(arg));
            return;
        }
        auto* item = qobject_cast<InstanceItem*>(m_library->byId(arg.left(slash)));
        if (item && item->instance())
            DesktopServices::openPath(QDir(item->instance()->gameRoot()).filePath(arg.mid(slash + 1)), true);
        return;
    }
    if (what == QLatin1String("importWorld")) {
        auto* item = qobject_cast<InstanceItem*>(m_library->byId(arg));
        if (!item || !dynamic_cast<MinecraftInstance*>(item->instance()))
            return;
        const QString file = QFileDialog::getOpenFileName(nullptr, tr("Choose a world"), QString(), tr("Worlds (*.zip)"));
        // The dialog runs a loop of its own, long enough for the instance to be removed meanwhile, so it is looked up again.
        auto* instance = file.isEmpty() ? nullptr : dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(arg));
        if (instance)
            instance->worldList()->installWorld(QFileInfo(file));
        return;
    }
    if (what == QLatin1String("installLoader")) {
        if (MinecraftInstance* instance = APPLICATION->instances()->getInstanceById(arg))
            APPLICATION->showInstanceWindow(instance, QStringLiteral("version"));
        return;
    }
    if (what == QLatin1String("pickIcon") || what == QLatin1String("pickCover")) {
        const QString file = QFileDialog::getOpenFileName(nullptr, what == QLatin1String("pickIcon") ? tr("Choose an icon") : tr("Choose a cover"),
                                                          QString(), tr("Images (*.png *.jpg *.jpeg *.webp *.gif *.svg)"));
        if (file.isEmpty())
            return;
        QObject* instance = m_library->byId(arg);
        if (what == QLatin1String("pickIcon"))
            m_library->setIcon(instance, QUrl::fromLocalFile(file));
        else
            m_library->setCover(instance, QUrl::fromLocalFile(file));
        return;
    }
    if (what == QLatin1String("pickScreenshot")) {
        auto* item = qobject_cast<InstanceItem*>(m_library->byId(arg));
        if (!item || !item->instance())
            return;
        const QString start = item->instance()->gameRoot() + "/screenshots";
        // The dialog runs its own event loop, and the instance can be deleted
        // meanwhile, so it is looked up again afterwards instead of kept.
        const QString file = QFileDialog::getOpenFileName(nullptr, tr("Choose a screenshot"), start, tr("Images (*.png *.jpg *.jpeg)"));
        if (!file.isEmpty())
            m_library->setCover(m_library->byId(arg), QUrl::fromLocalFile(file));
        return;
    }

    if (const char* slot = windowSlots.value(what, nullptr)) {
        runOnMainWindow(slot, arg);
        return;
    }
    qWarning() << "No handler for interface request" << what;
}

// Dialogs created by the older code have no visible parent in this mode.
// Tie them to our window, so they stay above it, share its taskbar entry
// and open centred on it instead of in a corner of the screen.
void App::adopt(QWidget* dialog)
{
    if (!m_window || !dialog->windowHandle())
        return;
    QWindow* handle = dialog->windowHandle();
    QWindow* owner = handle->transientParent();
    if (owner && owner->isVisible())
        return;
    handle->setTransientParent(m_window);
    const QRect frame = m_window->frameGeometry();
    const QSize size = dialog->size();
    QPoint topLeft(frame.center().x() - size.width() / 2, frame.center().y() - size.height() / 2);
    if (const QScreen* screen = m_window->screen()) {
        const QRect area = screen->availableGeometry();
        topLeft.setX(std::clamp(topLeft.x(), area.left(), std::max(area.left(), area.right() - size.width())));
        topLeft.setY(std::clamp(topLeft.y(), area.top(), std::max(area.top(), area.bottom() - size.height())));
    }
    dialog->move(topLeft);
}

bool App::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Show && watched->isWidgetType()) {
        auto* widget = static_cast<QWidget*>(watched);
        // Only dialogs. A game's console or an instance window must outlive this
        // window, and a window owned by it would be closed along with it.
        if (widget->isWindow() && qobject_cast<QDialog*>(widget))
            adopt(widget);
    }
    return QObject::eventFilter(watched, event);
}

}  // namespace Portal
