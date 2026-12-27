// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// The projects a player starred, kept for the whole launcher in one small file
// beside the other portal-*.json files. Plain values and file handling only, so
// all of it can be tested without a window or the network.
namespace Favorites {

// One starred project. `id` is the Discover key of the listing that was starred
// and never changes; `twin` is the same project on the other site, kept only
// when sameProject() is sure of it.
struct Entry {
    QString id;
    QString twin;
    QString title;
    QString author;
    QString summary;
    QString type;
    QString slug;
    QString icon;      // the picture's address as Discover names it
    QString iconFile;  // a copy on disk, so the list shows with no network
    QStringList gameVersions;
    QStringList loaders;
    QStringList formerTitles;
    QStringList lists;
    bool land = false;  // a data pack that changes the land of the world it goes into
    qint64 added = 0;
    qint64 checked = 0;
    // When each site ("modrinth", "curseforge") stopped returning it.
    QHash<QString, qint64> gone;
    // Whatever a newer build wrote that this one does not know, written back as it was.
    QJsonObject extra;

    bool isGone() const;
    // The listing an install should use: the starred one, or its twin once the starred one is gone.
    QString liveKey() const;
    bool known() const { return !gameVersions.isEmpty() || type == QLatin1String("modpack"); }
    bool operator==(const Entry&) const = default;
};

struct List {
    QString id;
    QString name;
    qint64 created = 0;
    QJsonObject extra;
    bool operator==(const List&) const = default;
};

// How the last load went.
enum class Loaded {
    Nothing,     // no file yet
    Ok,
    Restored,    // the file was damaged and the copy before the last write was used
    Unreadable,  // the file was damaged and nothing older could be read
};

constexpr int kFormat = 1;

class Store {
   public:
    explicit Store(const QString& path = QString());

    QString path() const { return m_path; }
    Loaded load();
    Loaded loaded() const { return m_loaded; }
    // Where a damaged file was moved to, and when the copy that was used instead was written.
    QString setAside() const { return m_setAside; }
    qint64 restoredFrom() const { return m_restoredFrom; }
    // The format version the file on disk had (0 when there was none).
    int fileFormat() const { return m_fileFormat; }

    // False when the text is not a favorites file at all; then nothing is changed.
    bool parse(const QByteArray& data);
    QByteArray serialize() const;
    // Writes in one step that a cut-off cannot half do, keeping the file it replaces as `.previous`.
    static bool write(const QString& path, const QByteArray& data, QString* error = nullptr);

    const QList<Entry>& entries() const { return m_entries; }
    const QList<List>& lists() const { return m_lists; }
    int count() const { return static_cast<int>(m_entries.size()); }

    // By the starred id or by its twin.
    int indexOf(const QString& key) const;
    const Entry* find(const QString& key) const;
    Entry* findMutable(const QString& key);
    // Adds at the front (newest first) or, with `at`, back where it was.
    bool add(const Entry& entry, int at = 0);
    bool remove(const QString& key, Entry* removed = nullptr, int* at = nullptr);
    // Learns the other site's listing of a favorite; false when that listing is another favorite already.
    bool setTwin(const QString& key, const QString& twin);
    void setLoaded(Loaded state) { m_loaded = state; }
    void clear();

    const List* list(const QString& id) const;
    int listIndex(const QString& id) const;
    QString addList(const QString& name, qint64 now);
    bool renameList(const QString& id, const QString& name);
    // Returns the favorites it was taken from, so it can be put back.
    QStringList removeList(const QString& id, List* removed = nullptr, int* at = nullptr);
    void restoreList(const List& list, int at, const QStringList& members);
    bool setInList(const QString& key, const QString& listId, bool on);
    int countIn(const QString& listId) const;
    // A name not used by another list, "To try (2)" style.
    QString freeListName(const QString& wanted, const QString& except = QString()) const;
    const List* listNamed(const QString& name) const;

   private:
    void reindex();

    QString m_path;
    QList<Entry> m_entries;
    QList<List> m_lists;
    QHash<QString, int> m_byKey;
    QJsonObject m_extra;
    Loaded m_loaded = Loaded::Nothing;
    QString m_setAside;
    qint64 m_restoredFrom = 0;
    int m_fileFormat = 0;
};

// Whether two listings (Discover hits or what a favorite saved of one) are the
// same project on the two sites. Stricter than Discover's merge, which only has
// to be right about what a search shows: same type, same name, and the same
// slug or exactly the same author.
bool sameProject(const QVariantMap& a, const QVariantMap& b);
QVariantMap asHit(const Entry& entry);

// A new favorite from what Discover knows of a project.
Entry fromHit(const QVariantMap& hit, qint64 now);
// What the sites say now, laid over what was saved. True when anything shown changed.
bool absorb(Entry& entry, const QVariantMap& hit, qint64 now);

// Every word of the search somewhere in the name, a former name, the author or the summary.
bool matches(const Entry& entry, const QString& query);
// For the palette: how well the name answers (0 to 100), former names a little lower.
int nameScore(const Entry& entry, const QString& query);

// ---- a list as a file ----

struct Shared {
    QString title;
    QString author;
    QString type;
    QString summary;
    QString slug;
    QString modrinth;    // Modrinth id, or empty
    QString curseforge;  // CurseForge id (the number), or empty
};

struct Import {
    bool ok = false;
    QString error;
    QString name;
    QList<Shared> items;
    int skipped = 0;  // entries with no id at all
};

QByteArray exportFile(const QString& name, const QList<Entry>& entries, qint64 now);
Import readImport(const QByteArray& data);
// The favorite a shared item becomes: keyed on the Modrinth id when it has one.
Entry fromShared(const Shared& item, qint64 now);
// A safe file name for a list.
QString exportName(const QString& listName);

}  // namespace Favorites
