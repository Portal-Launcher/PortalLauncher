// SPDX-License-Identifier: GPL-3.0-only
#include "ShellWindow.h"

#include <QDir>
#include <QFontDatabase>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScreen>

#include "Application.h"
#include "FileSystem.h"
#include "ContentImageProvider.h"
#include "IconImageProvider.h"
#include "InstanceContent.h"
#include "InstanceDetail.h"
#include "InstanceItem.h"
#include "LibraryView.h"
#include "ShellAccounts.h"
#include "ShellApp.h"
#include "ShellCatalog.h"
#include "ShellLibrary.h"
#include "ShellSetup.h"
#include "ShellStore.h"
#include "WindowFrame.h"
#include "settings/SettingsObject.h"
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

Window::Window(QObject* parent) : QObject(parent) {}

Window::~Window()
{
    // The engine's objects reference the backend, so it goes first.
    delete m_engine;
    m_engine = nullptr;
}

bool Window::load()
{
    if (m_window)
        return true;

    initResources();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    m_store = new Store(FS::PathCombine(APPLICATION->dataRoot(), "portal-library.json"), this);
    m_library = new Library(m_store, this);
    m_app = new App(m_library, this);
    LibraryView::setLibrary(m_library);
#ifdef Q_OS_WIN
    m_app->setCustomChrome(APPLICATION->settings()->get("ShellCustomTitleBar").toBool());
#endif

    qmlRegisterSingletonInstance("Portal.Backend", 1, 0, "App", m_app);
    qmlRegisterSingletonInstance("Portal.Backend", 1, 0, "Library", m_library);
    qmlRegisterSingletonInstance("Portal.Backend", 1, 0, "Accounts", new Accounts(m_app, this));
    qmlRegisterSingletonInstance("Portal.Backend", 1, 0, "Catalog", new Catalog(m_library, this));
    qmlRegisterSingletonInstance("Portal.Backend", 1, 0, "Setup", new Setup(this));
    qmlRegisterType<LibraryView>("Portal.Backend", 1, 0, "LibraryView");
    qmlRegisterType<InstanceDetail>("Portal.Backend", 1, 0, "InstanceDetail");
    qmlRegisterType<InstanceContentView>("Portal.Backend", 1, 0, "InstanceContentView");
    qmlRegisterUncreatableType<ContentItem>("Portal.Backend", 1, 0, "InstanceContentItem", QStringLiteral("Files come from the instance's content"));
    qmlRegisterUncreatableType<InstanceItem>("Portal.Backend", 1, 0, "Instance", QStringLiteral("Instances come from Library"));

    m_engine = new QQmlApplicationEngine(this);
    m_engine->addImageProvider(QStringLiteral("icon"), new IconImageProvider);
    m_engine->addImageProvider(QStringLiteral("face"), new FaceImageProvider);
    m_engine->addImageProvider(QStringLiteral("content"), new ContentImageProvider);
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run: nothing may open outside the window, so the older
    // dialogs and the browser are left alone.
    if (UiDriver::requested()) {
        m_driver = new UiDriver(m_engine, this);
        m_app->setHeadless(true);
    }
#endif

    // Working on the interface is much faster when it loads from the source
    // tree: point PORTAL_QML_DIR at the folder that contains "Portal".
    const QString devDir = qEnvironmentVariable("PORTAL_QML_DIR");
    if (!devDir.isEmpty() && QDir(devDir).exists()) {
        m_engine->addImportPath(devDir);
        m_engine->load(QUrl::fromLocalFile(QDir(devDir).filePath(QStringLiteral("Portal/shell/AppWindow.qml"))));
    } else {
        m_engine->addImportPath(QStringLiteral("qrc:/portal/qml"));
        m_engine->load(QUrl(QStringLiteral("qrc:/portal/qml/Portal/shell/AppWindow.qml")));
    }
    if (m_engine->rootObjects().isEmpty())
        return false;

    m_window = qobject_cast<QQuickWindow*>(m_engine->rootObjects().constFirst());
    if (!m_window)
        return false;

    m_app->setWindow(m_window);
#ifdef LAUNCHER_UI_DRIVER
    if (m_driver)
        m_driver->attach(m_window);
#endif
#ifdef Q_OS_WIN
    if (m_app->customChrome() && !m_driver) {
        m_window->create();
        m_frame = new WindowFrame(m_window, this);
    }
#endif
    connect(m_window, &QQuickWindow::closing, this, [this] {
        saveGeometry();
        m_store->flush();
        emit closing();
    });
    return true;
}

void Window::restoreGeometry()
{
    const QStringList parts = APPLICATION->settings()->get("ShellWindowGeometry").toString().split(QLatin1Char(','));
    if (parts.size() != 5)
        return;
    const QRect rect(parts[0].toInt(), parts[1].toInt(), parts[2].toInt(), parts[3].toInt());
    // Only reuse a saved position that still lands on a connected screen.
    bool visible = false;
    for (const QScreen* screen : QGuiApplication::screens())
        visible = visible || screen->availableGeometry().intersects(rect);
    if (visible && rect.width() >= m_window->minimumWidth() && rect.height() >= m_window->minimumHeight())
        m_window->setGeometry(rect);
    if (parts[4] == QLatin1String("1"))
        m_window->setProperty("startMaximized", true);
}

void Window::saveGeometry()
{
    if (m_driver)
        return;
    const bool maximized = m_window->visibility() == QWindow::Maximized;
    // While maximized, geometry() is the screen; keep the last normal one.
    const QRect rect = maximized ? m_window->property("normalGeometry").toRect() : m_window->geometry();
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
        return;
    }
#endif
    restoreGeometry();
    if (minimized)
        m_window->showMinimized();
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
    m_window->raise();
    m_window->requestActivate();
}

}  // namespace Portal
