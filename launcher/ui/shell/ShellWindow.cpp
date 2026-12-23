// SPDX-License-Identifier: GPL-3.0-only
#include "ShellWindow.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QJSEngine>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QUrl>

#include "ActivityLedger.h"
#include "Application.h"
#include "FileSystem.h"
#include "SetAside.h"
#include "ContentImageProvider.h"
#include "DiscoverBackend.h"
#include "DiscoverImageProvider.h"
#include "DiscoverJob.h"
#include "DiscoverList.h"
#include "IconImageProvider.h"
#include "InstanceContent.h"
#include "InstanceDetail.h"
#include "InstanceGoodSets.h"
#include "InstanceItem.h"
#include "InstancePackNotes.h"
#include "LibraryView.h"
#include "ShellAccounts.h"
#include "ShellApp.h"
#include "ShellCatalog.h"
#include "ShellGraphicsWarm.h"
#include "ShellLibrary.h"
#include "ShellSetup.h"
#include "ShellStore.h"
#include "WardrobeBackend.h"
#include "WardrobeFollow.h"
#include "GameWay.h"
#include "OnlyHere.h"
#include "OptionsFollow.h"
#include "PackShelf.h"
#include "SyncBackend.h"
#include "Gamepad.h"
#include "GuidesBackend.h"
#include "WindowFrame.h"
#include "WindowPlace.h"
#include "HomeFeed.h"
#include "skin/SkinTypes.h"
#include "SettingsBackend.h"
#include "SettingsRuntime.h"
#include "SettingsStorage.h"
#include "FriendsBackend.h"
#include "LibraryJobs.h"
#include "PlayWayIn.h"
#include "ShellPalette.h"
#include "settings/SettingsObject.h"
#include "SettingsJavaGet.h"
#include "PortalUpdate.h"
#include "SettingsSourceUpdate.h"
#include "JoinMods.h"
#include "HelpDesk.h"
#include "PackCrew.h"
#include "SharedWorlds.h"
#include "TogetherBackend.h"
#include "SyncedFolders.h"
#include "ThemeShare.h"
#include "ConnectionBackend.h"
#include "DiagnosticsBackend.h"
#include "NoticesBackend.h"
#include "WorldMapImages.h"
#include "WorldSpaceBackend.h"
#include "WorldTrialBackend.h"
#include "UpdatesBackend.h"
#include "WorldMove.h"
#include "FavoritesBackend.h"
#include "CreatorsBackend.h"
#include "PlayedWith.h"
#include "QueueLeft.h"
#include "PackLinks.h"
#include "ReviewsBackend.h"
#include "StorefrontBackend.h"
#include "PeopleBackend.h"
#include "StatsBackend.h"
#include "EveningsBackend.h"
#include "YearBackend.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

// Resources in a static library are only registered when something asks for them,
// and the window can be created before main() gets to its own list.
static void initResources()
{
    Q_INIT_RESOURCE(portal);
    Q_INIT_RESOURCE(portal_qml);
}

