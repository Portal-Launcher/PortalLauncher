// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include "minecraft/ServersDat.h"
#include "ui/pages/instance/ServerPinger.h"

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
    // Some of the players on it, when the server says who.
    Q_PROPERTY(QStringList who READ who NOTIFY changed)
    // Being asked again, with the last answer still in sight.
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    // Kept out of everything that leaves this PC or this instance (see PrivateServers).
    Q_PROPERTY(bool keptPrivate READ keptPrivate NOTIFY changed)

   public:
    using Stored = ServersDat::Entry;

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
    QStringList who() const { return m_who; }
    bool asking() const { return m_asking; }
    bool keptPrivate() const;
    const Stored& stored() const { return m_stored; }

    void setStored(const Stored& stored);
    // `fresh`: nothing said so far counts any more, as when the address changed.
    void setPinging(bool fresh);
    void setOnline(const QString& motd, const QString& version, int players, int maxPlayers, int ping, const QStringList& who);
    void setUnreachable();
    // It has said something, or was found not to answer, since it is on this page.
    bool known() const { return m_status != QLatin1String("pinging"); }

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
    QStringList m_who;
    bool m_asking = false;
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
    // Why it is not known which servers are kept private, in words. Empty when all is well.
    Q_PROPERTY(QString privacyTrouble READ privacyTrouble NOTIFY privacyChanged)

   public:
    explicit InstanceServers(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    // The folder of the game whose list this is. setInstance does this; a test has no instance.
    // `instanceRoot` is the instance's own folder: once that is gone nothing is saved, or it would come back with only the list.
    void look(const QString& gameRoot, const QString& instanceRoot = {});
    QVariantList all() const { return m_all; }
    bool pinging() const { return m_pinger.busy(); }
    bool active() const { return m_active; }
    // What the player calls each server, by address. Without the ones that only have the name the game gives them all.
    QHash<QString, QString> names() const;
    void setActive(bool on);

    Q_INVOKABLE void refresh();
    // Null, and false, when the list could not be saved: then it is as it was, and the person has been told.
    Q_INVOKABLE QObject* add(const QString& name, const QString& address);
    Q_INVOKABLE bool edit(QObject* server, const QString& name, const QString& address);
    // Takes it off the list at once. The number is what putBack takes to bring it back to its place; 0 when nothing was removed.
    Q_INVOKABLE int remove(QObject* server);
    Q_INVOKABLE bool putBack(int token);
    // The order is the one of the game's own menu.
    Q_INVOKABLE void move(QObject* server, int toIndex);
    Q_INVOKABLE void copyAddress(QObject* server);
    Q_INVOKABLE void join(QObject* server);
    Q_INVOKABLE void joinAddress(const QString& address);

    QString privacyTrouble() const;
    // Keeps an address private, or no longer. False when that could not be written down; the person has been told.
    // When it is on, other instances are looked through for the same server: `copiesFound` names them, if any.
    Q_INVOKABLE bool keepPrivate(const QString& address, bool on);
    // Whether an address, as it is typed in the editor, is kept private already.
    Q_INVOKABLE bool isKeptPrivate(const QString& address) const;
    // Takes the address out of the lists of these instances, each with a copy first.
    Q_INVOKABLE void takeOutCopies(const QString& address, const QStringList& instanceIds);
    Q_INVOKABLE void checkPrivacy();

   signals:
    void instanceChanged();
    void allChanged();
    void pingingChanged();
    void activeChanged();
    void namesChanged();
    void privacyChanged();
    // instances: [{ id, name, running }]
    void copiesFound(const QString& address, const QVariantList& instances);

   private:
    QString path() const { return m_path; }
    // `again`: only when it says something else than last time.
    void load(bool again = false);
    void showFile();
    bool save();
    void ping(ServerEntry* server, bool fresh = false);
    void pingUnknown();
    ServerEntry* rowOf(const QString& id) const;
    QList<ServerEntry*> entries() const;

    QPointer<InstanceItem> m_item;
    QString m_path;
    QString m_root;
    QVariantList m_all;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    bool m_active = false;
    int m_serial = 0;
    ServersDat::File m_file;
    ServerPinger m_pinger;
    // Asks again now and then while the page shows the list.
    QTimer m_again;
    struct Removed {
        QString path;
        ServerEntry::Stored server;
        int at = 0;
    };
    // What the game keeps in the file and shows nowhere: the last address typed into Direct Connection.
    QList<ServerEntry::Stored> m_hidden;
    QHash<int, Removed> m_removed;
    int m_lastToken = 0;
};

}  // namespace Portal
