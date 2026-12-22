// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFuture>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include "KeptFile.h"

namespace Portal {

// What the new interface remembers about the library that the instance
// config has no place for: pins, covers, how each group looks, and a cache
// of per-instance facts that are slow to read (version, loader, mod count).
// One small JSON file in the data folder, written a moment after a change.
//
// A file that cannot be read is set aside as a .bad copy and the interface
// starts fresh; a save that fails is tried again. Both end up in `takeNotices`,
// once each, so the person finds out.
class Store : public QObject {
    Q_OBJECT

   public:
    // Bumped when the file's shape changes in a way an older launcher would misread.
    static constexpr int FormatVersion = 1;

    struct GroupStyle {
        QString icon;
        QString color;
    };

    struct Details {
        QString mcVersion;
        QString loader;
        QString loaderVersion;
        int modCount = 0;
        qint64 stamp = 0;  // mtime of the files this was read from
        QString screenshot;
        QString shotColor;  // average colour of `screenshot`, as #rrggbb
        // `screenshot` was picked with menus passed over. False for what an older launcher wrote down.
        bool shotJudged = false;
        // The version file was missing, cut off or had no game in it.
        bool unreadable = false;
    };

    // Everything remembered about one instance, so a removal that can be undone
    // can give it all back.
    struct Entry {
        bool pinned = false;
        QString cover;
        bool hasDetails = false;
        Details details;
    };

    explicit Store(const QString& path, QObject* parent = nullptr);
    ~Store() override;

    bool isPinned(const QString& id) const { return m_pinned.contains(id); }
    void setPinned(const QString& id, bool pinned);

    QString cover(const QString& id) const { return m_covers.value(id); }
    void setCover(const QString& id, const QString& pathOrKey);
    // Every chosen cover, whichever instance it is for.
    QList<QString> covers() const { return m_covers.values(); }

    GroupStyle groupStyle(const QString& group) const { return m_groups.value(group); }
    void setGroupStyle(const QString& group, const GroupStyle& style);
    void renameGroup(const QString& from, const QString& to);

    bool hasDetails(const QString& id) const { return m_details.contains(id); }
    Details details(const QString& id) const { return m_details.value(id); }
    void setDetails(const QString& id, const Details& details);

    QJsonValue value(const QString& key) const { return m_misc.value(key); }
    void setValue(const QString& key, const QJsonValue& value);

    // Only for an instance the person deleted. An instance that merely stopped
    // showing up (a drive that is not plugged in) keeps its pin and cover.
    void forget(const QString& id);
    Entry entry(const QString& id) const;
    void restore(const QString& id, const Entry& entry);

    // Writes now, on this thread, if there is anything to write: for the way out.
    // False when the write failed (it is tried again later).
    bool flush();

    QString path() const { return m_path; }
    bool isDirty() const { return m_dirty; }
    // False while the file is there but could not be read yet: an empty answer means nothing then.
    bool isRead() const { return m_file.state() != KeptFile::State::Unreadable; }
    // Where the unreadable file went, empty when nothing was set aside.
    QString setAsidePath() const { return m_setAside; }

    // Things the person should be told, collected here until the window is up
    // to show them. `kind` is "warning" or "error".
    struct Notice {
        QString kind;
        QString title;
        QString detail;
    };
    QList<Notice> takeNotices();

   signals:
    void noticesChanged();
    // The file could not be read at the start and now it was: everything may be another.
    void readAgain();

   private:
    void load();
    bool takeIn(const QByteArray& data);
    void damaged();
    bool caughtUp();
    void touch();
    void retryLater();
    QByteArray serialize() const;
    // Writes on a worker thread; what a change costs the window is the serializing only.
    void saveInBackground();
    void saved(const QString& why);

    QString m_path;
    KeptFile m_file;
    QSet<QString> m_pinned;
    QHash<QString, QString> m_covers;
    QHash<QString, GroupStyle> m_groups;
    QHash<QString, Details> m_details;
    QJsonObject m_misc;
    QTimer m_saveTimer;
    bool m_dirty = false;
    QString m_setAside;
    QList<Notice> m_notices;
    int m_failures = 0;
    QFuture<QString> m_writing;
    bool m_writeAgain = false;
};

}  // namespace Portal
