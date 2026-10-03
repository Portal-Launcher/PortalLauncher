// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "ShellStore.h"

class BaseInstance;

namespace Portal {

class InstanceItem;

// The library as the interface sees it: every instance, the groups they are
// in, and the things you can do to them. Wraps InstanceList; owns nothing
// but the InstanceItem objects.
class Library : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    Q_PROPERTY(QVariantList pinned READ pinned NOTIFY changed)
    Q_PROPERTY(QVariantList running READ running NOTIFY runningChanged)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int totalPlaytime READ totalPlaytime NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool creating READ creating NOTIFY creatingChanged)

   public:
    explicit Library(Store* store, QObject* parent = nullptr);

    Store* store() const { return m_store; }

    QVariantList all() const;
    QVariantList groups() const;
    QVariantList pinned() const;
    QVariantList running() const;
    int count() const { return static_cast<int>(m_items.size()); }
    int totalPlaytime() const;
    int revision() const { return m_revision; }
    bool creating() const { return m_creating; }

    const QList<InstanceItem*>& items() const { return m_items; }
    InstanceItem* itemFor(const QString& id) const { return m_byId.value(id); }

    // Default cover art. `step` moves along the list from the instance's own pick,
    // which is how two neighbours are kept from showing the same picture.
    QStringList artNames() const { return m_artNames; }
    QUrl artUrl(const QString& name) const;
    QString defaultArtName(const QString& name, int step = 0) const;
    QUrl defaultArtFor(const QString& name, int step = 0) const;
    QColor artColor(const QString& art) const { return m_artColors.value(art); }
    bool screenshotCovers() const;

    // The flat colour behind a default cover that has not loaded yet; transparent for any other url.
    Q_INVOKABLE QColor coverColorFor(const QUrl& cover) const;
    Q_INVOKABLE QObject* byId(const QString& id) const;
    // target: optional { server, world, offline, accountId, offlineName }
    Q_INVOKABLE void launch(QObject* instance, const QVariantMap& target = QVariantMap());
    Q_INVOKABLE void stop(QObject* instance);
    Q_INVOKABLE void togglePinned(QObject* instance);
    Q_INVOKABLE void remove(QObject* instance);
    Q_INVOKABLE void undoRemove();
    Q_INVOKABLE void setGroup(QObject* instance, const QString& group);
    Q_INVOKABLE void rename(QObject* instance, const QString& name);
    Q_INVOKABLE void setIcon(QObject* instance, const QUrl& icon);
    Q_INVOKABLE void setCover(QObject* instance, const QUrl& cover);
    Q_INVOKABLE void setCollapsed(const QString& group, bool collapsed);
    Q_INVOKABLE void setGroupStyle(const QString& group, const QString& icon, const QString& color);
    Q_INVOKABLE void renameGroup(const QString& from, const QString& to);
    Q_INVOKABLE void deleteGroup(const QString& group);
    Q_INVOKABLE void openFolder(QObject* instance);
    // spec: { name, mcVersion, loader, loaderVersion, icon, group }. Runs in
    // the background; `creating` is true until it ends in `created` or `createFailed`.
    Q_INVOKABLE void create(const QVariantMap& spec);

    // InstanceItem tells us when it starts or stops being busy.
    void activityChangedFor(InstanceItem* item);

   signals:
    void changed();
    void runningChanged();
    void creatingChanged();
    void created(QObject* instance);
    void createFailed(const QString& reason);
    // `undoable` is true when the instance went to the recycle bin (undoRemove brings it back).
    void removed(const QString& name, bool undoable);

   private:
    void rebuild();
    void touch();
    void finishCreating();
    InstanceItem* cast(QObject* object) const;

    Store* m_store;
    QList<InstanceItem*> m_items;
    QHash<QString, InstanceItem*> m_byId;
    QStringList m_artNames;
    QHash<QString, QColor> m_artColors;
    QSet<QString> m_recycled;
    int m_revision = 0;
    bool m_creating = false;
    QString m_createdId;
};

}  // namespace Portal
