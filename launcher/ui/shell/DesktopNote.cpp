// SPDX-License-Identifier: GPL-3.0-only
#include "DesktopNote.h"

#include <QGuiApplication>
#include <QIcon>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QTimer>

#include <utility>

#if defined(WITH_QTDBUS) && defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
#define NOTES_BY_BUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QVariantMap>
#endif

namespace Portal {

namespace {

constexpr int SHOWN_MS = 20 * 1000;

#ifdef NOTES_BY_BUS
const QString BUS_NAME = QStringLiteral("org.freedesktop.Notifications");
const QString BUS_PATH = QStringLiteral("/org/freedesktop/Notifications");

// The desktop reads the text as markup, and a friend's or a world's name can have anything in it.
QString plain(QString text)
{
    return text.replace(QLatin1Char('&'), QLatin1String("&amp;")).replace(QLatin1Char('<'), QLatin1String("&lt;")).replace(QLatin1Char('>'), QLatin1String("&gt;"));
}
#endif

}  // namespace

DesktopNote::DesktopNote(QObject* parent) : QObject(parent)
{
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive)
            takeBack();
    });
    connect(qGuiApp, &QCoreApplication::aboutToQuit, this, [this] { takeBack(); });
}

bool DesktopNote::show(const QString& title, const QString& detail, const QString& about, const QList<Answer>& answers)
{
    return showByBus(title, detail, about, answers) || showByTray(title, detail, about);
}

bool DesktopNote::showByTray(const QString& title, const QString& detail, const QString& about)
{
    if (!QSystemTrayIcon::isSystemTrayAvailable() || !QSystemTrayIcon::supportsMessages())
        return false;
    if (!m_tray) {
        m_tray = new QSystemTrayIcon(QGuiApplication::windowIcon(), this);
        connect(m_tray, &QSystemTrayIcon::messageClicked, this, [this] { emit pressed(m_trayAbout); });
    }
    m_trayAbout = about;
    // The icon is only there for as long as its message.
    m_tray->show();
    m_tray->showMessage(title, detail, QGuiApplication::windowIcon(), SHOWN_MS);
    return true;
}

void DesktopNote::takeBack()
{
    // One the desktop has not answered for yet is closed as soon as it does.
    m_round++;
    if (m_tray)
        m_tray->hide();
    const QList<uint> shown = std::exchange(m_shown, {}).keys();
    for (const uint id : shown)
        closeOnBus(id);
}

void DesktopNote::takeBack(const QString& about)
{
    m_asked.removeAll(about);
    if (m_tray && m_trayAbout == about)
        m_tray->hide();
    const QList<uint> shown = m_shown.keys(about);
    for (const uint id : shown) {
        m_shown.remove(id);
        closeOnBus(id);
    }
}

#ifdef NOTES_BY_BUS

bool DesktopNote::showByBus(const QString& title, const QString& detail, const QString& about, const QList<Answer>& answers)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return false;
    if (!m_listening) {
        m_listening = true;
        // No sender named: asking the bus who that is would wait for its answer. The number says whether it is ours.
        bus.connect(QString(), BUS_PATH, BUS_NAME, QStringLiteral("ActionInvoked"), this, SLOT(onAction(uint, QString)));
        bus.connect(QString(), BUS_PATH, BUS_NAME, QStringLiteral("ActivationToken"), this, SLOT(onToken(uint, QString)));
        bus.connect(QString(), BUS_PATH, BUS_NAME, QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint, uint)));
    }

    const QString app = QGuiApplication::desktopFileName();
    QDBusMessage ask = QDBusMessage::createMethodCall(BUS_NAME, BUS_PATH, BUS_NAME, QStringLiteral("Notify"));
    QStringList buttons{ QStringLiteral("default"), tr("Open Portal") };
    for (const Answer& one : answers)
        buttons << one.id << one.text;
    // 0: it stays until it is taken back.
    ask.setArguments({ QGuiApplication::applicationDisplayName(), 0U, app, title, plain(detail), buttons,
                       QVariantMap{ { QStringLiteral("desktop-entry"), app } }, answers.isEmpty() ? SHOWN_MS : 0 });
    m_asked.append(about);
    auto* answer = new QDBusPendingCallWatcher(bus.asyncCall(ask), this);
    connect(answer, &QDBusPendingCallWatcher::finished, this, [this, title, detail, about, round = m_round](QDBusPendingCallWatcher* done) {
        done->deleteLater();
        // Taken back before the desktop answered.
        const bool wanted = m_asked.removeOne(about) && round == m_round;
        const QDBusPendingReply<uint> reply = *done;
        if (reply.isError()) {
            if (wanted && !showByTray(title, detail, about))
                emit refused();
        } else if (wanted) {
            m_shown.insert(reply.value(), about);
        } else {
            closeOnBus(reply.value());
        }
    });
    return true;
}

void DesktopNote::closeOnBus(uint id)
{
    QDBusMessage ask = QDBusMessage::createMethodCall(BUS_NAME, BUS_PATH, BUS_NAME, QStringLiteral("CloseNotification"));
    ask.setArguments({ id });
    QDBusConnection::sessionBus().send(ask);
}

#else

bool DesktopNote::showByBus(const QString&, const QString&, const QString&, const QList<Answer>&)
{
    return false;
}

void DesktopNote::closeOnBus(uint) {}

#endif

void DesktopNote::onToken(uint id, const QString& token)
{
    // Wayland lets a window come forward only with the token of the press that asked for it. Qt reads it from here.
    if (!m_shown.contains(id))
        return;
    qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    // It is good for this one press, and a game started later must not inherit it.
    QTimer::singleShot(5000, this, [] { qunsetenv("XDG_ACTIVATION_TOKEN"); });
}

void DesktopNote::onAction(uint id, const QString& action)
{
    if (!m_shown.contains(id))
        return;
    const QString about = m_shown.value(id);
    if (action == QLatin1String("default"))
        emit pressed(about);
    else
        emit answered(about, action);
}

void DesktopNote::onClosed(uint id, uint)
{
    m_shown.remove(id);
}

}  // namespace Portal
