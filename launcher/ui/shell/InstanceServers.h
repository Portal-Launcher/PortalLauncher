// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <optional>

#include "tasks/ConcurrentTask.h"

namespace Portal {

class InstanceItem;

// One line of servers.dat and what the last ping said about it.
class ServerEntry : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString serverId READ serverId CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString address READ address NOTIFY changed)
    Q_PROPERTY(QUrl icon READ icon NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString motd READ motd NOTIFY changed)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(int players READ players NOTIFY changed)
    Q_PROPERTY(int maxPlayers READ maxPlayers NOTIFY changed)
    Q_PROPERTY(int ping READ ping NOTIFY changed)

   public:
    // What servers.dat holds, kept as it was so saving loses nothing.
    struct Stored {
        QString name;
        QString address;
        std::string icon;  // base64, as written by the game
        std::optional<int> acceptTextures;
        std::optional<int> hidden;
    };

    ServerEntry(const QString& id, QObject* parent) : QObject(parent), m_id(id) {}

    QString serverId() const { return m_id; }
    QString name() const { return m_stored.name; }
    QString address() const { return m_stored.address; }
    QUrl icon() const { return m_icon; }
    QString status() const { return m_status; }
    QString motd() const { return m_motd; }
    QString version() const { return m_version; }
    int players() const { return m_players; }
    int maxPlayers() const { return m_max; }
    int ping() const { return m_ping; }
    const Stored& stored() const { return m_stored; }

    void setStored(const Stored& stored);
    void setPinging();
    void setOnline(const QString& motd, const QString& version, int players, int maxPlayers, int ping);
    void setUnreachable();

   signals:
    void changed();

   private:
    QString m_id;
    Stored m_stored;
    QUrl m_icon;
    QString m_status = QStringLiteral("pinging");
    QString m_motd;
    QString m_version;
    int m_players = 0;
    int m_max = 0;
    int m_ping = 0;
};

// The instance's server list (servers.dat) and the pinger. The list is the
// game's own file; edits are written back at once.
class InstanceServers : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QVariantList all READ all NOTIFY allChanged)
    Q_PROPERTY(bool pinging READ pinging NOTIFY pingingChanged)
    // The list is read at once; the servers are only asked once the page shows them.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

   public:
    explicit InstanceServers(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QVariantList all() const { return m_all; }
    bool pinging() const { return m_pinging; }
    bool active() const { return m_active; }
    void setActive(bool on);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QObject* add(const QString& name, const QString& address);
    Q_INVOKABLE void edit(QObject* server, const QString& name, const QString& address);
    Q_INVOKABLE void remove(QObject* server);
    Q_INVOKABLE void move(QObject* server, int toIndex);
    Q_INVOKABLE void join(QObject* server);
    Q_INVOKABLE void joinAddress(const QString& address);

   signals:
    void instanceChanged();
    void allChanged();
    void pingingChanged();
    void activeChanged();

   private:
    QString path() const;
    void load();
    bool save();
    void ping(ServerEntry* server);
    void finishPinging();
    void stopPinging();
    void flushBatch();
    QList<ServerEntry*> entries() const;

    QPointer<InstanceItem> m_item;
    QVariantList m_all;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    bool m_pinging = false;
    bool m_active = false;
    bool m_asked = false;
    int m_outstanding = 0;
    // Pings answer only for the round they were asked in.
    int m_round = 0;
    int m_serial = 0;
    qint64 m_savedAt = 0;
    ConcurrentTask::Ptr m_query;
    QList<Task::Ptr> m_batch;
    QTimer m_flush;
};

}  // namespace Portal
