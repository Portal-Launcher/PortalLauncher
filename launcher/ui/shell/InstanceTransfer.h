// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>

#include "tasks/Task.h"

namespace Portal {

class InstanceItem;
class Library;

// Making a copy of an instance without the classic dialog: the window asks the
// questions, this runs the launcher's own copy task and reports how far it is.
class InstanceTransfer : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    // "" or "copy"
    Q_PROPERTY(QString busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)

   public:
    explicit InstanceTransfer(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QString busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }

    // A name no instance has yet: "Name (copy)", "Name (copy 2)", ...
    Q_INVOKABLE QString copyName() const;
    // options: { worlds, playtime, settings, resourcePacks, shaderPacks, servers, mods, screenshots } (all true when left out).
    // Ends in `copied` with the new instance, or `failed`.
    Q_INVOKABLE void duplicate(const QString& name, const QVariantMap& options);

    Q_INVOKABLE void cancel();
    // The first name of the form "base (copy)", "base (copy 2)" that is not taken.
    static QString freeCopyName(const QString& base, const QStringList& taken);

   signals:
    void instanceChanged();
    void busyChanged();
    void progressChanged();
    void copied(QObject* instance);
    void failed(const QString& reason);

   private:
    void run(const QString& what, Task* task, std::function<void(bool ok, const QString& reason)> then);
    void handOverCopy(QPointer<Library> library, const QString& id, const QString& fromId, int tries);
    void setBusy(const QString& busy);

    QPointer<InstanceItem> m_item;
    QPointer<Task> m_task;
    QString m_busy;
    double m_progress = 0;
    QString m_stage;
};

}  // namespace Portal
