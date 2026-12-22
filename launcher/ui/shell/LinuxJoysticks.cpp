// SPDX-License-Identifier: GPL-3.0-only
#include "LinuxJoysticks.h"

#include <QDir>
#include <QFile>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <utility>

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace Portal {

namespace {

constexpr quint32 kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kStart = 0x0010, kBack = 0x0020, kLs = 0x0040,
                  kRs = 0x0080, kLb = 0x0100, kRb = 0x0200, kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000;
constexpr size_t kAxes = 64;
constexpr size_t kButtons = 512;

qreal further(qreal a, qreal b)
{
    return std::abs(b) > std::abs(a) ? b : a;
}

}  // namespace

struct LinuxJoysticks::Pad {
    QString path;
    int file = -1;
    // What each axis and button is, as the kernel's input codes say it.
    std::array<quint8, ABS_CNT> axisCode{};
    std::array<quint16, KEY_MAX - BTN_MISC + 1> buttonCode{};
    std::array<qint16, kAxes> axis{};
    // A trigger counts only once it has been seen let go: before its first move the kernel says it is half way.
    std::array<bool, kAxes> rested{};
    std::array<bool, kButtons> button{};
    // The left button of the four: Xbox controllers call it north, PlayStation and Switch ones west, which it is.
    bool leftIsWest = false;
    // Xbox controllers over Bluetooth: the right stick is where others have the triggers.
    bool pedals = false;

    ~Pad()
    {
        if (file >= 0)
            ::close(file);
    }

    bool open(const QString& at)
    {
        path = at;
        file = ::open(QFile::encodeName(at).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (file < 0)
            return false;
        // An Xbox controller's, for one that does not say.
        constexpr std::array<quint8, 8> usualAxes = { ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_HAT0X, ABS_HAT0Y };
        constexpr std::array<quint16, 11> usualButtons = { BTN_A, BTN_B, BTN_X, BTN_Y, BTN_TL, BTN_TR,
                                                           BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR };
        axisCode.fill(ABS_MAX);
        std::copy(usualAxes.begin(), usualAxes.end(), axisCode.begin());
        std::copy(usualButtons.begin(), usualButtons.end(), buttonCode.begin());
        const bool known = ::ioctl(file, JSIOCGAXMAP, axisCode.data()) >= 0 && ::ioctl(file, JSIOCGBTNMAP, buttonCode.data()) >= 0;
        if (known) {
            quint8 buttons = 0;
            ::ioctl(file, JSIOCGBUTTONS, &buttons);
            // A steering wheel, a tablet, a mouse's motion sensor: nothing to steer Portal with.
            const auto end = buttonCode.begin() + std::min<size_t>(buttons, buttonCode.size());
            if (std::find(buttonCode.begin(), end, quint16(BTN_SOUTH)) == end)
                return false;
        }
        std::array<char, 128> name{};
        if (::ioctl(file, JSIOCGNAME(127), name.data()) >= 0) {
            const QString said = QString::fromUtf8(name.data());
            for (const char* const maker : { "Sony", "PLAYSTATION", "DualSense", "DualShock", "Wireless Controller", "Nintendo", "Pro Controller" })
                leftIsWest = leftIsWest || said.contains(QLatin1String(maker), Qt::CaseInsensitive);
            if (said.contains(QLatin1String("Xbox"), Qt::CaseInsensitive) || said.contains(QLatin1String("X-Box"), Qt::CaseInsensitive))
                leftIsWest = false;
        }
        quint8 axes = usualAxes.size();
        if (known)
            ::ioctl(file, JSIOCGAXES, &axes);
        const auto axesEnd = axisCode.begin() + std::min<size_t>(axes, axisCode.size());
        pedals = std::find(axisCode.begin(), axesEnd, quint8(ABS_GAS)) != axesEnd;
        return true;
    }

    // False once it is gone.
    bool take()
    {
        std::array<js_event, 64> events{};
        for (;;) {
            const auto got = ::read(file, events.data(), sizeof(js_event) * events.size());
            if (got < 0)
                return errno == EAGAIN || errno == EINTR;
            if (got == 0)
                return false;
            for (size_t i = 0; i < static_cast<size_t>(got) / sizeof(js_event); i++) {
                const js_event& event = events.at(i);
                const int type = event.type & ~JS_EVENT_INIT;
                if (type == JS_EVENT_AXIS && event.number < kAxes) {
                    axis.at(event.number) = event.value;
                    if (event.value < -16000)
                        rested.at(event.number) = true;
                } else if (type == JS_EVENT_BUTTON && event.number < kButtons) {
                    button.at(event.number) = event.value != 0;
                }
            }
        }
    }

    State state() const
    {
        State out;
        for (size_t i = 0; i < kAxes && i < axisCode.size(); i++) {
            const qreal lean = std::clamp(axis.at(i) / 32767.0, -1.0, 1.0);
            const qreal pressed = rested.at(i) ? (lean + 1.0) / 2.0 : 0.0;
            switch (axisCode.at(i)) {
                case ABS_X:
                    out.lx = lean;
                    break;
                case ABS_Y:
                    out.ly = -lean;
                    break;
                case ABS_RX:
                    out.rx = lean;
                    break;
                case ABS_RY:
                    out.ry = -lean;
                    break;
                case ABS_Z:
                    (pedals ? out.rx : out.lt) = pedals ? lean : pressed;
                    break;
                case ABS_RZ:
                    (pedals ? out.ry : out.rt) = pedals ? -lean : pressed;
                    break;
                case ABS_BRAKE:
                    out.lt = pressed;
                    break;
                case ABS_GAS:
                    out.rt = pressed;
                    break;
                case ABS_HAT0X:
                    out.buttons |= lean < -0.5 ? kLeft : lean > 0.5 ? kRight : 0;
                    break;
                case ABS_HAT0Y:
                    out.buttons |= lean < -0.5 ? kUp : lean > 0.5 ? kDown : 0;
                    break;
                default:
                    break;
            }
        }
        for (size_t i = 0; i < kButtons && i < buttonCode.size(); i++) {
            if (!button.at(i))
                continue;
            switch (buttonCode.at(i)) {
                case BTN_SOUTH:
                    out.buttons |= kA;
                    break;
                case BTN_EAST:
                    out.buttons |= kB;
                    break;
                case BTN_NORTH:
                    out.buttons |= leftIsWest ? kY : kX;
                    break;
                case BTN_WEST:
                    out.buttons |= leftIsWest ? kX : kY;
                    break;
                case BTN_TL:
                    out.buttons |= kLb;
                    break;
                case BTN_TR:
                    out.buttons |= kRb;
                    break;
                case BTN_TL2:
                    out.lt = std::max(out.lt, 1.0);
                    break;
                case BTN_TR2:
                    out.rt = std::max(out.rt, 1.0);
                    break;
                case BTN_SELECT:
                    out.buttons |= kBack;
                    break;
                case BTN_START:
                    out.buttons |= kStart;
                    break;
                case BTN_THUMBL:
                    out.buttons |= kLs;
                    break;
                case BTN_THUMBR:
                    out.buttons |= kRs;
                    break;
                case BTN_DPAD_UP:
                    out.buttons |= kUp;
                    break;
                case BTN_DPAD_DOWN:
                    out.buttons |= kDown;
                    break;
                case BTN_DPAD_LEFT:
                    out.buttons |= kLeft;
                    break;
                case BTN_DPAD_RIGHT:
                    out.buttons |= kRight;
                    break;
                default:
                    break;
            }
        }
        return out;
    }
};

LinuxJoysticks::LinuxJoysticks(QString folder) : m_folder(std::move(folder)) {}

LinuxJoysticks::~LinuxJoysticks() = default;

int LinuxJoysticks::scan()
{
    std::erase_if(m_pads, [](const std::unique_ptr<Pad>& pad) { return !pad->take(); });
    // System: the kernel's devices are neither files nor folders to QDir.
    for (const QString& name : QDir(m_folder).entryList({ QStringLiteral("js*") }, QDir::System | QDir::Files)) {
        const QString path = QDir(m_folder).filePath(name);
        if (std::any_of(m_pads.cbegin(), m_pads.cend(), [&path](const std::unique_ptr<Pad>& pad) { return pad->path == path; }))
            continue;
        auto pad = std::make_unique<Pad>();
        if (pad->open(path))
            m_pads.push_back(std::move(pad));
    }
    return static_cast<int>(m_pads.size());
}

LinuxJoysticks::State LinuxJoysticks::read()
{
    std::erase_if(m_pads, [](const std::unique_ptr<Pad>& pad) { return !pad->take(); });
    State all;
    for (const auto& pad : m_pads) {
        const State one = pad->state();
        all.buttons |= one.buttons;
        all.lx = further(all.lx, one.lx);
        all.ly = further(all.ly, one.ly);
        all.rx = further(all.rx, one.rx);
        all.ry = further(all.ry, one.ry);
        all.lt = std::max(all.lt, one.lt);
        all.rt = std::max(all.rt, one.rt);
    }
    return all;
}

}  // namespace Portal
