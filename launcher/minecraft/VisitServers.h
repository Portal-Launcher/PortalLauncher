// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QMutex>
#include <QString>

namespace PrivateServers {
class Store;
}

// The one entry Portal puts in an instance's server list while its game is on the way into a friend's world: "Anna's
// world", at the top of Multiplayer, so nobody has to paste an address. It leads to a port on this PC that is only there for
// the visit, so it goes with the visit, and at the latest before the instance starts again.
//
// The address is kept private (PrivateServers) for as long as the entry is there: it goes along with no shared pack, no
// export and no other instance. Where one was put is written down first, so that none is left behind by a launcher that did
// not get to take it out. Everything here can be called from any thread.
class VisitServers {
   public:
    VisitServers(const QString& file, PrivateServers::Store& hidden) : m_file(file), m_hidden(hidden) {}
    // The one of this launcher, in its data folder.
    static VisitServers& get();

    // Puts it at the top of that servers.dat. False when that could not be done, and then the list is as it was.
    bool put(const QString& serversDat, const QString& name, const QString& address);
    // Takes out what was put into that list. What cannot be written now is taken out the next time.
    void take(const QString& serversDat);
    // The same for every list, except one.
    void takeAll(const QString& except = {});
    // Whether this address is one of these, for the places that list a player's own servers.
    bool is(const QString& address) const;

   private:
    struct Place {
        QString list;
        QString address;
    };
    // With m_lock held.
    void read() const;
    bool write() const;
    bool takeOut(const Place& place) const;

    const QString m_file;
    PrivateServers::Store& m_hidden;
    mutable QMutex m_lock;
    mutable bool m_read = false;
    // A newer Portal wrote it: it is left alone, and nothing new is put anywhere.
    mutable bool m_newer = false;
    mutable QList<Place> m_places;
};
