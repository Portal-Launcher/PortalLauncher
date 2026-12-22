// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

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
        // The world's folder, when it is certain which one it was. The name can change and be there twice; this cannot.
        QString folder;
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
    };

    explicit Book(const QString& instanceRoot);

    void load();
    bool starred(const QString& path) const { return m_starred.contains(path); }
    const QSet<QString>& starred() const { return m_starred; }
    void star(const QStringList& paths, bool on);
    Kept kept(const QString& path) const { return m_places.value(path); }
    const QHash<QString, Stamp>& logs() const { return m_logs; }

    // What newly read logs said. `pictures` is every picture there is (path to when it was taken), `worlds` every world.
    void learn(const QHash<QString, Place>& said, const QHash<QString, Stamp>& logs, const QHash<QString, qint64>& pictures, const QList<World>& worlds);
    // A world gets another name; logs that are read later still call it by this one.
    void renamed(const QString& folder, const QString& formerName);
    // A picture that is gone for good, and one that has moved.
    void forget(const QStringList& paths);

    // Empty when it worked, else why not. The change is kept in memory either way and goes out with the next save.
    QString save();

    // Which world a name in the log means, or nothing when that is not certain: two worlds called "New World", or a
    // world made after the picture was taken.
    static QString folderOf(const QString& name, qint64 taken, const QList<World>& worlds, const QHash<QString, QStringList>& formerNames);

   private:
    bool take(const QByteArray& data);

    KeptFile m_file;
    QSet<QString> m_starred;
    // Stars taken away before the file could be read: they are not to come back with it.
    QSet<QString> m_unstarred;
    QHash<QString, Kept> m_places;
    QHash<QString, Stamp> m_logs;
    QHash<QString, QStringList> m_former;
};

}  // namespace Shots