namespace Portal {

Window* Window::s_active = nullptr;

namespace {

// The window owns its backend objects; the engine only borrows them.
QObject* lend(QObject* object)
{
    if (object)
        QJSEngine::setObjectOwnership(object, QJSEngine::CppOwnership);
    return object;
}

// QML keeps the first registration of a name for the life of the process, so a
// second window that registered its own objects would still be handed the first
// one's, which are gone by then. The names are registered once and look the
// objects up in whichever window is current when an engine asks.
void registerBackend()
{
    static bool done = false;
    if (done)
        return;
    done = true;

    const char* uri = "Portal.Backend";
    qmlRegisterSingletonType<App>(uri, 1, 0, "App", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->app() : nullptr); });
    qmlRegisterSingletonType<Library>(uri, 1, 0, "Library", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->library() : nullptr); });
    qmlRegisterSingletonType<Accounts>(uri, 1, 0, "Accounts", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->accounts() : nullptr); });
    qmlRegisterSingletonType<Catalog>(uri, 1, 0, "Catalog", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->catalog() : nullptr); });
    qmlRegisterSingletonType<Setup>(uri, 1, 0, "Setup", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->setup() : nullptr); });
    qmlRegisterSingletonType<WardrobeBackend>(uri, 1, 0, "Wardrobe", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->wardrobe() : nullptr); });
    qmlRegisterSingletonType<SettingsSyncBackend>(uri, 1, 0, "SettingsSync", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->sync() : nullptr); });
    qmlRegisterType<LibraryView>(uri, 1, 0, "LibraryView");
    qmlRegisterType<InstanceDetail>(uri, 1, 0, "InstanceDetail");
    qmlRegisterType<InstanceContentView>(uri, 1, 0, "InstanceContentView");
    WorldSpaceView::registerTypes(uri);
    WorldTrialView::registerTypes(uri);
    qmlRegisterType<InstancePackNotes>(uri, 1, 0, "InstancePackNotes");
    qmlRegisterUncreatableType<ContentItem>(uri, 1, 0, "InstanceContentItem", QStringLiteral("Files come from the instance's content"));
    qmlRegisterUncreatableType<InstanceItem>(uri, 1, 0, "Instance", QStringLiteral("Instances come from Library"));
    qmlRegisterSingletonType<Feed>(uri, 1, 0, "Feed", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->feed() : nullptr); });
    // The skin viewer, the editor document and the stills the wardrobe page draws with (import Portal.Skin).
    SkinKit::registerTypes();
    qmlRegisterSingletonType<Settings>(uri, 1, 0, "Settings", [](QQmlEngine* engine, QJSEngine*) -> QObject* {
        Settings* settings = Window::active() ? Window::active()->settings() : nullptr;
        // A new language has to reach the text in this engine.
        if (settings)
            settings->setEngine(engine);
        return lend(settings);
    });
    qmlRegisterSingletonType<Storage>(uri, 1, 0, "Storage", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->storage() : nullptr); });
    qmlRegisterSingletonType<Runtime>(uri, 1, 0, "Runtime", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->runtime() : nullptr); });
    Friends::registerTypes(uri);
    // Discover is made the first time something asks for it, and lives as long as its window.
    qmlRegisterSingletonType<Discover>(uri, 1, 0, "Discover", [](QQmlEngine*, QJSEngine*) -> QObject* {
        Window* window = Window::active();
        if (window && window->app())
            Discover::ensure(window->library(), window->app(), window);
        if (window && window->activity())
            window->activity()->watchDiscover(Discover::active());
        return lend(Discover::active());
    });
    qmlRegisterUncreatableType<DiscoverJob>(uri, 1, 0, "DiscoverJob", QStringLiteral("Jobs come from Discover"));
    qmlRegisterUncreatableType<DiscoverList>(uri, 1, 0, "DiscoverList", QStringLiteral("The results come from Discover"));
    qmlRegisterSingletonType<PaletteBackend>(uri, 1, 0, "Palette", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->palette() : nullptr); });
    qmlRegisterSingletonType<Guides>(uri, 1, 0, "Guides", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Guides::of(Window::active())); });
    qmlRegisterSingletonType<LibraryJobs>(uri, 1, 0, "LibraryJobs", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->jobs() : nullptr); });
    // Two small things the settings page asks for, each made when the page first names it.
    qmlRegisterSingletonType<JavaGet>(uri, 1, 0, "JavaGet", [](QQmlEngine*, QJSEngine*) -> QObject* {
        Window* window = Window::active();
        JavaGet* java = JavaGet::of(window, window ? window->app() : nullptr);
        if (window && window->activity())
            window->activity()->watchJava(java);
        return lend(java);
    });
    qmlRegisterSingletonType<Activity>(uri, 1, 0, "Activity", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->activity() : nullptr); });
    qmlRegisterSingletonType<SourceUpdate>(uri, 1, 0, "SourceUpdate", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(SourceUpdate::of(Window::active())); });
    qmlRegisterSingletonType<PortalUpdate>(uri, 1, 0, "PortalUpdate", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(PortalUpdate::of(Window::active())); });
    qmlRegisterSingletonType<SyncedFolders>(uri, 1, 0, "SyncedFolders", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(SyncedFolders::of(Window::active())); });
    qmlRegisterSingletonType<WayIn>(uri, 1, 0, "WayIn", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Window::active() ? Window::active()->wayIn() : nullptr); });
    qmlRegisterSingletonType<ThemeShare>(uri, 1, 0, "ThemeShare", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(ThemeShare::of(Window::active())); });
    qmlRegisterSingletonType<Connection>(uri, 1, 0, "Connection", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Connection::of(Window::active())); });
    qmlRegisterSingletonType<Diagnostics>(uri, 1, 0, "Diagnostics", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Diagnostics::of(Window::active())); });
    qmlRegisterSingletonType<UpdatesBackend>(uri, 1, 0, "Updates", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(UpdatesBackend::of(Window::active())); });
    qmlRegisterSingletonType<JoinMods>(uri, 1, 0, "JoinMods", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(JoinMods::of(Window::active())); });
    qmlRegisterSingletonType<OnlyHere>(uri, 1, 0, "OnlyHere", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(OnlyHere::get()); });
    qmlRegisterSingletonType<WardrobeFollow>(uri, 1, 0, "WardrobeFollow", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(WardrobeFollow::get()); });
    qmlRegisterSingletonType<OptionsFollow>(uri, 1, 0, "OptionsFollow", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(OptionsFollow::get()); });
    qmlRegisterSingletonType<Together>(uri, 1, 0, "Together", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Together::of(Window::active())); });
    qmlRegisterSingletonType<HelpDesk>(uri, 1, 0, "HelpDesk", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(HelpDesk::of(Window::active())); });
    qmlRegisterSingletonType<PackCrew>(uri, 1, 0, "Crew", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(PackCrew::of(Window::active())); });
    qmlRegisterSingletonType<SharedWorlds>(uri, 1, 0, "SharedWorlds", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(SharedWorlds::of(Window::active())); });
    qmlRegisterSingletonType<FavoritesBackend>(uri, 1, 0, "Favorites", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(FavoritesBackend::of(Window::active())); });
    qmlRegisterSingletonType<CreatorsBackend>(uri, 1, 0, "Creators", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(CreatorsBackend::of(Window::active())); });
    qmlRegisterSingletonType<ReviewsBackend>(uri, 1, 0, "Reviews", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(ReviewsBackend::of(Window::active())); });
    qmlRegisterSingletonType<StorefrontBackend>(uri, 1, 0, "Storefront", [](QQmlEngine*, QJSEngine*) -> QObject* {
        // The creators and the people somebody follows have a section on the page, so they are there before it is.
        CreatorsBackend::of(Window::active());
        ReviewsBackend::of(Window::active());
        return lend(StorefrontBackend::of(Window::active()));
    });
    qmlRegisterSingletonType<PeopleBackend>(uri, 1, 0, "People", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(PeopleBackend::of(Window::active())); });
    qmlRegisterSingletonType<StatsBackend>(uri, 1, 0, "Stats", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(StatsBackend::of(Window::active())); });
    qmlRegisterSingletonType<EveningsBackend>(uri, 1, 0, "Evenings", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(EveningsBackend::of(Window::active())); });
    qmlRegisterSingletonType<YearBackend>(uri, 1, 0, "Year", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(YearBackend::of(Window::active())); });
    qmlRegisterUncreatableType<FavoritesModel>(uri, 1, 0, "FavoritesModel", QStringLiteral("The list comes from Favorites"));
    qmlRegisterSingletonType<NoticeCentre>(uri, 1, 0, "Notices", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(NoticeCentre::get()); });
    qmlRegisterSingletonType<Gamepad>(uri, 1, 0, "Gamepad", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Gamepad::of(Window::active())); });
}

}  // namespace

