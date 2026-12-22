// SPDX-License-Identifier: GPL-3.0-only
#include <QTemporaryDir>
#include <QTest>

#include <cstring>

#include <fcntl.h>
#include <linux/joystick.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ui/shell/LinuxJoysticks.h"

using Portal::LinuxJoysticks;

// A pipe stands in for /dev/input/js0: it gives the same events, and says nothing about itself, so the usual layout counts.
class LinuxJoysticksTest : public QObject {
    Q_OBJECT

    static void send(int pipe, int type, int number, int value)
    {
        js_event event{};
        event.type = static_cast<__u8>(type);
        event.number = static_cast<__u8>(number);
        event.value = static_cast<__s16>(value);
        QCOMPARE(::write(pipe, &event, sizeof event), static_cast<ssize_t>(sizeof event));
    }

   private slots:
    void test_noneThere()
    {
        QTemporaryDir folder;
        LinuxJoysticks pads(folder.path());
        QCOMPARE(pads.scan(), 0);
        QCOMPARE(pads.read().buttons, 0u);
    }

    void test_readsAndLetsGo()
    {
        QTemporaryDir folder;
        const QByteArray path = folder.filePath("js0").toLocal8Bit();
        QCOMPARE(::mkfifo(path.constData(), 0600), 0);
        // Both ends, so that opening to write does not wait for a reader.
        const int pipe = ::open(path.constData(), O_RDWR | O_NONBLOCK);
        QVERIFY(pipe >= 0);
        LinuxJoysticks pads(folder.path());
        QCOMPARE(pads.scan(), 1);

        // Triggers before their first move say 0, which is half way: nobody is pressing them.
        send(pipe, JS_EVENT_AXIS | JS_EVENT_INIT, 2, 0);
        send(pipe, JS_EVENT_AXIS | JS_EVENT_INIT, 5, 0);
        QCOMPARE(pads.read().lt, 0.0);
        QCOMPARE(pads.read().rt, 0.0);

        send(pipe, JS_EVENT_BUTTON, 0, 1);       // A
        send(pipe, JS_EVENT_BUTTON, 2, 1);       // X
        send(pipe, JS_EVENT_AXIS, 1, -32767);    // left stick up
        send(pipe, JS_EVENT_AXIS, 6, 32767);     // the pad, right
        send(pipe, JS_EVENT_AXIS, 5, -32767);    // right trigger let go, then pressed
        send(pipe, JS_EVENT_AXIS, 5, 32767);
        auto state = pads.read();
        QCOMPARE(state.buttons, 0x1000u | 0x4000u | 0x0008u);
        QCOMPARE(state.ly, 1.0);
        QCOMPARE(state.rt, 1.0);

        send(pipe, JS_EVENT_BUTTON, 0, 0);
        send(pipe, JS_EVENT_BUTTON, 2, 0);
        send(pipe, JS_EVENT_AXIS, 6, 0);
        QCOMPARE(pads.read().buttons, 0u);

        // Unplugged.
        ::unlink(path.constData());
        ::close(pipe);
        QCOMPARE(pads.scan(), 0);
    }
};

QTEST_GUILESS_MAIN(LinuxJoysticksTest)

#include "LinuxJoysticks_test.moc"
