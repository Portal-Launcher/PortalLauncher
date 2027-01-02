// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

#include "BoxWay.h"
#include "GameBox.h"

class MinecraftInstance;

namespace Sandbox {

// A game in its sandbox, from the start to the end of it: its box, the way to it, and what it asks for. What a mod says is
// only ever believed about itself.
class BoxSession : public QObject {
    Q_OBJECT
   public:
    // Something the game was kept from.
    struct Denied {
        QString path;
        Place place = Place::Elsewhere;
        // File names of the mods that wanted it, empty when it cannot be told.
        QStringList mods;
        // The folder the player could give it, empty when there is none.
        QString folder;
    };
    struct Said {
        QList<Denied> places;
        // Programs mods tried to start, and ports of this PC.
        QStringList programs;
        QStringList programMods;
        QList<quint16> ports;

        bool empty() const { return places.isEmpty() && programs.isEmpty() && ports.isEmpty(); }
    };

    // Null when this instance does not play in one.
    static std::shared_ptr<BoxSession> start(MinecraftInstance* instance);
    explicit BoxSession(MinecraftInstance* instance);
    ~BoxSession() override;

    const Outcome& opened() const { return m_opened; }
    // The agent is not there, so the game cannot be in the sandbox.
    void noAgent() { m_opened = { .trouble = Trouble::Agent }; }
    GameBox& box() { return m_box; }
    BoxWay* way() { return &m_way; }
    Ticket ticket() const;
    QString agentOptions() const;
    // Java's own, before the instance's.
    QStringList arguments() const;
    // The same jars, from the instance's own copies where it has them.
    QStringList classPath(QStringList jars) const;
    QStringList secrets() const;

    void running(qint64 pid)
    {
        m_pid = pid;
        m_way.setPid(pid);
    }
    // Asks the game what its threads do. False when it cannot be asked.
    bool askThreads(QObject* context, std::function<void(const QStringList&)> done);

    const Said& said() const { return m_said; }
    static BoxSession* of(const QString& instanceId);

   signals:
    // The game wants a link or a folder opened, and the player is not looking at it.
    void wantsOpened(const QString& what, const QString& mod);

   private:
    bool ownLibraries() const;
    void heard(const QStringList& words);
    void wasDenied(const QString& path, const QString& mod);
    void open(const QString& what, const QString& mod);

    QPointer<MinecraftInstance> m_instance;
    QString m_id;
    GameBox m_box;
    BoxWay m_way;
    Outcome m_opened;
    bool m_helpers = false;
    Places m_places;
    Said m_said;
    qint64 m_pid = 0;
    qint64 m_lastOpened = 0;
    std::function<void(const QStringList&)> m_threads;
    QPointer<QObject> m_threadsFor;
};

// Whether the game may have this opened at all: a web page, or a folder that is its own. Returns what to open.
QUrl openable(const QString& what, const Places& places, const QStringList& allowed);

}  // namespace Sandbox
