// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceTransfer.h"

#include <QSet>
#include <QTimer>

#include <memory>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "InstanceCopyPrefs.h"
#include "InstanceCopyTask.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "ShellLibrary.h"

namespace Portal {

namespace {

bool flag(const QVariantMap& options, const char* name, bool fallback)
{
    const QVariant value = options.value(QLatin1String(name));
    return value.isValid() ? value.toBool() : fallback;
}

}  // namespace

InstanceTransfer::InstanceTransfer(QObject* parent) : QObject(parent) {}

QObject* InstanceTransfer::instance() const
{
    return m_item;
}

void InstanceTransfer::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    m_item = item;
    emit instanceChanged();
}

void InstanceTransfer::setBusy(const QString& busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

QString InstanceTransfer::freeCopyName(const QString& base, const QStringList& taken)
{
    const QSet<QString> used(taken.begin(), taken.end());
    QString name = tr("%1 (copy)").arg(base);
    for (int n = 2; used.contains(name); n++)
        name = tr("%1 (copy %2)").arg(base).arg(n);
    return name;
}

QString InstanceTransfer::copyName() const
{
    if (!m_item)
        return {};
    QStringList taken;
    if (Library* library = m_item->library()) {
        for (InstanceItem* item : library->instances())
            taken.append(item->name());
    }
    return freeCopyName(m_item->name(), taken);
}

void InstanceTransfer::run(const QString& what, Task* task, std::function<void(bool ok, const QString& reason)> then)
{
    m_task = task;
    m_progress = 0;
    m_stage.clear();
    emit progressChanged();
    setBusy(what);
    connect(task, &Task::progress, this, [this](qint64 current, qint64 total) {
        m_progress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
        emit progressChanged();
    });
    connect(task, &Task::status, this, [this](const QString& status) {
        m_stage = status;
        emit progressChanged();
    });
    connect(task, &Task::finished, this, [this, task, then = std::move(then)] {
        const bool ok = task->wasSuccessful();
        const QString reason = task->failReason();
        task->deleteLater();
        m_task.clear();
        setBusy(QString());
        then(ok, reason);
    });
    if (Activity* activity = Activity::current(); activity && m_item) {
        const QString name = m_item->name();
        activity->track(task, what, tr("Copying %1").arg(name), m_item->instanceId());
    }
    task->start();
}

void InstanceTransfer::duplicate(const QString& name, const QVariantMap& options)
{
    BaseInstance* inst = m_item ? m_item->instance() : nullptr;
    const QString clean = name.simplified();
    if (!inst || !m_busy.isEmpty() || clean.isEmpty())
        return;
    if (m_item->running() || m_item->launching()) {
        emit failed(tr("Close the game first. A copy made while Minecraft is writing its files can come out broken."));
        return;
    }

    InstanceCopyPrefs prefs;
    prefs.copySaves = flag(options, "worlds", true);
    prefs.keepPlaytime = flag(options, "playtime", true);
    prefs.copyGameOptions = flag(options, "settings", true);
    prefs.copyResourcePacks = flag(options, "resourcePacks", true);
    prefs.copyShaderPacks = flag(options, "shaderPacks", true);
    prefs.copyServers = flag(options, "servers", true);
    prefs.copyMods = flag(options, "mods", true);
    prefs.copyScreenshots = flag(options, "screenshots", true);

    auto* copy = new InstanceCopyTask(inst, prefs);
    copy->setName(clean);
    copy->setIcon(inst->iconKey());
    copy->setGroup(APPLICATION->instances()->getInstanceGroup(inst->id()));

    // The instance list names the copy as it commits it, right before the task says it succeeded.
    Task* staged = APPLICATION->instances()->wrapInstanceTask(copy);
    auto madeId = std::make_shared<QString>();
    connect(APPLICATION->instances(), &InstanceList::instanceSelectRequest, staged, [madeId](const QString& id) { *madeId = id; });
    QPointer<Library> guard(m_item->library());
    run(QStringLiteral("copy"), staged, [this, guard, madeId, fromId = m_item->instanceId()](bool ok, const QString& reason) {
        if (!ok) {
            emit failed(reason.isEmpty() ? tr("The copy was cancelled.") : reason);
            return;
        }
        if (madeId->isEmpty()) {
            emit copied(nullptr);
            return;
        }
        handOverCopy(guard, *madeId, fromId, 0);
    });
}

// The library hears about the new folder a moment after the task ends; the copy is waited for by its id.
void InstanceTransfer::handOverCopy(QPointer<Library> library, const QString& id, const QString& fromId, int tries)
{
    InstanceItem* made = library ? library->itemFor(id) : nullptr;
    if (made || !library || tries >= 30) {
        if (made)
            library->finishCopy(fromId, made);
        emit copied(made);
        return;
    }
    QTimer::singleShot(100, this, [this, library, id, fromId, tries] { handOverCopy(library, id, fromId, tries + 1); });
}

void InstanceTransfer::cancel()
{
    if (m_task)
        m_task->abort();
}

}  // namespace Portal
