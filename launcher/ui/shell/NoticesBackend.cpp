// SPDX-License-Identifier: GPL-3.0-only
#include "NoticesBackend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QThread>

#include <algorithm>
#include <functional>

#include "Application.h"
#include "FileSystem.h"
#include "ShellApp.h"
#include "ShellWindow.h"

namespace Portal {

namespace {

// Several things found out at the same moment (a start, a friend list that arrives) are one message.
constexpr int GATHER_MS = 1200;
// After a game its window has just closed and the player is looking at something else.
constexpr int AFTER_GAME_MS = 2500;
constexpr int SAVE_MS = 800;

const QString OPEN = QStringLiteral("notices.open:");
const QString LIST = QStringLiteral("notices.list");

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

// On the window's thread, whoever calls. Dropped when the launcher is on its way out.
void onMain(std::function<void()> work)
{
    QCoreApplication* app = QCoreApplication::instance();
    if (!app)
        return;
    if (QThread::currentThread() == app->thread())
        work();
    else
        QMetaObject::invokeMethod(app, std::move(work), Qt::QueuedConnection);
}

}  // namespace

NoticeCentre* NoticeCentre::get()
{
    static QPointer<NoticeCentre> s_centre;
    if (!s_centre && !QCoreApplication::closingDown())
        s_centre = new NoticeCentre(QCoreApplication::instance());
    return s_centre;
}

NoticeCentre::NoticeCentre(QObject* parent) : QObject(parent), m_file(FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("portal-notices.json")))
{
    // Losing this file loses which news is old, nothing a player made: it starts again without a word.
    if (const auto data = m_file.read(); data && !m_book.fromJson(QJsonDocument::fromJson(*data).object()))
        m_file.damaged();

    m_book.setPlaying(!APPLICATION->updatesAreAllowed());
    connect(APPLICATION, &Application::updateAllowedChanged, this, [this](bool idle) {
        m_book.setPlaying(!idle);
        emit holdingChanged();
        if (idle)
            m_speak.start(AFTER_GAME_MS);
    });

    m_speak.setSingleShot(true);
    connect(&m_speak, &QTimer::timeout, this, &NoticeCentre::speak);
    m_save.setSingleShot(true);
    connect(&m_save, &QTimer::timeout, this, &NoticeCentre::save);
    m_end.setSingleShot(true);
    connect(&m_end, &QTimer::timeout, this, [this] { apply([this] { return m_book.tidy(now()); }); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (m_save.isActive()) {
            m_save.stop();
            save();
        }
    });
    if (m_book.count() > 0)
        touched();
}

void NoticeCentre::tell(const Notices::Notice& notice)
{
    onMain([notice] {
        if (NoticeCentre* centre = get())
            centre->apply([&] { return centre->m_book.tell(notice, now()); });
    });
}

void NoticeCentre::settle(const QString& key)
{
    onMain([key] {
        if (NoticeCentre* centre = get())
            centre->apply([&] { return centre->m_book.settle(key); });
    });
}

void NoticeCentre::settleAll(const QString& prefix)
{
    onMain([prefix] {
        if (NoticeCentre* centre = get())
            centre->apply([&] { return centre->m_book.settleAll(prefix); });
    });
}

void NoticeCentre::publish(const QString& source, const QVariantList& all)
{
    QList<Notices::Notice> notices;
    notices.reserve(all.size());
    for (const QVariant& one : all)
        notices.append(Notices::Notice::fromMap(one.toMap()));
    apply([&] { return m_book.publish(source, notices, now()); });
}

void NoticeCentre::apply(const std::function<bool()>& change)
{
    if (change())
        touched();
}

void NoticeCentre::touched()
{
    emit changed();
    if (!m_save.isActive())
        m_save.start(SAVE_MS);
    if (!m_book.playing() && !m_speak.isActive())
        m_speak.start(GATHER_MS);
    const qint64 end = m_book.nextEnd();
    if (end == 0) {
        m_end.stop();
    } else {
        // A timer counts to 24 days at most; one that wakes too early looks again.
        const qint64 left = std::clamp<qint64>(end - now(), 0, 24LL * 3600 * 1000);
        m_end.start(static_cast<int>(left) + 50);
    }
}