Window::Window(QObject* parent) : QObject(parent) {}

Window::~Window()
{
    if (m_discoverImages)
        m_discoverImages->leave();
    // The engine's objects reference the backend, so it goes first.
    delete m_engine;
    m_engine = nullptr;
    if (s_active == this) {
        s_active = nullptr;
        LibraryView::setSource(nullptr);
    }
}

bool Window::load()
{
    if (m_window)
        return true;

#ifdef LAUNCHER_UI_DRIVER
    // For checking the fall back to the classic window without breaking anything.
    if (UiDriver::requested() && qEnvironmentVariable("PORTAL_UI_FAIL") == QLatin1String("load"))
        return false;
#endif

    initResources();
    static bool styled = false;
    if (!styled) {
        styled = true;
        QQuickStyle::setStyle(QStringLiteral("Basic"));
    }
    registerBackend();

    // First, so every backend made below can put its long jobs on it.
    m_activity = new Activity(this);
    m_store = new Store(FS::PathCombine(APPLICATION->dataRoot(), "portal-library.json"), this);
    m_library = new Library(m_store, this);
    m_app = new App(m_library, this);
    m_accounts = new Accounts(m_app, this);
    m_catalog = new Catalog(m_library, this);
    m_setup = new Setup(this);
    m_feed = new Feed(m_library, m_app, this);
    // The servers on Home are asked again as soon as there is something to ask them through.
    connect(Connection::of(this), &Connection::cameBack, m_feed, &Feed::refresh);
    m_settings = new Settings(m_app, m_library, this);
    m_storage = new Storage(m_app, m_library, this);
    m_runtime = new Runtime(this);
    m_settings->setFolderBytes([storage = m_storage](const QString& path) { return storage->bytesIn(path); });
    connect(m_storage, &Storage::instancesChanged, m_settings, &Settings::foldersChanged);
    m_sync = new SettingsSyncBackend(m_library, m_app, Sync::Service::instance(), this);
    // Keys, sound, language and chat of the other PCs, from the start and not from a visit to its page.
    OptionsFollow::start();
    // Downloads leave the line to whoever plays.
    GameWay::start();
    PackShelf::start();
    WardrobeFollow::start();
    // Portal's own updates, from the start: what the last start fetched, and the first check.
    PortalUpdate::of(this);
    // Saves the mods of an instance each time its game closes cleanly, for "go back to the last working set".
    new GoodSetRecorder(m_library, this);
    // Says so when instances are in a folder a cloud client keeps in sync, and moves them out of it.
    auto* synced = new SyncedFolders(m_app, m_library, m_store, this);
    connect(m_settings, &Settings::instanceFolderAdded, synced, &SyncedFolders::look);
    LibraryView::setSource(m_library);
    // Made now, not when a page asks: links handed to the launcher at start come in through it.
    m_wayIn = new WayIn(m_app, m_library, this);
    // Looks for mod updates on its own from the start, whether or not a page asks.
    UpdatesBackend::of(this);
    // An instance that is on a new version and still waits for its mods.
    new WorldMove(m_library, this);
    // What waits for the player. Made now, so what came in without a window is said in this one.
    NoticeCentre::get()->greet();
    CreatorsBackend::startFor(this);
    // A friend who asks to compare is on the bell, whether or not a page about people was opened.
    PeopleBackend::of(this);
    // Notes from the first game on what was played with, for whoever rates it later.
    PlayedWith::of(this);
    // Installs that were waiting when Portal last closed are offered again.
    QueueLeft::of(this);
    ReviewsBackend::startFor(this);
    PackLinks::startFor(this);
    // An outfit tied to an instance goes on as it starts, whether or not the wardrobe was opened.
    connect(m_library, &Library::launchStarting, this, [this](const QString& instanceId, const QString& accountId, bool offline) {
        if (WardrobeBackend* wardrobe = this->wardrobe())
            wardrobe->wearForLaunch(instanceId, accountId, offline);
    });
    s_active = this;
#ifdef Q_OS_WIN
    m_app->setCustomChrome(APPLICATION->settings()->get("ShellCustomTitleBar").toBool());
#endif

    qDebug() << "<> Shell: backend made.";
    // Qt's script engine collects garbage in slices by default. Now and then a page that was
    // built while such a collection was under way lost the properties of what is inside its
    // dialogs: "Cannot find member data" warnings, labels reading undefined, and once a crash
    // inside Qt6Qml. It showed in about one run in six right after the QML had changed (when
    // pages take longest to build) and in none of as many runs with the collection done in one
    // go, which is what this asks for. It has to be said before the engine exists; anyone who
    // set the variable themselves is left alone.
    if (!qEnvironmentVariableIsSet("QV4_GC_TIMELIMIT"))
        qputenv("QV4_GC_TIMELIMIT", "0");
    // Working on the interface is much faster when it loads from the source
    // tree: point PORTAL_QML_DIR at the folder that contains "Portal".
    const QString devDir = qEnvironmentVariable("PORTAL_QML_DIR");
    const bool fromDisk = !devDir.isEmpty() && QDir(devDir).exists();
    // Files that get edited must not go through Qt's cache of compiled pages. Qt maps a cached page into memory
    // and keeps module names as pointers into it. Once something the page uses was edited, Qt writes a new cache
    // file over the mapped one, and what Windows then drops because memory is short comes back as zeros. Qt no
    // longer knows it has set up "QtQuick", does it again ("Cannot install element ... into protected module"),
    // and no page opens until a restart. Has to be said before the engine exists.
    if (fromDisk && !qEnvironmentVariableIsSet("QML_DISK_CACHE"))
        qputenv("QML_DISK_CACHE", "aot");
    m_engine = new QQmlApplicationEngine(this);
    m_engine->addImageProvider(QStringLiteral("icon"), new IconImageProvider);
    m_engine->addImageProvider(QStringLiteral("face"), new FaceImageProvider);
    m_engine->addImageProvider(QStringLiteral("content"), new ContentImageProvider);
    m_engine->addImageProvider(QStringLiteral("shot"), new ShotImageProvider);
    SkinKit::registerProviders(m_engine);
    m_discoverImages = new DiscoverImageProvider;
    m_engine->addImageProvider(QStringLiteral("discover"), m_discoverImages);
    m_engine->addImageProvider(QStringLiteral("worldmap"), new WorldMapImages);
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run: nothing may open outside the window, so the older
    // dialogs and the browser are left alone.
    if (UiDriver::requested()) {
        m_driver = new UiDriver(m_engine, this);
        m_app->setHeadless(true);
    }
#endif

    if (fromDisk) {
        m_engine->addImportPath(devDir);
        m_engine->load(QUrl::fromLocalFile(QDir(devDir).filePath(QStringLiteral("Portal/shell/AppWindow.qml"))));
    } else {
        m_engine->addImportPath(QStringLiteral("qrc:/portal/qml"));
        m_engine->load(QUrl(QStringLiteral("qrc:/portal/qml/Portal/shell/AppWindow.qml")));
    }
    if (m_engine->rootObjects().isEmpty())
        return false;
    qDebug() << "<> Shell: scene loaded.";

    m_window = qobject_cast<QQuickWindow*>(m_engine->rootObjects().constFirst());
    if (!m_window)
        return false;

    m_app->setWindow(m_window);
#ifdef LAUNCHER_UI_DRIVER
    if (m_driver)
        m_driver->attach(m_window);
#endif
#ifdef Q_OS_WIN
    // Scripted runs get the frame too: closing with it in place is what once looped for a minute.
    if (m_app->customChrome()) {
        m_window->create();
        m_frame = new WindowFrame(m_window, this);
        connect(m_app, &App::frameTinted, m_frame, &WindowFrame::setBorderColor);
        // The window said its tone while it loaded, before there was a frame to hear it.
        QMetaObject::invokeMethod(m_window, "tintFrame");
    }
#endif
    connect(m_window, &QQuickWindow::closing, this, [this] {
        // The window asks first while something on the activity list is not finished (AppWindow's
        // onClosing turns this close down by the same rule), and closes for good once it is.
        if (m_activity->busy() > 0 && !m_activity->leaving())
            return;
        saveGeometry();
        m_store->flush();
#ifdef LAUNCHER_UI_DRIVER
        // A scripted run that closes the window ends there, with what it found written down.
        if (m_driver)
            m_driver->windowClosed();
#endif
        emit closing();
    });

    // Without a handler Qt Quick ends the whole program when the graphics cannot
    // be set up. The signal can come from the render thread, so it is passed on.
    connect(
        m_window, &QQuickWindow::sceneGraphError, this,
        [this](QQuickWindow::SceneGraphError, const QString& message) { handleSceneError(message); }, Qt::QueuedConnection);
    // The first frame is what says the interface works; having the objects is not enough.
    connect(
        m_window, &QQuickWindow::frameSwapped, this,
        [this] {
            if (m_framed.exchange(true))
                return;
            releaseWarmGraphics();
            qDebug() << "<> Shell: first frame.";
            QMetaObject::invokeMethod(
                this,
                [this] {
                    emit ready();
                    deliverNotices();
                },
                Qt::QueuedConnection);
        },
        Qt::DirectConnection);
    return true;
}

