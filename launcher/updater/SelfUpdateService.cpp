// SPDX-License-Identifier: GPL-3.0-only
#include "SelfUpdateService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QSessionManager>
#include <QTimer>
#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "SelfUpdateLab.h"
#include "SelfUpdatePort.h"
#include "UpdateSettings.h"
#include "minecraft/MinecraftInstance.h"
#include "settings/SettingsObject.h"
#ifndef Q_OS_MACOS
#include "PrismExternalUpdater.h"
#endif
#ifdef LAUNCHER_UI_DRIVER
#include "ui/shell/UiDriver.h"
#endif

namespace SelfUpdate {

namespace {

QPointer<Service> s_service;

// Before the names of the tests somebody picked, in what is kept with their account.
const QString kTests = QStringLiteral("tests:");

QStringList namesIn(const QString& list)
{
    QStringList names;
    for (const QString& one : list.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        // what a version can carry (testOf): it may come from another PC, or from a file edited by hand
        if (one.size() <= 24 && std::all_of(one.begin(), one.end(), [](QChar c) { return c >= QLatin1Char('a') && c <= QLatin1Char('z'); }))
            names.append(one);
    }
    names.removeDuplicates();
    names.sort();
    return names;
}

bool scriptedRun()
{
#ifdef LAUNCHER_UI_DRIVER
    return Portal::UiDriver::requested();
#else
    return false;
#endif
}

// A scripted run never touches the real key: it gets one under Lab, which the fixture can change
// while the run is up to play the installer.
QString labKey()
{
    const QString asked = qEnvironmentVariable("PORTAL_UPDATE_KEY");
    const QString base = QStringLiteral("Software\\PortalLauncher\\Lab");
    return asked.startsWith(base + QLatin1Char('\\'), Qt::CaseInsensitive) ? asked : base + QStringLiteral("\\Update");
}

// The lab's world: PortalUpdate.exe or the old updater is there when PORTAL_UPDATE_WAY says so,
// the installer unless PORTAL_UPDATE_INSTALLER is 0, this start is as PORTAL_UPDATE_STARTUP says
// (open by default), the releases are the feed's (SelfUpdateLab.h) whichever it is, and nothing is started or
// closed.
class LabPort : public FeedPort {
   public:
    LabPort(QString installDir, QString helper, QString installer, QString oldUpdater, QString dataDir, QString way, QObject* parent)
        : FeedPort(std::move(installDir),
                   helper,
                   std::move(oldUpdater),
                   std::move(dataDir),
                   qEnvironmentVariable("PORTAL_UPDATE_FEED"),
                   parent)
        , m_helperPath(std::move(helper))
        , m_installerPath(std::move(installer))
        , m_way(std::move(way))
    {}

    bool exists(const QString& path) const override
    {
        if (path == m_helperPath)
            return m_way == QLatin1String("helper");
        if (path == m_installerPath)
            return qEnvironmentVariable("PORTAL_UPDATE_INSTALLER") != QLatin1String("0");
        if (path == m_oldUpdater)
            return m_way == QLatin1String("old");
        return EnginePort::exists(path);
    }
    bool start(const QString& program, const QStringList& args) override
    {
        qInfo().noquote() << "Scripted run, not starting" << QFileInfo(program).fileName() << args.join(QLatin1Char(' '));
        return true;
    }
    void quit() override { qInfo() << "Scripted run, not closing for the update"; }
    QString startup() const override
    {
        const QString state = qEnvironmentVariable("PORTAL_UPDATE_STARTUP");
        return state.isEmpty() ? QStringLiteral("open") : state;
    }
    int applyExit(qint64 /*launcherPid*/, const QString& /*to*/, qint64 /*handedAt*/) const override
    {
        bool ok = false;
        const int code = qEnvironmentVariable("PORTAL_UPDATE_EXIT").toInt(&ok);
        return ok ? code : -1;
    }