void NoticeCentre::see()
{
    apply([this] { return m_book.see(); });
}

void NoticeCentre::unfold(const QString& fold)
{
    if (!m_open.removeOne(fold))
        m_open.append(fold);
    emit changed();
}

void NoticeCentre::putAway(const QString& key)
{
    apply([&] { return m_book.putAway(key); });
}

void NoticeCentre::open(const QString& key)
{
    const auto notice = m_book.find(key);
    if (!notice)
        return;
    // Something to know has been known now. The rest stays until it is done.
    if (notice->act == Notices::Act::See)
        putAway(key);
    if (!notice->action.isEmpty())
        emit acted(notice->action, key);
    if (!notice->page.isEmpty() && App::current())
        emit App::current()->navigateRequested(notice->page, notice->args);
}

void NoticeCentre::greet()
{
    if (!m_book.playing() && !m_speak.isActive())
        m_speak.start(GATHER_MS);
}

void NoticeCentre::speak()
{
    // Said only where somebody can hear it: without a window it waits for one.
    if (!App::current())
        return;
    if (const auto saying = m_book.say(now())) {
        show(*saying);
        m_save.start(SAVE_MS);
    }
}

void NoticeCentre::show(const Notices::Saying& saying)
{
    App* app = App::current();
    const QString key = saying.key.isEmpty() ? LIST : OPEN + saying.key;
    const bool front = QGuiApplication::applicationState() == Qt::ApplicationActive && !m_labAway;
    if (!front && !app->headless() && QSystemTrayIcon::isSystemTrayAvailable() && QSystemTrayIcon::supportsMessages()) {
        if (!m_tray) {
            m_tray = new QSystemTrayIcon(QGuiApplication::windowIcon(), this);
            connect(m_tray, &QSystemTrayIcon::messageClicked, this, [this] {
                if (Window::active())
                    Window::active()->raise();
                pressed(m_trayKey);
            });
            // The icon is only there for as long as its message.
            connect(qGuiApp, &QGuiApplication::applicationStateChanged, m_tray, [this](Qt::ApplicationState state) {
                if (state == Qt::ApplicationActive)
                    m_tray->hide();
            });
        }
        m_trayKey = key;
        m_tray->show();
        m_tray->showMessage(saying.title, saying.detail, QGuiApplication::windowIcon(), 20 * 1000);
        return;
    }
    connect(app, &App::toastActionTriggered, this, &NoticeCentre::pressed, Qt::UniqueConnection);
    if (saying.button.isEmpty())
        app->toast(saying.kind, saying.title, saying.detail);
    else
        app->toastAction(saying.kind, saying.title, saying.detail, saying.button, key);
}

void NoticeCentre::pressed(const QString& toastKey)
{
    if (toastKey == LIST)
        emit listWanted();
    else if (toastKey.startsWith(OPEN))
        open(toastKey.mid(OPEN.size()));
}

void NoticeCentre::save()
{
    // A scripted run keeps its made-up news to itself only as long as its data folder: the same file, so it is proven too.
    const bool free = m_file.ready([this](const QByteArray& data) { return m_book.fromJson(QJsonDocument::fromJson(data).object()); });
    if (!free || !m_file.write(QJsonDocument(m_book.toJson()).toJson(QJsonDocument::Compact)).isEmpty())
        m_save.start(30 * 1000);
}

void NoticeCentre::lab(const QVariantMap& command)
{
#ifdef LAUNCHER_UI_DRIVER
    if (command.contains(QStringLiteral("away")))
        m_labAway = command.value(QStringLiteral("away")).toBool();
    if (command.contains(QStringLiteral("playing"))) {
        m_book.setPlaying(command.value(QStringLiteral("playing")).toBool());
        emit holdingChanged();
        if (!m_book.playing())
            m_speak.start(GATHER_MS);
    }
#else
    Q_UNUSED(command)
#endif
}

}  // namespace Portal