WardrobeBackend* Window::wardrobe()
{
    if (!m_wardrobe && m_app)
        m_wardrobe = new WardrobeBackend(m_app, this);
    return m_wardrobe;
}

PaletteBackend* Window::palette()
{
    if (!m_palette && m_library)
        m_palette = new PaletteBackend(m_library, this);
    return m_palette;
}

LibraryJobs* Window::jobs()
{
    if (!m_jobs && m_library)
        m_jobs = new LibraryJobs(m_library, m_app, this);
    return m_jobs;
}

void Window::handleSceneError(const QString& reason)
{
    if (m_failed)
        return;
    m_failed = true;
    qWarning() << "The new interface cannot draw:" << reason;
    emit failed(reason);
}

// Things that went wrong before the window existed (a damaged settings file) are
// shown once it is up, and ones that happen later are shown as they come.
void Window::deliverNotices()
{
    auto show = [this] {
        // In the bell: most of it was found out before there was a window, by nobody's press.
        for (const Store::Notice& notice : m_store->takeNotices()) {
            Notices::Notice n;
            n.key = QStringLiteral("store.") + notice.title;
            n.stamp = notice.detail;
            n.act = Notices::Act::See;
            n.weight = Notices::Weight::Now;
            n.icon = QStringLiteral("triangle-alert");
            n.title = notice.title;
            n.detail = notice.detail;
            NoticeCentre::tell(n);
        }
        // The launcher's own settings files, damaged and copied aside (see SetAside).
        for (const SetAside::Kept& kept : SetAside::take()) {
            const QFileInfo file(kept.file);
            const QString detail = kept.copy.isEmpty() ? kept.why
                                                       : tr("%1 The file as it was is kept next to it as %2.").arg(kept.why, QFileInfo(kept.copy).fileName());
            const QString title = kept.what == SetAside::Kept::What::Unreadable ? tr("%1 cannot be read")
                                  : kept.what == SetAside::Kept::What::NotSaved ? tr("%1 cannot be saved")
                                  : kept.what == SetAside::Kept::What::Newer    ? tr("%1 is from a newer Portal")
                                                                                : tr("%1 was damaged");
            Notices::Notice n;
            n.key = QStringLiteral("setaside.") + file.absoluteFilePath();
            n.stamp = QString::number(static_cast<int>(kept.what)) + QLatin1Char('|') + (kept.copy.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : kept.copy);
            n.act = Notices::Act::Fix;
            n.weight = Notices::Weight::Now;
            n.icon = QStringLiteral("triangle-alert");
            n.title = title.arg(file.fileName());
            n.detail = detail;
            n.button = tr("Open the folder");
            n.action = QStringLiteral("setaside.folder");
            // Said again by the next start when it is still so.
            n.passing = kept.copy.isEmpty();
            NoticeCentre::tell(n);
        }
    };
    connect(m_store, &Store::noticesChanged, this, show);
    connect(SetAside::notifier(), &SetAside::Notifier::kept, this, show);
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, [this](const QString& action, const QString& key) {
        if (action != QLatin1String("setaside.folder") || active() != this)
            return;
        m_app->openFolder(QFileInfo(key.mid(int(qstrlen("setaside.")))).absolutePath());
        // Seen where it lies, there is no more to do about it here.
        NoticeCentre::settle(key);
    });
    QTimer::singleShot(900, this, show);
}

