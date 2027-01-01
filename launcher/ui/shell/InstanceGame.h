// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "tasks/Task.h"

class PackProfile;

namespace Portal {

class InstanceItem;

// Changing what an instance runs: its Minecraft version and its mod loader.
// The version lists are the ones the create dialog uses (Catalog); this adds
// the builds of one loader and the change itself, which goes through the
// instance's own component list the way the classic version page does.
class InstanceGame : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    // True from the moment a change is asked for until its files are known to be there, or not.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

   public:
    struct Component {
        QString uid;
        QString version;
        bool operator==(const Component&) const = default;
    };
    // What has to happen to the component list: uids that go, then versions that are set.
    struct Plan {
        QStringList remove;
        QList<Component> set;
        bool nothing() const { return remove.isEmpty() && set.isEmpty(); }
    };

    explicit InstanceGame(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    bool busy() const { return m_busy; }

    // The builds of a loader that run on a game version, newest first: [{ version, recommended }].
    // Empty for Vanilla and while the lists are still loading.
    Q_INVOKABLE QVariantList loaderBuilds(const QString& loader, const QString& mcVersion) const;
    // Puts the instance on this game version and loader ("Vanilla" takes the loader out). Ends in `finished`.
    Q_INVOKABLE void change(const QString& mcVersion, const QString& loader, const QString& loaderVersion);

    // The metadata uids of every mod loader the launcher can install.
    static QStringList loaderUids();
    // An instance has one loader: any other one goes, and what differs from the target is set.
    // `loaderUid` empty means no loader.
    static Plan plan(const QList<Component>& now, const QString& mcVersion, const QString& loaderUid, const QString& loaderVersion);

    // Makes the change in the component list and saves it. Nothing is done when one of them had its description edited by hand,
    // which keeps its version whatever is asked of it: then its name comes back.
    static QString putIn(PackProfile* profile, const Plan& plan);
    // What a profile has now, for plan().
    static QList<Component> partsOf(PackProfile* profile);

   signals:
    void instanceChanged();
    void busyChanged();
    void finished(bool ok);

   private:
    void done(bool ok, const QString& title, const QString& detail);

    QPointer<InstanceItem> m_item;
    Task::Ptr m_task;
    bool m_busy = false;
};

}  // namespace Portal
