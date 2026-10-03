// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

namespace Portal {

// What the new interface remembers about the library that the instance
// config has no place for: pins, covers, how each group looks, and a cache
// of per-instance facts that are slow to read (version, loader, mod count).
// One small JSON file in the data folder, written a moment after a change.
class Store : public QObject {
    Q_OBJECT

   public:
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
    };

    explicit Store(const QString& path, QObject* parent = nullptr);
    ~Store() override;

    bool isPinned(const QString& id) const { return m_pinned.contains(id); }
    void setPinned(const QString& id, bool pinned);

    QString cover(const QString& id) const { return m_covers.value(id); }
    void setCover(const QString& id, const QString& pathOrKey);

    GroupStyle groupStyle(const QString& group) const { return m_groups.value(group); }
    void setGroupStyle(const QString& group, const GroupStyle& style);
    void renameGroup(const QString& from, const QString& to);

    bool hasDetails(const QString& id) const { return m_details.contains(id); }
    Details details(const QString& id) const { return m_details.value(id); }
    void setDetails(const QString& id, const Details& details);

    QJsonValue value(const QString& key) const { return m_misc.value(key); }
    void setValue(const QString& key, const QJsonValue& value);

    void forget(const QString& id);
    void flush();

   private:
    void load();
    void touch();

    QString m_path;
    QSet<QString> m_pinned;
    QHash<QString, QString> m_covers;
    QHash<QString, GroupStyle> m_groups;
    QHash<QString, Details> m_details;
    QJsonObject m_misc;
    QTimer m_saveTimer;
    bool m_dirty = false;
};

}  // namespace Portal
