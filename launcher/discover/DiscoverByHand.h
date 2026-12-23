// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>

// Files a person downloads in the browser, because their author keeps them off launchers:
// which file in which folder is the one that is waited for.
namespace Discovery {

// A file that is waited for. The size is 0 and the hash empty where the site does not say.
struct HandFile {
    QString id;
    QString name;
    qint64 size = 0;
    QString hashType;
    QString hash;
};

// A folder it can turn up in, with what is in its folders when it is a deep one.
struct HandFolder {
    QString path;
    bool deep = false;
    // The shared mods folder: files there are kept for more than one instance.
    bool shared = false;
};

struct HandMatch {
    QString id;
    QString path;
    bool shared = false;
};

// What a file was when it was summed up, so one that is not the right one is read once and not at every look.
struct HandSum {
    qint64 size = 0;
    qint64 modified = 0;
    QString hash;
};

struct HandLook {
    QList<HandMatch> found;
    QHash<QString, HandSum> sums;
};

// Looks for the files. A browser gives a second copy another name ("mod (1).jar"), so a file of
// another name counts too when its hash is the one the site gave. Without a hash only the name
// itself does, with the size where that is known. `sums` is what the look before this one gave.
// Disk work, so keep it off the GUI thread.
HandLook findByHand(const QList<HandFile>& wanted, const QList<HandFolder>& folders, QHash<QString, HandSum> sums);

}  // namespace Discovery
