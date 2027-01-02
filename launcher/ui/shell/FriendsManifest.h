// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>

#include "minecraft/ModSides.h"
#include "portalsocial/ManifestScan.h"
#include "portalsocial/SocialApi.h"

namespace Portal {

class InstanceItem;

// A short list of rows for a view, each a set of named values. `count` and `get` are there for
// pages that were written against a ListModel.
class ShareRows : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    ShareRows(const QStringList& roles, QObject* parent = nullptr);

    int count() const { return static_cast<int>(m_rows.size()); }
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE QVariant get(int row) const;

    void reset(const QList<QVariantMap>& rows);
    void set(int row, const QString& name, const QVariant& value);
    const QList<QVariantMap>& all() const { return m_rows; }

   signals:
    void countChanged();

   private:
    QStringList m_roles;
    QList<QVariantMap> m_rows;
};

// Finds out which of an instance's files Modrinth knows, and what it calls them. Asks three
// questions in turn, in pieces small enough for one request each; all of them only read.
void classifyScan(PortalSocial::SocialApi* api,
                  QObject* ctx,
                  const PortalSocial::ScanResult& scan,
                  std::function<void(bool ok, const PortalSocial::Classification&)> done);

// What Modrinth says a list of version ids are: the facts and the project titles. Ids it does not
// know are simply missing from the answer.
void resolveVersions(PortalSocial::SocialApi* api, QObject* ctx, const QStringList& versionIds, std::function<void(const PortalSocial::Classification&)> done);

// What sharing one instance would send, worked out before anything is uploaded: the counts for
// the summary, and every item as a row. Reads the instance's folders on a worker thread and asks
// Modrinth which files it knows; until both are back, `loading` is true and the counts are zero.
//
// row: { itemId, name, version, kind: "mod" | "resourcepack" | "files",
//        source: "modrinth" | "upload" | "disabled", size, optional, reason,
//        shared: false when the owner keeps it to themselves,
//        side: "client" | "server" | "", neededBy: how many mods here do not start without it }
class ShareManifest : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    // Set when Modrinth could not be asked; nothing can be shared until it can.
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int modCount READ modCount NOTIFY changed)
    Q_PROPERTY(int modrinthCount READ modrinthCount NOTIFY changed)
    Q_PROPERTY(int uploadCount READ uploadCount NOTIFY changed)
    Q_PROPERTY(int disabledCount READ disabledCount NOTIFY changed)
    Q_PROPERTY(int blockedCount READ blockedCount CONSTANT)
    Q_PROPERTY(int optionalCount READ optionalCount NOTIFY changed)
    // Mods that are on and stay with the owner; in none of the counts above.
    Q_PROPERTY(int leftOutCount READ leftOutCount NOTIFY changed)
    // Said when a mod friends get does not start without one they do not; empty when all is well.
    Q_PROPERTY(QString missing READ missing NOTIFY changed)
    Q_PROPERTY(int packCount READ packCount NOTIFY changed)
    Q_PROPERTY(double packBytes READ packBytes NOTIFY changed)
    // Whether the launcher has its pack shrinker next to it at all. How much it saves is only
    // known once a pack has been through it, so no number is offered for that.
    Q_PROPERTY(bool canShrink READ canShrink CONSTANT)
    Q_PROPERTY(bool shrinkPacks READ shrinkPacks WRITE setShrinkPacks NOTIFY changed)
    Q_PROPERTY(double uploadBytes READ uploadBytes NOTIFY changed)
    // Config files travel as one bundle, or not at all.
    Q_PROPERTY(int configCount READ configCount NOTIFY changed)
    Q_PROPERTY(bool includeConfigs READ includeConfigs WRITE setIncludeConfigs NOTIFY changed)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(QAbstractItemModel* rows READ rows CONSTANT)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY matchCountChanged)

   public:
    ShareManifest(PortalSocial::SocialApi* api, InstanceItem* instance, QObject* parent = nullptr);
    ~ShareManifest() override;

    QObject* instance() const;
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    int modCount() const { return m_modCount; }
    int modrinthCount() const { return m_modrinthCount; }
    int uploadCount() const { return m_uploadCount; }
    int disabledCount() const { return m_disabledCount; }
    int blockedCount() const { return 0; }
    int optionalCount() const { return m_optionalCount; }
    int leftOutCount() const { return m_leftOutCount; }
    QString missing() const { return m_missing; }
    int packCount() const { return m_packCount; }
    double packBytes() const { return m_packBytes; }
    bool canShrink() const;
    bool shrinkPacks() const;
    void setShrinkPacks(bool on);
    double uploadBytes() const { return m_uploadBytes; }
    int configCount() const { return m_scan.configFiles; }
    bool includeConfigs() const { return m_includeConfigs; }
    void setIncludeConfigs(bool on);
    QString filter() const { return m_filter; }
    void setFilter(const QString& filter);
    QString search() const { return m_search; }
    void setSearch(const QString& search);
    QAbstractItemModel* rows() { return m_rows; }
    int matchCount() const { return m_rows->count(); }

    Q_INVOKABLE void setOptional(const QString& itemId, bool value);
    Q_INVOKABLE void setShared(const QString& itemId, bool value);
    // The files an upload sends, in order. [{ name, size }]
    Q_INVOKABLE QVariantList uploads() const;
    // Reads the instance again; what was marked optional is kept.
    Q_INVOKABLE void reload();
    // The same, with the choices the shared pack has now in place of those made here.
    void startOver();

    // What a push needs from the review.
    PortalSocial::PushOptions pushOptions() const;
    const QList<PortalSocial::ManifestRow>& items() const { return m_items; }

   signals:
    void changed();
    void filterChanged();
    void searchChanged();
    void matchCountChanged();

   private:
    void recount();
    void rebuild();

    PortalSocial::SocialApi* m_api;
    QPointer<InstanceItem> m_instance;
    PortalSocial::ScanResult m_scan;
    QList<PortalSocial::ManifestRow> m_items;
    QStringList m_shown;
    ShareRows* m_rows;
    QString m_filter = QStringLiteral("mods");
    QString m_search;
    QString m_error;
    QHash<QString, ModSides::Tag> m_tags;
    // The pack's own choices. Those for mods that are off or gone for now are kept as they are.
    QStringList m_packProjects;
    QStringList m_packFiles;
    QStringList m_packLeftOut;
    bool m_fromPack = false;
    QString m_missing;
    std::shared_ptr<std::atomic_bool> m_abort;
    int m_generation = 0;
    bool m_loading = false;
    bool m_includeConfigs = false;
    int m_modCount = 0;
    int m_modrinthCount = 0;
    int m_uploadCount = 0;
    int m_disabledCount = 0;
    int m_optionalCount = 0;
    int m_leftOutCount = 0;
    int m_packCount = 0;
    double m_packBytes = 0;
    double m_uploadBytes = 0;
};

}  // namespace Portal