void Window::say(const QString& kind, const QString& title, const QString& detail)
{
    QTimer::singleShot(m_framed ? 0 : 900, this, [this, kind, title, detail] { m_app->toast(kind, title, detail); });
}

void Window::restoreGeometry()
{
    const QStringList parts = APPLICATION->settings()->get("ShellWindowGeometry").toString().split(QLatin1Char(','));
    const QRect saved = parts.size() == 5 ? QRect(parts[0].toInt(), parts[1].toInt(), parts[2].toInt(), parts[3].toInt()) : QRect();

    // The screen the saved shape is mostly on, if that screen is still connected.
    const QScreen* home = QGuiApplication::primaryScreen();
    qint64 most = 0;
    for (const QScreen* screen : QGuiApplication::screens()) {
        const QRect shared = screen->availableGeometry().intersected(saved);
        const qint64 area = shared.isValid() ? qint64(shared.width()) * shared.height() : 0;
        if (area > most) {
            most = area;
            home = screen;
        }
    }
    if (!home)
        return;

    const QSize usual(m_window->width(), m_window->height());
    const QSize least(m_window->minimumWidth(), m_window->minimumHeight());
    const QRect rect = openingRect(most > 0 ? saved : QRect(), home->availableGeometry(), usual, least);
    m_window->setGeometry(rect);
    // The shape the window goes back to from maximized, and the one saved on the way out.
    m_window->setProperty("normalGeometry", QRectF(rect));
    if (parts.size() == 5 && parts[4] == QLatin1String("1"))
        m_window->setProperty("startMaximized", true);
}