   private:
    QString m_helperPath;
    QString m_installerPath;
    QString m_way;
};

}  // namespace

Service* Service::get()
{
    if (!s_service)
        s_service = new Service(qApp);
    return s_service;
}

Service* Service::existing()
{
    return s_service;
}

Service::Service(QObject* parent) : QObject(parent), m_scripted(scriptedRun())
{
    const QString root = APPLICATION->root();
    const QString data = APPLICATION->dataRoot();

    Places places;
    places.running = BuildConfig.releaseVersionString();
    places.installDir = root;
    places.dataDir = data;
#ifdef Q_OS_WIN
    places.helper = FS::PathCombine(root, QStringLiteral("PortalUpdate.exe"));
    places.installer = FS::PathCombine(root, QStringLiteral("PortalLauncherInstaller.exe"));
#endif
    if (APPLICATION->updaterEnabled() || m_scripted)
        places.prismUpdater = FS::PathCombine(root, Application::updaterBinaryName());
    // Beside the files it replaces, so putting it in place is a rename on the same volume.
    places.stagingRoot = FS::PathCombine(root, QStringLiteral(".portal-update"));
    places.cacheFile = FS::PathCombine(data, QStringLiteral("portallauncher_update.cfg"));
    places.notesBase = BuildConfig.UPDATER_GITHUB_REPO + QStringLiteral("/releases/tag/");
    places.pid = QCoreApplication::applicationPid();
    places.tester = APPLICATION->settings()->get(QStringLiteral("PortalTester")).toBool();
    places.picked = namesIn(APPLICATION->settings()->get(QStringLiteral("PortalTest")).toString());

    if (m_scripted) {
        m_settings = makeUpdateSettings(labKey());
        places.stagingRoot = FS::PathCombine(data, QStringLiteral("lab-update"));
        places.startDelayMs = 1200;
        if (qEnvironmentVariableIsSet("PORTAL_UPDATE_TESTER"))
            places.tester = qEnvironmentVariable("PORTAL_UPDATE_TESTER") == QLatin1String("1");
        if (const QString running = qEnvironmentVariable("PORTAL_UPDATE_RUNNING"); !running.isEmpty())
            places.running = running;
        QString way = qEnvironmentVariable("PORTAL_UPDATE_WAY");
        if (way.isEmpty())
            way = qEnvironmentVariable("PORTAL_UPDATE_FEED").isEmpty() ? QStringLiteral("none") : QStringLiteral("helper");
        places.helper = FS::PathCombine(root, QStringLiteral("PortalUpdate.exe"));
        places.installer = FS::PathCombine(root, QStringLiteral("PortalLauncherInstaller.exe"));
        m_port = new LabPort(root, places.helper, places.installer, places.prismUpdater, data, way, this);
    } else {
        m_settings = makeUpdateSettings({}, places.cacheFile);
        m_port = new EnginePort(root, places.helper, places.prismUpdater, data, this);
        // "Check for updates by itself" from before, once.
        moveOldSwitch(*m_settings, places.cacheFile, APPLICATION->settings()->get(QStringLiteral("UpdaterBetaChannel")).toBool());
    }

    m_flow = new Flow(m_settings.get(), m_port, places, this);
    connect(m_flow, &Flow::changed, this, &Service::changed);
    connect(m_flow, &Flow::announce, this, &Service::announce);
    connect(m_settings.get(), &UpdateSettings::changed, this, &Service::changed);

    // A game from Portal, starting or running, holds back what would get in its way.
    connect(APPLICATION, &Application::updateAllowedChanged, this, &Service::gameMoved);
    if (InstanceList* list = APPLICATION->instances()) {
        for (int i = 0; i < list->count(); i++)
            watchInstance(list->at(i));
        connect(list, &QAbstractItemModel::rowsInserted, this, [this, list](const QModelIndex&, int first, int last) {
            for (int i = first; i <= last && i < list->count(); i++)
                watchInstance(list->at(i));
        });
        connect(list, &QAbstractItemModel::modelReset, this, [this, list] {
            for (int i = 0; i < list->count(); i++)
                watchInstance(list->at(i));
        });
    }
    // Windows asks before it logs off or shuts down: what closes then hands nothing over (Flow::closing).
    if (auto* gui = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(gui, &QGuiApplication::commitDataRequest, this, [this](QSessionManager&) { m_port->noteSessionEnding(); });
    // Closing: whatever is staged and may go in, goes in now.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_flow->closing(); });

    QTimer::singleShot(0, this, [this] {
#ifndef Q_OS_MACOS
        // The classic window's updater checks by itself too, with dialogs of its own, and it is
        // made just after the window. From here on this checks; the classic one only answers its
        // own menu.
        if (auto* classic = dynamic_cast<PrismExternalUpdater*>(APPLICATION->updater()))
            classic->standDown();
#endif
        gameMoved();
        m_flow->begin();
    });
}

Service::~Service()
{
    // The port first: nothing it still has in hand reaches the flow once that is gone.
    delete m_port;
    m_port = nullptr;
    delete m_flow;
    m_flow = nullptr;
}

void Service::watchInstance(BaseInstance* instance)
{
    if (!instance || m_watched.contains(instance))
        return;
    m_watched.insert(instance);
    connect(instance, &QObject::destroyed, this, [this, instance] { m_watched.remove(instance); });
    connect(instance, &BaseInstance::runningStatusChanged, this, &Service::gameMoved, Qt::UniqueConnection);
    connect(instance, &BaseInstance::minecraftRunningChanged, this, [this, instance](bool up) {
        if (up)
            m_playing.insert(instance->id());
        else
            m_playing.remove(instance->id());
        gameMoved();
    });
}

void Service::gameMoved()
{
    bool launching = false;
    bool running = false;
    if (InstanceList* list = APPLICATION->instances()) {
        for (int i = 0; i < list->count(); i++) {
            BaseInstance* instance = list->at(i);
            if (!instance || !instance->isRunning())
                continue;
            if (m_playing.contains(instance->id()))
                running = true;
            else
                launching = true;
        }
    }
    // A launch is counted from the moment it is asked for, before its instance says so.
    if (!APPLICATION->updatesAreAllowed() && !running)
        launching = true;
    m_flow->setGame(launching ? Flow::Game::Launching : running ? Flow::Game::Running : Flow::Game::None);
}

bool Service::offered() const
{
    return m_flow->way() != Flow::Way::None;
}

bool Service::hasInstaller() const
{
    const QString& installer = m_flow->places().installer;
    return !installer.isEmpty() && m_port->exists(installer);
}

QString Service::notesUrl(const QString& version) const
{
    return pageOf(m_flow->places().notesBase, version);
}

bool Service::startInstaller(const QStringList& args)
{
    m_ownStart = QStringList{ m_flow->places().installer } + args;
    return m_port->start(m_flow->places().installer, args);
}

void Service::setTester(bool on)
{
    // A scripted run may say it itself, without an account that has the badge.
    if (m_flow->tester() == on || (m_scripted && qEnvironmentVariableIsSet("PORTAL_UPDATE_TESTER")))
        return;
    APPLICATION->settings()->set(QStringLiteral("PortalTester"), on);
    m_flow->setTester(on);
}

QString Service::following() const
{
    if (m_settings->channel() != QLatin1String("beta"))
        return QStringLiteral("stable");
    const QStringList picked = m_flow->picked();
    return picked.isEmpty() ? QStringLiteral("beta") : kTests + picked.join(QLatin1Char(','));
}

void Service::follow(const QString& what)
{
    const QStringList picked = what.startsWith(kTests) ? namesIn(what.mid(kTests.size())) : QStringList();
    const bool early = !picked.isEmpty() || what == QLatin1String("beta");
    // The classic window's updater reads the launcher's own copy.
    APPLICATION->settings()->set(QStringLiteral("UpdaterBetaChannel"), early);
    APPLICATION->settings()->set(QStringLiteral("PortalTest"), picked.join(QLatin1Char(',')));
    // The channel goes off first and on last, so no look in between asks for every early version.
    if (!early)
        m_settings->setChannel(QStringLiteral("stable"));
    m_flow->follow(picked);
    if (early)
        m_settings->setChannel(QStringLiteral("beta"));
}

bool Service::chooseVersion(QString* why)
{
    if (!hasInstaller()) {
        if (why)
            *why = tr("This copy of Portal has no installer yet.");
        return false;
    }
    // The installer's own window, in modify mode on the install it was started from. From here on it
    // decides what this install becomes, so nothing staged goes in when Portal closes.
    if (!startInstaller({})) {
        if (why)
            *why = tr("The installer could not be started.");
        return false;
    }
    m_flow->leave();
    return true;
}

bool Service::repair(QString* why)
{
    if (!hasInstaller()) {
        if (why)
            *why = tr("This copy of Portal has no installer yet.");
        return false;
    }
    if (m_flow->game() != Flow::Game::None) {
        if (why)
            *why = tr("Close the game first: its files are in use while you play.");
        return false;
    }
    // The installer waits a minute for Portal to close, and a download can keep it open for longer.
    if (m_port->closeWaits()) {
        if (why)
            *why = tr("Let the downloads finish first: Portal closes for the repair.");
        return false;
    }
    // It waits for this Portal to close, checks every file, and opens Portal again once it is done.
    if (!startInstaller(
            { QStringLiteral("--repair"), QStringLiteral("--pid"), QString::number(m_flow->places().pid), QStringLiteral("--relaunch") })) {
        if (why)
            *why = tr("The installer could not be started.");
        return false;
    }
    m_flow->leave();
    // The installer checks every file, Portal's own too, so it closes to let them be replaced.
    m_port->quit();
    return true;
}

void Service::setCloseWaits(std::function<bool()> waits)
{
    m_port->setCloseWaits(std::move(waits));
}

QStringList Service::lastStart() const
{
    return m_ownStart.isEmpty() ? m_flow->lastStart() : m_ownStart;
}

}  // namespace SelfUpdate
