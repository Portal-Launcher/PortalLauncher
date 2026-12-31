// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <expected>
#include <optional>

#include "HostPlayer.h"
#include "WorldSave.h"

namespace WorldKeep {

// One shared world on this PC: its saves, the folder that is played in, and a note about where things are.
//
// The played folder is among Minecraft's worlds only while this PC has the world out. Moving it there and back is one
// rename, the note is written before each step, and every step can be done again, so whatever the power does there is
// one answer to where the world is.
//
// It asks nobody whether it is this PC's turn; that is the Keeper's part. The note is in Portal's own data, never in the
// instance: a copied instance is not the shared world. For a worker thread, one at a time for each world.
class KeptWorld {
   public:
    // The world is out to this PC, see the service's record.
    struct Taken {
        int turn = 0;
        QByteArray random;  // of this taking alone
        QByteArray from;    // the mark of the save it began with
        int number = 0;     // and its number
        // Begun by its owner while the service could not be asked.
        bool alone = false;
        bool operator==(const Taken& other) const = default;
    };

    enum class Where {
        Home,      // beside its saves, or not made yet: nobody can open it
        WithGame,  // among Minecraft's worlds
        Unclear,   // the note can't be read, or it isn't where the note says
    };

    // `note` is a file in Portal's data, `home` a folder of this world alone in the instance, `worlds` where Minecraft
    // looks for its worlds.
    KeptWorld(QString note, QString home, QString worlds);

    // False when there is a note and it can't be read; nothing may be done then but asking again later.
    bool readable() const { return m_readable; }
    const std::optional<Taken>& taken() const { return m_taken; }
    Where where() const;
    // The folder the game plays in, when it is with the game.
    QString playing() const { return m_folder.isEmpty() ? QString() : m_worlds + QLatin1Char('/') + m_folder; }
    QString worlds() const { return m_worlds; }
    // Every name its folder had among Minecraft's worlds, for as long as it is kept: backups from before lie under them.
    const QStringList& folders() const { return m_folders; }
    QString saves() const { return m_home + QStringLiteral("/saves"); }
    QString incoming() const { return m_home + QStringLiteral("/incoming"); }
    QList<Kept> all(QList<int>* closed = nullptr) const { return savesIn(saves(), closed); }
    std::optional<Kept> save(const QByteArray& mark) const;
    // Something lies among the saves, and not one of them can be read. That is no reason to remove it.
    bool unread() const;
    // Made during this taking and not in the line yet, the last one last.
    const QList<QByteArray>& waiting() const { return m_waiting; }

    // How putting the played folder beside its saves went.
    struct PutAway {
        QString problem;  // empty when it worked; else the note is as it was, and it is asked again
        // It was opened again meanwhile. What is played now is a new evening that begins with this save, and the service
        // doesn't know of it yet: a taking that is `alone`.
        bool playedOn = false;
    };

    // The first save of a world of the player's own. It stays where it is and theirs until begin() is through.
    std::expected<Made, QString> first(const QString& world, SaveList about, const Watch& watch = {});
    // What the folder the first save was made from is by now. Another world can have its name.
    enum class Source {
        There,
        Begun,    // begin() was through with it, or had it moved already
        Gone,     // no folder of that name
        Other,    // there is one, and it is not that world
        Unclear,  // that can't be told right now
    };
    Source source(const QString& folder) const;
    // The service has it: from now on the world lives beside its saves. `world` is the folder it was made from, which goes
    // there as it is.
    PutAway begin(const QString& world, const QByteArray& mark);
    // It isn't shared after all, and what is here of it may go. When the folder isn't that world any more, the copy is
    // all there is of it: then it becomes a world of the player's own first, and `kept` is set.
    struct CalledOff {
        QString problem;  // empty when it worked; else it is asked again
        bool kept = false;
    };
    CalledOff callOff(const QString& folder, const QString& name, const Watch& watch = {});

    // The world is out to this PC. Brings the played folder to that save, makes `uuid` its host and gives it to the game.
    // Can be asked again after it was interrupted.
    struct Opened {
        QString problem;  // empty when it is ready
        HostTrouble host = HostTrouble::None;
        bool ok() const { return problem.isEmpty() && host == HostTrouble::None; }
    };
    Opened open(const Taken& taken, const QString& uuid, const QString& name, const Watch& watch = {});
    // Never opened, or it could not be, or the player deleted its folder: the taking is over and there is nothing of it to
    // keep. False when there is.
    bool forgetTaking();
    // Whether the game never wrote into it since it was given to it.
    bool untouched() const;
    // Its folder is nowhere any more: deleted in Minecraft's own list, or moved by hand.
    bool lost() const;
    // Then it goes home as it came, and the taking is over with nothing of it to keep.
    QString putBack();
    // The owner goes back to an earlier state. It becomes the next save, so nothing leaves the line; the world is out to
    // this PC for that, and the service has to have the save like any other.
    std::expected<Made, QString> goBack(const Taken& taken, const Kept& to, SaveList about, const Watch& watch = {});
    // The taking that began without the service is known there now.
    bool nowTaken(int turn, const QByteArray& random);

    // The game has closed the world. Keeps this evening beside the others; the world stays with the game until the service
    // has it.
    std::expected<Made, QString> close(SaveList about, bool thorough, const Watch& watch = {});
    // The service has it in the line and the world is free: it goes home.
    PutAway accepted(const QByteArray& mark);
    // The player goes back to before this evening. It stays as a world of their own with this name, and the world goes home.
    struct GivenUp {
        QString problem;          // empty when it worked; else nothing changed, and it is asked again
        bool own = false;         // the evening is a world of the player's own now
        bool unreadable = false;  // there was one, and nothing of it can be read any more
    };
    GivenUp giveUp(const QString& name);

    // Makes a world of the player's own from a save. It is somebody's evening that is not in the line, or the last copy
    // when the sharing ends. Says the folder it is in. `asked` goes into the note that lies in it.
    std::expected<QString, QString> asOwnWorld(const Kept& save, const QString& name, const Watch& watch = {}, const QString& asked = {});

    // Removes what is not needed any more. Only a save the service says is in the line goes, when a later one of the line
    // is complete here; three always stay. What is not in the line is named and stays.
    struct Tidied {
        int removed = 0;
        QList<Kept> strangers;
    };
    Tidied tidy(const QSet<QByteArray>& line);

    // A stranger, once it is a world of its own.
    bool drop(const Kept& save);

   private:
    bool write();
    void read();
    void called(const QString& folder);
    QString home(const QString& folder) const;
    QString freeName(const QString& wanted) const;
    QString letOut(const QString& folder, const QString& name);

    QString m_note;
    QString m_home;
    QString m_worlds;
    bool m_readable = true;
    std::optional<Taken> m_taken;
    // Its folder among Minecraft's worlds, from before it is moved there until after it is moved back.
    QString m_folder;
    QStringList m_folders;
    // The save the folder at home is, when nothing has been in it since.
    QByteArray m_same;
    // What the folder was like when it was given to the game.
    QByteArray m_given;
    QList<QByteArray> m_waiting;
    // Same evening, but an older state of it: the later one holds what is in them.
    QList<QByteArray> m_past;
};

}  // namespace WorldKeep