void Window::saveGeometry()
{
    if (m_driver)
        return;
    // A window closed from the taskbar while minimized may have been maximized before that.
    const bool maximized = m_window->windowStates().testFlag(Qt::WindowMaximized);
    // Only an ordinary window's shape is its own. Maximized, geometry() is the screen, so the
    // shape it had before is the one to keep.
    const bool ordinary = m_window->visibility() == QWindow::Windowed;
    const QRect rect = ordinary ? m_window->geometry() : m_window->property("normalGeometry").toRectF().toRect();
    if (!rect.isValid())
        return;
    APPLICATION->settings()->set("ShellWindowGeometry", QStringLiteral("%1,%2,%3,%4,%5")
                                                             .arg(rect.x())
                                                             .arg(rect.y())
                                                             .arg(rect.width())
                                                             .arg(rect.height())
                                                             .arg(maximized ? 1 : 0));
}

void Window::show(bool minimized)
{
    if (!m_window)
        return;
#ifdef LAUNCHER_UI_DRIVER
    if (m_driver) {
        m_driver->show();
        if (qEnvironmentVariable("PORTAL_UI_FAIL") == QLatin1String("scene"))
            emit m_window->sceneGraphError(QQuickWindow::ContextNotAvailable, QStringLiteral("Simulated: no usable graphics"));
        return;
    }
#endif
    restoreGeometry();
    if (minimized)
        m_window->showMinimized();
    // Started from Big Picture or a Deck's Game Mode: a television or the Deck's own screen, whole.
    else if (Gamepad::startedBigScreen())
        m_window->showFullScreen();
    else if (m_window->property("startMaximized").toBool())
        m_window->showMaximized();
    else
        m_window->show();
}

void Window::raise()
{
    if (!m_window)
        return;
    if (m_window->visibility() == QWindow::Minimized)
        m_window->showNormal();
    else if (!m_window->isVisible())
        m_window->show();
    m_window->raise();
    m_window->requestActivate();
}

}  // namespace Portal
