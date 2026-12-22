// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "ManifestScan.h"
#include "PackState.h"
#include "minecraft/ServersDat.h"

namespace PrivateServers {
class Store;
}

namespace PortalSocial {

// A config file that a push left here, and why, in words: "What looks like a password on line 12".
struct HeldFile {
    QString path;
    QString why;
};

// What the launcher writes down about a pack it shares, because the service does not keep it:
// when the invite link was made and with which limits, when the last push went out, and what
// the pack held then. Kept as portal-share.json next to the instance's shared-instance.json.
struct ShareNotes {
    QString link;
    // ms since epoch; 0 when the link was made somewhere that did not write it down.
    double linkMadeAt = 0;
    int linkDays = 0;
    int linkMaxUses = 0;
    double lastPushAt = 0;
    // From when on what friends get lists no server that was private by then; 0 when that was not written down.
    double serversAt = 0;
    // The servers friends got with that, and whether they were written down.
    QList<ServersDat::Entry> servers;
    bool serversKnown = false;
    // What the last push left here because it looks like a password or a key, and what the owner said may go all the same.
    QList<HeldFile> held;
    QStringList letGo;
    // The version the snapshot belongs to; a snapshot of another version says nothing.
    int snapshotVersion = -1;
    // The file is there and could not be read. These are then only what was learned since, and are not saved over it.
    bool unread = false;
    QList<SnapshotFile> snapshot;

    // ms since epoch when the link stops working, 0 when that is not known.
    double linkExpires() const { return linkMadeAt > 0 && linkDays > 0 ? linkMadeAt + linkDays * 86400000.0 : 0; }

    // Writes down what friends were sent at `at`.
    void sentServers(const QList<ServersDat::Entry>& sent, double at);
    // The first server that friends still have and that is private by now, by its name, else its address; empty when
    // there is none. `now` stands in for notes from before the servers were written down.
    QString privateSince(const QList<ServersDat::Entry>& now, const PrivateServers::Store& kept) const;

    static QString filePath(const QString& instanceRoot);
    static ShareNotes load(const QString& instanceRoot);
    bool save(const QString& instanceRoot) const;
    static void remove(const QString& instanceRoot);

    QByteArray toJson() const;
    static ShareNotes fromJson(const QByteArray& json);
};

// The files of a pack as a push would send them, in the shape a snapshot keeps: what is switched
// off is not part of a pack.
QList<SnapshotFile> snapshotOf(const QList<ManifestRow>& rows);

}  // namespace PortalSocial
