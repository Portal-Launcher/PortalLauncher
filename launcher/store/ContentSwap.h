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
//
// The note stands until keep(). What says which version this is lies beside the game folder and is written
// between the two, so a version and the files of it are never two different ones.
class ContentSwap {
   public:
    enum class Trouble {
        None,
        InUse,        // the named file is held by another program; everything is as it was
        Gone,         // the named new file is not there any more, most likely taken by a virus scanner
        CannotWrite,  // no room, or no permission; everything is as it was
        HalfWay,      // it stopped at the named file and could not be put back yet; recover() goes on
    };
    enum class Recovered { Nothing, Done, Stuck };

    explicit ContentSwap(const QString& gameRoot);

    // Where to write the new file for this place; its folder is made. Empty for a path that leaves the game
    // folder. The file has to be there when apply() is called.
    QString incoming(const QString& rel);
    // It is not wanted after all.
    void drop(const QString& rel);
    // This file goes away.
    void remove(const QString& rel);
    // This file is switched off or on: it keeps its bytes and gets the other name.
    void rename(const QString& from, const QString& to);

    // The new file for `rel` goes in under another name.
    bool landAs(const QString& rel, const QString& other);
    // A file beside the game folder that is about to be written anew. It is put back with the rest. Only the
    // names in kBeside, because the note could have come with somebody else's pack.
    void alongside(const QString& name);

    bool isEmpty() const { return m_in.isEmpty() && m_out.isEmpty() && m_renames.isEmpty(); }
    QStringList arriving() const { return m_in; }

    // An earlier change of this folder is neither in nor out, and nothing new may start before it is.
    bool blocked() const { return m_blocked; }

    // All or nothing. `file` names the one that was in the way.
    Trouble apply(QString* file = nullptr);
    // It stays. False when that could not be written down: then everything was put back.
    bool keep();
    // Drops what was gathered. Also done by the next ContentSwap for the same folder.
    void discard();

    // Puts back what a swap that was cut off had moved, and clears its folder. Stuck: a file is held, so what is
    // there is part one version and part the other, and must not be played. Safe to call at any time no swap is
    // running for this folder.
    static Recovered recover(const QString& gameRoot);

    // A relative path with forward slashes that stays inside, or empty.
    static QString clean(const QString& rel);

    // For the test: after this many moves everything stops dead, as if the PC had gone off. -1 is never.
    static int s_cutAfter;

   private:
    static const QStringList kBeside;

    QString m_root;
    bool m_blocked = false;
    QStringList m_in;
    QStringList m_out;
    QList<QPair<QString, QString>> m_renames;
    QStringList m_beside;
};
