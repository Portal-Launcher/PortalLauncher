// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace ModrinthShared {

// What a member is asked before a pack's new version goes in: everything about it that nobody has checked, and
// everything of the player's own that makes room for it. It is asked once all of it has been fetched, so the yes is
// for exactly these files. Play, joining and the update window ask with the same words.
struct PackQuestion {
    Q_DECLARE_TR_FUNCTIONS(ModrinthShared::PackQuestion)
   public:
    struct Row {
        QString name;
        QString what;
    };

    QStringList files;    // the owner uploaded these; Modrinth cannot vouch for them
    int settings = 0;     // settings files of the owner's that go in
    int ownSettings = 0;  // of those, the ones the player had changed
    QStringList own;      // files of the player's the owner's take the place of; they are kept in the backups
    QStringList doubles;  // mods of the player's that are switched off because the pack has them too
    QStringList changes;  // everything the update does, for whoever wants to read it

    bool nothing() const { return files.isEmpty() && settings == 0 && own.isEmpty() && doubles.isEmpty(); }
    QString title() const;
    QString detail() const;
    QString yes() const;
    // What has a name of its own.
    QList<Row> rows() const;
    // The same for a window that shows plain lines.
    QStringList lines() const;
};

using PackAsker = std::function<void(const PackQuestion& question, std::function<void(bool)> answer)>;

}  // namespace ModrinthShared
