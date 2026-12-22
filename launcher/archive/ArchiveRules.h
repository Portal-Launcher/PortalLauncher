// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

#include "Result.h"

// What an archive may do to the disk, decided from its list of contents before anything is written. No window, no disk
// and no libarchive in here; archive/Unpack is what reads and writes.
namespace ArchiveRules {

// Who made the archive. Whoever does not say is given the rules for a stranger's.
enum class Source {
    Stranger,   // packs, configs, worlds from others, anything downloaded
    OwnBackup,  // a world backup or an archived instance, written by Portal on this PC
    Java,       // a Java, checked against its published sum: these have links in them
    OwnUpdate,  // a release of Portal, checked the same way
};

enum class Kind { File, Folder, Link, HardLink, Other };

// An entry as the archive tells it.
struct Entry {
    QString name;
    Kind kind = Kind::File;
    QString target;    // where a link leads
    qint64 size = -1;  // -1: it does not say
};

struct Limits {
    bool links = false;
    qsizetype entries = 0;  // 0: as many as there are
    qint64 reserve = 0;     // what stays free on the disk
};
Limits limitsOf(Source source);

// Where an entry goes, within the folder that is unpacked into.
struct Place {
    QString name;  // as the archive has it
    QString path;  // empty: it is not unpacked
    Kind kind = Kind::File;
    // For a link where it leads, as written. For a hard link the path of the file it is another name of.
    QString target;
};

// Takes the entries one by one, in the archive's order, and refuses the archive as a whole when one of them breaks a rule.
class Listing {
   public:
    using Rename = std::function<QString(const QString& path)>;

    // With a subfolder only what lies in it is unpacked, without the subfolder itself. `rename` may give an entry
    // another path, or an empty one to leave it out.
    explicit Listing(Source source = Source::Stranger, const QString& subfolder = {}, Rename rename = {});

    Result<> add(const Entry& entry);
    // After the last entry: where links lead is only known once all of them are.
    Result<> finish();

    // One for every entry that was added.
    const QList<Place>& places() const { return m_places; }
    // What is not unpacked from an own backup, because it is no file or folder.
    const QStringList& leftOut() const { return m_leftOut; }
    qint64 statedSize() const { return m_size; }

   private:
    Result<> take(const QString& path, Kind kind);
    bool staysInside(const QString& path, const QString& target) const;

    Limits m_limits;
    bool m_ownBackup;
    QString m_subfolder;
    Rename m_rename;
    QList<Place> m_places;
    QStringList m_leftOut;
    QHash<QString, Kind> m_taken;
    QHash<QString, QString> m_links;
    QHash<QString, qsizetype> m_byName;  // for hard links, which name another entry
    QHash<qsizetype, QString> m_hardTargets;
    qint64 m_size = 0;
};

// The room on the disk while something is unpacked. The sizes in an archive are only what it claims, so what is really
// written is counted as well.
class Room {
   public:
    // An archive that stays under this size is not asked to leave the reserve: natives have to go in on a full disk too.
    static constexpr qint64 kSmall = 64 * 1024 * 1024;

    // `free` below zero: not known.
    Room(Source source, qint64 free);

    // Whether what the archive says it holds has room.
    Result<> fits(qint64 stated) const;
    Result<> take(qint64 bytes);
    // Others write to the disk as well, so it is measured again now and then.
    Result<> measured(qint64 freeNow) const;

    qint64 taken() const { return m_taken; }

   private:
    qint64 m_reserve;
    qint64 m_free;
    qint64 m_allowed;  // below zero: no limit of ours
    qint64 m_taken = 0;
};

// "This archive is damaged": it ends too early, or holds something else than it says.
QString damaged(const QString& name);

}  // namespace ArchiveRules
