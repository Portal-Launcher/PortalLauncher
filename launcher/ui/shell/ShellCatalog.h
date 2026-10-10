// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <functional>

#include "meta/VersionList.h"
#include "tasks/Task.h"

namespace Portal {

class Library;

// What can be picked when making or dressing up an instance: game versions,
// the loaders that exist for each, and the built-in icons and covers. The
// version lists come from the metadata index and are fetched in the
// background, so everything here is empty until they arrive.
class Catalog : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY loadingChanged)
    Q_PROPERTY(QVariantList versions READ versions NOTIFY versionsChanged)
    Q_PROPERTY(QStringList loaders READ loaders CONSTANT)
    Q_PROPERTY(QVariantList icons READ icons CONSTANT)
    Q_PROPERTY(QVariantList covers READ covers CONSTANT)
    Q_PROPERTY(QStringList groupIcons READ groupIcons CONSTANT)
    Q_PROPERTY(QStringList groupColors READ groupColors CONSTANT)

   public:
    explicit Catalog(Library* library, QObject* parent = nullptr);

    bool loading() const { return m_pending > 0; }
    QString error() const { return m_error; }
    // Newest first: [{ id, kind: "release" | "snapshot" | "old", date }]
    QVariantList versions() const { return m_versions; }
    QStringList loaders() const;
    QVariantList icons() const;
    QVariantList covers() const;
    QStringList groupIcons() const;
    QStringList groupColors() const;

    // [{ loader, version, available, why }], Vanilla first. `version` is the
    // build that would be installed, `why` says what is missing when it is not available.
    Q_INVOKABLE QVariantList loadersFor(const QString& mcVersion) const;
    // Every build of `loader` that can go with `mcVersion`, the one that would be picked
    // first, then newest first: [{ version, recommended, date }]. Empty for Vanilla.
    Q_INVOKABLE QVariantList loaderBuilds(const QString& loader, const QString& mcVersion) const;
    // Fetches every list again, for the "try again" after a failure.
    Q_INVOKABLE void reload();
    Q_INVOKABLE QStringList loaderVersions(const QString& loader, const QString& mcVersion) const;

    // The metadata uid behind a loader name ("Fabric", "NeoForge", ...), empty for Vanilla.
    static QString loaderUid(const QString& loader);

   signals:
    void loadingChanged();
    void versionsChanged();

   private:
    void start(bool force);
    void track(const Task::Ptr& task, std::function<void()> then);
    void rebuildVersions();
    Meta::Version::Ptr newestFor(const Meta::VersionList::Ptr& list, const QString& mcVersion, bool perGameVersion) const;

    Library* m_library;
    QVariantList m_versions;
    QHash<QString, QString> m_kinds;  // game version -> kind
    QList<Task::Ptr> m_tasks;
    int m_pending = 0;
    QString m_error;
};

}  // namespace Portal
