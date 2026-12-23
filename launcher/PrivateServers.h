// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include "minecraft/ServersDat.h"

// The servers a person keeps to themselves. An address in here stays out of the list shared between instances, out of
// statistics, exports, shared packs and logs that are copied or uploaded.
//
// Kept in a small file of its own beside the launcher's settings, so it goes along with none of them. Everything here
// can be called from any thread: exports, settings sync and the statistics ask from workers.
namespace PrivateServers {

// An address in the one form two of them are compared in: lower case, no trailing dot, the usual port left out.
// Empty when it is no address.
QString key(const QString& address);
// The same without any port.
QString host(const QString& address);

class Store : public QObject {
    Q_OBJECT
   public:
    // `file` is read the first time something is asked.
    explicit Store(const QString& file, QObject* parent = nullptr);
    // The one of this launcher, in its data folder (which is the current folder of the process).
    static Store& get();

    // Whether the person asked for this address to be kept private: what the switch shows.
    bool contains(const QString& address) const;
    QStringList addresses() const;
    QStringList hosts() const;

    // Whether an address has to stay on this PC. Also true for every address while the file cannot be read: nobody
    // can say then which are private.
    bool hides(const QString& address) const;
    // For what knows a server by its name alone, such as the game's log: any private address of that host.
    bool hidesHost(const QString& address) const;
    // The same for the file the statistics agent keeps about a server, by the ID in its name.
    bool hidesStatistics(const QString& id) const;
    // When an address was made private, in ms since 1970; 0 when it is not or that is not known.
    qint64 since(const QString& address) const;
    // Whether anything is hidden at all.
    bool isEmpty() const;

    // False when the file could not be read or written; then nothing has changed. `error` says why.
    bool set(const QString& address, bool on, QString* error = nullptr);
    // Where a server is still to be taken out of the list of an instance, once its game is closed. Written down, because
    // Portal can be closed before the game is. One that is not kept private any more leaves it as well.
    struct Waiting {
        QString instance;
        QString address;
        bool operator==(const Waiting& other) const = default;
    };
    QList<Waiting> waiting() const;
    bool setWaiting(const QList<Waiting>& waiting);
    // Why the kept addresses are not known, in words for the person. Empty when all is well.
    QString trouble() const;

   signals:
    void changed();

   private:
    // With m_lock held.
    void read() const;
    bool write(const QSet<QString>& keys, const QHash<QString, qint64>& since, const QList<Waiting>& waiting, QString* error);

    const QString m_file;
    mutable QMutex m_lock;
    mutable bool m_read = false;
    mutable bool m_damaged = false;
    mutable QSet<QString> m_keys;
    mutable QHash<QString, qint64> m_since;
    mutable QList<Waiting> m_waiting;
    mutable QString m_trouble;
};

// Short forms that ask the launcher's own store.
bool contains(const QString& address);
QStringList hosts();
// The list without the servers kept private, in the same order.
QList<ServersDat::Entry> without(const QList<ServersDat::Entry>& servers);
QList<ServersDat::Entry> without(const QList<ServersDat::Entry>& servers, const Store& store);

// Another word for every other set of private servers, and empty when there is none. For what remembers that something
// was sent, so that it notices when it has to go out again without one of them.
QString mark();
QString mark(const Store& store);

// A name that others get to see, such as what an instance is called, without the address of a private server in it. May
// be empty then: the caller says something else in its place.
QString nameWithout(const QString& name);
QString nameWithout(const QString& name, const Store& store);

// What becomes of one file of an instance when it is exported, so that no private server goes along: the lists of
// servers are written anew without them, the last address typed is taken out of options.txt, and what is kept for one
// server alone (its statistics, a map mod's folder with its name) stays here.
enum class Travel { AsItIs, Instead, LeftOut };
// `path` is relative, with forward slashes; `file` is where it is; `instead` is filled for Travel::Instead.
Travel travel(const QString& path, const QString& file, QByteArray* instead);
Travel travel(const QString& path, const QString& file, QByteArray* instead, const Store& store);

// Takes one server out of a servers.dat and keeps the file as it was in `backupFolder` first. How many entries went,
// or -1 when nothing was changed because something could not be read or written (`error` says what).
int takeOut(const QString& serversDat, const QString& address, const QString& backupFolder, QString* error = nullptr);

}  // namespace PrivateServers
