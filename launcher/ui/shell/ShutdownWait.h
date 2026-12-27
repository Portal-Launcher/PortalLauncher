// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <memory>

class QWindow;

namespace Portal {

// What an operating system lets a program say while the PC is being turned off. A test brings its own.
class ShutdownPort {
   public:
    virtual ~ShutdownPort() = default;
    // From now on there is something to wait for, and this is what. Said again when it changes.
    virtual void hold(const QString& why) = 0;
    virtual void letGo() = 0;
    // The PC is being turned off or logged off right now.
    virtual bool goingDown() const = 0;
    // It can wait for as long as Portal says. Otherwise it gives everybody the same few seconds, and asks nobody.
    virtual bool waits() const = 0;
    // The one of this system, nothing where there is none.
    static std::unique_ptr<ShutdownPort> make(QWindow* window);
};

// Lets the newest save of a shared world get to Google Drive before the PC turns off.
//
// Windows: it shows what Portal is still doing, and the player can always shut down anyway. After ten minutes Portal
// gives up by itself. Linux: the system waits a few seconds for whoever asked it to, and no longer. Whatever is cut off
// goes on the next time Portal is open.
class ShutdownWait : public QObject {
    Q_OBJECT

   public:
    explicit ShutdownWait(std::unique_ptr<ShutdownPort> port, QObject* parent = nullptr);
    ~ShutdownWait() override;

    // The worlds that are on their way right now, by name.
    void setUploading(const QStringList& worlds);
    // The PC wants to turn off. False: not yet.
    bool mayEnd();
    bool holding() const { return m_holding; }

    // For tests: how long at most, and how long nothing has to be on its way before it counts as done.
    void setTimes(int longest, int settle);

   signals:
    // It waited for this and is done, and the PC still wants to turn off: Portal is all that is in its way.
    void done();

   private:
    void letGo();
    void giveUp();

    std::unique_ptr<ShutdownPort> m_port;
    QTimer m_settle;
    QTimer m_longest;
    int m_count = 0;
    bool m_holding = false;
    // Said no to a PC that wants to turn off.
    bool m_refused = false;
    // It took too long. Until all of it is there nothing is held up again.
    bool m_gaveUp = false;
};

}  // namespace Portal
