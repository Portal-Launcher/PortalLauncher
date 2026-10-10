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

// What an instance is put together from: Minecraft, the libraries it needs, a
// mod loader, and whatever was added by hand (a Java agent, a jar mod, a
// replacement minecraft.jar). The same list the classic version page shows,
// with the same things to do to one entry, each going through the instance's
// own component list.
class InstanceComponents : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    // [{ uid, name, version, enabled, loaded, custom, canDisable, canMove, canRemove, canCustomize, canRevert, canChangeVersion, problem }], in load order.
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    // The versions one component can be set to, once `wantVersions` has fetched them.
    Q_PROPERTY(QString versionsFor READ versionsFor NOTIFY versionsChanged)
    Q_PROPERTY(QVariantList versions READ versions NOTIFY versionsChanged)
    Q_PROPERTY(bool versionsLoading READ versionsLoading NOTIFY versionsChanged)

   public:
    explicit InstanceComponents(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QVariantList all() const;
    QString versionsFor() const { return m_versionsFor; }
    QVariantList versions() const { return m_versions; }
    bool versionsLoading() const { return m_versionsTask != nullptr; }

    // Asks for the versions of one component: [{ version, recommended }], newest first.
    Q_INVOKABLE void wantVersions(const QString& uid);
    Q_INVOKABLE void setVersion(const QString& uid, const QString& version);
    Q_INVOKABLE void setEnabled(const QString& uid, bool on);
    Q_INVOKABLE void move(const QString& uid, bool up);
    Q_INVOKABLE void remove(const QString& uid);
    // Makes the component's description a file of this instance, so it can be edited.
    Q_INVOKABLE void customize(const QString& uid);
    // Throws the edited description away for the one the launcher ships.
    Q_INVOKABLE void revert(const QString& uid);
    // Opens a customized component's file in the editor chosen in Settings.
    Q_INVOKABLE void edit(const QString& uid);
    // The four ways to add something by hand. Each opens the system file picker.
    // what: agent, jarMod, customJar, component.
    Q_INVOKABLE void add(const QString& what);
    // The same without a picker, for files that are already known.
    Q_INVOKABLE void addFiles(const QString& what, const QStringList& files);
    // An empty component to fill in by hand. Returns what is wrong with the uid or name, or nothing.
    Q_INVOKABLE QString addEmpty(const QString& uid, const QString& name);

    // What is wrong with a uid for a new component, in plain words; nothing when it is fine.
    static QString uidProblem(const QString& uid, const QStringList& taken);

   signals:
    void instanceChanged();
    void changed();
    void versionsChanged();

   private:
    PackProfile* profile() const;
    int rowOf(const QString& uid) const;
    bool locked() const;
    void watch();
    void readVersions();
    void afterChange();

    QPointer<InstanceItem> m_item;
    QPointer<PackProfile> m_watched;
    QString m_versionsFor;
    QVariantList m_versions;
    Task::Ptr m_versionsTask;
};

}  // namespace Portal
