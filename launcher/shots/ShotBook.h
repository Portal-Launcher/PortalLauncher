// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

#include "KeptFile.h"
#include "ShotLog.h"

namespace Shots {

// What Portal keeps about the screenshots of one instance: which are favorites, and where each was taken. The game's
// logs are cleaned away with time; what they said about a picture is worth keeping as long as the picture. In the
// instance's own folder, so it moves with the instance. Pictures go by their path inside the screenshots folder, with
// forward slashes: two folders can hold the same file name.
class Book {
   public:
    static constexpr const char* kFile = "portal-shots.json";

    struct Kept {
        Place place;
        // The world's folder, when it is certain which one it was, and the world's seed: the game gives the folder of a
        // deleted world to the next one of that name.
        QString folder;
        QString seed;
        bool operator==(const Kept&) const = default;
    };
    // A log as it was when it was read: one that has not changed is not read again.
    struct Stamp {
        qint64 size = 0;
        qint64 modified = 0;
        bool operator==(const Stamp&) const = default;
    };
    struct World {
        QString folder;
        QString name;
        // When the folder was made, ms since epoch; 0 when the drive does not say.
        qint64 made = 0;
        // Empty when the world does not say.
        QString seed;
        // When the game last wrote in it, ms since epoch.
        qint64 lastPlayed = 0;
    };
    // A name a world had, and until when.
    struct Former {
        QString name;
        qint64 until = 0;
    };

    // Which servers' addresses are not to be written down.
    using Hidden = std::function<bool(const QString& address)>;
    // Those the player keeps private. The game may write another port than the one in the list, so the host alone counts.
    // None while nobody can say which they are: what is known would be lost for nothing.
    static bool keptPrivate(const QString& address);

    explicit Book(const QString& instanceRoot, Hidden hidden = keptPrivate);

    void load();
    bool starred(const QString& path) const { return m_starred.contains(path); }
    const QSet<QString>& starred() const { return m_starred; }
    void star(const QStringList& paths, bool on);
    bool later() const { return m_later; }
    Kept kept(const QString& path) const { return m_places.value(path); }
    const QHash<QString, Stamp>& logs() const { return m_logs; }

    // The worlds there are now. One that is deleted later is still remembered by its name. True when one was new.
    bool met(const QList<World>& worlds);
    // What newly read logs said. `pictures` is every picture there is (path to when it was taken), `worlds` every world.
    void learn(const QHash<QString, Place>& said, const QHash<QString, Stamp>& logs, const QHash<QString, qint64>& pictures, const QList<World>& worlds);
    // A world gets another name; logs that are read later still call it by this one.
    void renamed(const QString& folder, const QString& formerName, qint64 when);
    // Which picture the player chose for a world: what the world itself keeps of it is only 64 dots wide. An empty path
    // takes the choice back.
    void pictured(const QString& folder, const QString& seed, const QString& path);
    QString pictureOf(const QString& folder, const QString& seed) const;
    // Forgets the address of every hidden server. Its pictures are still from a server, only not from which. True when
    // there was one. Every save does it too, for what was read or learnt since.
    bool hideServers();
    // A server is not kept private any more: what was hidden is in the logs that are still there, so all are read again.
    void readAgain();
    // A picture that is gone for good, and one that has moved.
    void forget(const QStringList& paths);

    // Empty when it worked, else why not. The change is kept in memory either way and goes out with the next save. A file
    // from a later Portal is left as it is, also with a hidden server in it: only that Portal knows what else it says.
    QString save();

    // Which world a name in the log means, or nothing when that is not certain: two worlds of that name, or one that was
    // made after the picture or not played since. "New World" comes back with every new world somebody makes and deletes,
    // and so may any name in `gone` (names of worlds that are not there any more). There the world also has to have been
    // saved for the last time when the player left the one in the picture, at `left`; 0 when the log does not say.
    static std::optional<World> worldOf(const QString& name, qint64 taken, const QList<World>& worlds, const QHash<QString, QList<Former>>& formerNames, qint64 left = 0,
                                        const QSet<QString>& gone = {});

   private:
    bool take(const QByteArray& data);

    QString m_root;
    KeptFile m_file;
    Hidden m_hidden;
    // Written by a later Portal, with things in it this one does not know: read, never written.
    bool m_later = false;
    QSet<QString> m_starred;
    // Stars taken away before the file could be read: they are not to come back with it.
    QSet<QString> m_unstarred;
    QHash<QString, Kept> m_places;
    QHash<QString, Stamp> m_logs;
    // Which logs the file knows does not count: see readAgain().
    bool m_again = false;
    QHash<QString, QList<Former>> m_former;
    struct Chosen {
        QString seed;
        QString path;
    };
    QHash<QString, Chosen> m_chosen;
    // The seeds of every world Portal has seen by a name, for the names people think of themselves.
    QHash<QString, QSet<QString>> m_met;
};

}  // namespace Shots
