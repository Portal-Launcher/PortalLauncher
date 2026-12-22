// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QtGlobal>

#include <memory>
#include <vector>

namespace Portal {

// Reads the controllers Linux lists as /dev/input/js0 and on: Xbox, PlayStation and Switch ones, and the one Steam makes out
// of a Steam Deck's own controls. What it answers is laid out as XInput lays it out, so Gamepad reads both the same way.
class LinuxJoysticks {
   public:
    // XInput's buttons (Gamepad.cpp), sticks from -1 to 1 with up positive, triggers from 0 to 1.
    struct State {
        quint32 buttons = 0;
        qreal lx = 0;
        qreal ly = 0;
        qreal rx = 0;
        qreal ry = 0;
        qreal lt = 0;
        qreal rt = 0;
    };

    explicit LinuxJoysticks(QString folder = QStringLiteral("/dev/input"));
    ~LinuxJoysticks();
    LinuxJoysticks(const LinuxJoysticks&) = delete;
    LinuxJoysticks& operator=(const LinuxJoysticks&) = delete;

    // Opens what arrived since the last time and lets go of what is gone. How many there are.
    int scan();
    // All of them at once: whichever leans furthest counts.
    State read();

   private:
    struct Pad;
    QString m_folder;
    std::vector<std::unique_ptr<Pad>> m_pads;
};

}  // namespace Portal
