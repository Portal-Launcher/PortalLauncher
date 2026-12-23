// SPDX-License-Identifier: GPL-3.0-only
#include <QCoreApplication>
#include <QGuiApplication>
#include <QProcess>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

#include <algorithm>

#include "ui/shell/DesktopNote.h"

#if defined(WITH_QTDBUS) && defined(Q_OS_LINUX)
#define HAS_BUS
#include <QDBusConnection>
#endif

using Portal::DesktopNote;

// What a Linux desktop has in place of an icon beside the clock.
class FakeDesktop : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

   public:
    QStringList titles;
    QStringList details;
    QStringList actions;
    QList<uint> closed;

   public slots:
    Q_SCRIPTABLE uint Notify(const QString&, uint, const QString&, const QString& title, const QString& detail, const QStringList& buttons, const QVariantMap&, int)
    {
        titles.append(title);
        details.append(detail);
        actions = buttons;
        return static_cast<uint>(titles.size());
    }
    Q_SCRIPTABLE void CloseNotification(uint id) { closed.append(id); }

   signals:
    Q_SCRIPTABLE void ActionInvoked(uint id, const QString& action);
};

// On a bus of its own, so nothing shows up on the desktop of whoever runs it.
class DesktopNoteTest : public QObject {
    Q_OBJECT

   private slots:
    void initTestCase()
    {
#ifdef HAS_BUS
        if (qEnvironmentVariableIsEmpty("DESKTOP_NOTE_BUS"))
            QSKIP("There is no dbus-daemon here");
#else
        QSKIP("Only Linux is asked directly");
#endif
    }

#ifdef HAS_BUS
    void saysWhenNobodyShowsIt()
    {
        DesktopNote note;
        QSignalSpy refused(&note, &DesktopNote::refused);
        QVERIFY(note.show("Wren asks to join your world", "Open Portal to let them in."));
        QTRY_COMPARE(refused.count(), 1);
    }

    void showsWithoutATray()
    {
        FakeDesktop desktop;
        QDBusConnection other = QDBusConnection::connectToBus(qEnvironmentVariable("DESKTOP_NOTE_BUS"), "desktop");
        QVERIFY(other.isConnected());
        QVERIFY(other.registerObject("/org/freedesktop/Notifications", &desktop, QDBusConnection::ExportScriptableContents));
        QVERIFY(other.registerService("org.freedesktop.Notifications"));

        DesktopNote note;
        QSignalSpy pressed(&note, &DesktopNote::pressed);
        QVERIFY(note.show("Wren & Ash", "<b>Riverbend</b> & more"));
        QTRY_COMPARE(desktop.titles, QStringList{ "Wren & Ash" });
        QCOMPARE(desktop.details, QStringList{ "&lt;b&gt;Riverbend&lt;/b&gt; &amp; more" });
        QCOMPARE(desktop.actions.value(0), QString("default"));

        QTRY_VERIFY((emit desktop.ActionInvoked(1, "default"), QTest::qWait(50), pressed.count() > 0));
        // An older message still leads to its own thing.
        QVERIFY(note.show("The first", "", "first"));
        QVERIFY(note.show("The second", "", "second"));
        QTRY_COMPARE(desktop.titles.size(), 3);
        QTest::qWait(50);
        pressed.clear();
        emit desktop.ActionInvoked(2, "default");
        QTRY_COMPARE(pressed.count(), 1);
        QCOMPARE(pressed.first().first().toString(), QString("first"));

        // Somebody else's message is not ours to answer.
        pressed.clear();
        emit desktop.ActionInvoked(7, "default");
        QTest::qWait(200);
        QCOMPARE(pressed.count(), 0);

        note.takeBack();
        QTRY_COMPARE(desktop.closed.size(), 3);
        std::sort(desktop.closed.begin(), desktop.closed.end());
        QCOMPARE(desktop.closed, (QList<uint>{ 1, 2, 3 }));

        // Taken back before the desktop has answered.
        QVERIFY(note.show("Later", ""));
        note.takeBack();
        QTRY_COMPARE(desktop.closed, (QList<uint>{ 1, 2, 3, 4 }));
    }
#endif
};

int main(int argc, char* argv[])
{
#ifdef HAS_BUS
    QProcess bus;
    bus.start("dbus-daemon", { "--session", "--nofork", "--nopidfile", "--print-address" });
    if (bus.waitForStarted(5000) && bus.waitForReadyRead(5000)) {
        const QByteArray address = bus.readLine().trimmed();
        qputenv("DBUS_SESSION_BUS_ADDRESS", address);
        qputenv("DESKTOP_NOTE_BUS", address);
    }
    qputenv("QT_QPA_PLATFORM", "offscreen");
    int failed = 1;
    {
        QGuiApplication app(argc, argv);
        DesktopNoteTest test;
        failed = QTest::qExec(&test, argc, argv);
    }
    bus.kill();
    bus.waitForFinished(5000);
    return failed;
#else
    QCoreApplication app(argc, argv);
    DesktopNoteTest test;
    return QTest::qExec(&test, argc, argv);
#endif
}

#include "DesktopNote_test.moc"
