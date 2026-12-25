// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include "KeptFile.h"

// The skins one account has worn, as far as this PC can tell. Minecraft only says
// what an account wears now, so the record is made here: each time Portal sees
// the account in a skin it is written down with when, and skins other launchers
// on this PC kept can be added by hand, without dates, saying where they came from.
//
// One folder per account: history.json and the pictures beside it. Nothing here
// talks to the network. The file is written whole or not at all, and one that
// cannot be read is set aside as .bad so a damaged file never loses the next one.
namespace Wardrobe {

struct HistorySource {
    // "portal": seen on the account by Portal. "kept": Portal's own skins folder.
    // "official": the official launcher's saved skins. "launcher": another launcher, named in detail.
    QString kind;
    QString detail;
    qint64 when = 0;  // when this source gave it; for "portal" the first sighting
};

struct HistoryEntry {
    QString key;          // digest of the pixels: the same picture is one entry whatever file it came in
    QString textureHash;  // the name textures.minecraft.net gave it, when Portal saw an address
    bool slim = false;
    bool legacy = false;  // a 64 by 32 picture from before 1.8
    QString capeId;       // the cape the account had on with it, last time it was seen
    QString name;         // what a launcher called it, if one did
    qint64 firstSeen = 0;  // 0: Portal hasn't seen it in use, so nothing about when is known
    qint64 lastOn = 0;     // when its latest spell began
    qint64 lastSeen = 0;
    int spells = 0;  // separate times Portal saw it put on
    QList<HistorySource> sources;

    bool dated() const { return lastSeen > 0; }
    bool hasSource(const QString& kind, const QString& detail = QString()) const;
};

class SkinHistory {
   public:
    static constexpr int FormatVersion = 1;
    static constexpr int MaxEntries = 2000;
    // A sighting of the same skin closer than this to the last one only moves lastSeen in memory;
    // nothing is worth writing to disk for every refresh.
    static constexpr qint64 QuietMs = 10 * 60 * 1000;

    // `folder` is this account's own folder.
    explicit SkinHistory(const QString& folder = QString());

    QString folder() const { return m_folder; }
    QString filePath() const;
    QString picturePath(const QString& key) const;

    // Reads the file. False when it was there and damaged; it is then set aside and the record starts empty.
    bool load();
    bool parse(const QByteArray& data);
    QByteArray serialize() const;
    // Writes everything that changed. The JSON goes through a save file, so it is the old file or the new one.
    bool save();
    // Before a caller writes serialize() itself: a file that could not be read at load() is read now. False: not yet.
    bool readyToSave();
    static bool writeWhole(const QString& path, const QByteArray& data);

    // Newest first: dated ones by when they were last seen, then the undated by when a source kept them.
    const QList<HistoryEntry>& entries() const { return m_entries; }
    const HistoryEntry* find(const QString& key) const;
    QString wearing() const { return m_wearing; }
    QString setAsidePath() const { return m_setAside; }
    bool isDirty() const { return m_dirty; }
    // For a caller that writes serialize() itself, off this thread.
    // From here on the file is there and ours, so it is not read again and put under what was changed since.
    void markSaved()
    {
        m_dirty = false;
        m_file.written();
    }
    void markDirty() { m_dirty = true; }

    // Portal saw the account wearing `png`. `how` says when: "account", "wardrobe" or "wore".
    // True when the record changed in a way worth showing.
    bool sawWorn(const QByteArray& png, const QString& textureUrl, bool slim, const QString& capeId, qint64 at, const QString& how);
    // A skin from this PC, with no date. Merges into the entry for the same picture.
    bool addFound(const QByteArray& png, bool slim, const QString& kind, const QString& detail, const QString& name, qint64 keptSince);

    // Takes entries out. What comes back can be put back with restore, pictures and all.
    struct Taken {
        HistoryEntry entry;
        QByteArray png;
        bool wearing = false;
    };
    QList<Taken> remove(const QStringList& keys);
    QList<Taken> clear();
    void restore(const QList<Taken>& taken);

   private:
    int indexOf(const QString& key) const;
    bool keepPicture(const QString& key, const QByteArray& png);
    void sort();
    void trim();

    QString m_folder;
    QList<HistoryEntry> m_entries;
    QString m_wearing;  // the key Portal last saw on the account
    QString m_setAside;
    KeptFile m_file;
    bool m_dirty = false;
};

// The part of a textures.minecraft.net address that names the picture. Empty for any other address.
QString textureHashOf(const QString& url);
// A folder name for an account: its profile id with only hex digits kept.
QString historyFolderName(const QString& profileId);

}  // namespace Wardrobe
