// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

// Changes many files of an instance as one: all of them, or none.
//
// New files are gathered in a folder of their own inside the game folder, where no game and no loader
// looks. Nothing the player has is touched until apply(), and that only renames, on the same drive, so it
// takes a moment however big the mods are. A file that cannot be moved (the game has it open) undoes the
// moves already made. A PC that goes off half way finds a note of what was planned, and recover() puts
// everything back the way it was.
class ContentSwap {
   public:
    explicit ContentSwap(const QString& gameRoot);

    // Where to write the new file for this place; its folder is made. Empty for a path that leaves the game
    // folder. The file has to be there when apply() is called.
    QString incoming(const QString& rel);
    // This file goes away.
    void remove(const QString& rel);
    // This file is switched off or on: it keeps its bytes and gets the other name.
    void rename(const QString& from, const QString& to);

    bool isEmpty() const { return m_in.isEmpty() && m_out.isEmpty() && m_renames.isEmpty(); }
    QStringList arriving() const { return m_in; }

    // All or nothing. On false nothing has changed, and `stuck` names the file that was in the way.
    bool apply(QString* stuck = nullptr);
    // Drops what was gathered. Also done by the next ContentSwap for the same folder.
    void discard();

    // Puts back what a swap that was cut off had moved, and clears its folder. True when there was one.
    // Safe to call at any time no swap is running for this folder.
    static bool recover(const QString& gameRoot);

    // A relative path with forward slashes that stays inside, or empty.
    static QString clean(const QString& rel);

    // For the test: after this many moves everything stops dead, as if the PC had gone off. -1 is never.
    static int s_cutAfter;

   private:
    QString m_root;
    QStringList m_in;
    QStringList m_out;
    QList<QPair<QString, QString>> m_renames;
};
