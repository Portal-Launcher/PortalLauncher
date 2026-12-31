// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SettingsSync.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

#include "minecraft/sync/SyncRules.h"

namespace Sync {

SettingsSync::SettingsSync(const QString& storeDir, const QString& backupRoot) : m_store(storeDir), m_engine(m_store, m_config, m_env)
{
    m_env.backupRoot = backupRoot;
    m_store.load();
}

void SettingsSync::reloadStore()
{
    m_store.load();
}

LaunchStepResult SettingsSync::beforeLaunch(const Participant& instance)
{
    LaunchStepResult result;

    // The game saves options.txt whenever a setting changes, so its time stamp
    // is the best guess for when a missed session ended.
    QDateTime lastSaved;
    if (!instance.gameDir.isEmpty())
        lastSaved = QFileInfo(QDir(instance.gameDir).filePath(Files::Options)).lastModified();

    result.harvest = m_engine.harvest(instance, lastSaved);
    if (result.harvest.outcome == Outcome::Failed) {
        // a file we cannot read now cannot be written safely either
        result.apply.outcome = Outcome::Failed;
        result.apply.error = result.harvest.error;
        return result;
    }
    result.apply = m_engine.apply(m_engine.plan(instance));
    return result;
}

HarvestResult SettingsSync::afterExit(const Participant& instance)
{
    return m_engine.harvest(instance);
}

HarvestResult SettingsSync::harvest(const Participant& instance, const QDateTime& playedAt)
{
    return m_engine.harvest(instance, playedAt);
}

HarvestResult SettingsSync::startFrom(const Participant& instance)
{
    HarvestResult result;
    if (!m_store.ready(&result.error)) {
        result.outcome = Outcome::Failed;
        return result;
    }
    const SyncStore::Values before = m_store.values();
    m_store.setValues({});
    // An update that replaced its files no longer matters: it was picked for what it has now.
    m_store.removeSnapshot(instance.id);
    result = m_engine.harvest(instance);
    if (result.outcome != Outcome::Ok)
        m_store.setValues(before);
    return result;
}

bool SettingsSync::takeFrom(const QList<SharedValue>& values, bool alone, QString* error)
{
    if (!m_store.ready(error))
        return false;
    const SyncStore::Values before = m_store.values();
    if (alone)
        m_store.setValues({});
    for (const SharedValue& one : values)
        m_store.put(one.file, one.key, one.value);
    if (m_store.save(error))
        return true;
    m_store.setValues(before);
    return false;
}

bool SettingsSync::takeServers(const QList<ServersDat::Entry>& servers, const StoredValue& from, QString* error)
{
    if (!m_store.ready(error))
        return false;
    const QString path = m_store.blobPath(Files::Servers);
    QDir().mkpath(QFileInfo(path).absolutePath());
    const int added = ServersDat::mergeAppend(path, servers);
    if (added <= 0) {
        if (added < 0 && error)
            *error = QObject::tr("The server list could not be read or written.");
        return added == 0;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const SyncStore::Values before = m_store.values();
    StoredValue value = from;
    value.value = QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha1).toHex());
    m_store.put(Files::Servers, WholeFileKey, value);
    if (m_store.save(error))
        return true;
    m_store.setValues(before);
    return false;
}

Plan SettingsSync::plan(const Participant& instance) const
{
    return m_engine.plan(instance);
}

QList<Plan> SettingsSync::planAll(const QList<Participant>& instances) const
{
    QList<Plan> plans;
    plans.reserve(instances.size());
    for (const Participant& instance : instances)
        plans.append(m_engine.plan(instance));
    return plans;
}

ApplyResult SettingsSync::apply(const Plan& plan)
{
    return m_engine.apply(plan);
}

QList<HistoryEntry> SettingsSync::history() const
{
    QList<HistoryEntry> entries = m_store.history();
    std::stable_sort(entries.begin(), entries.end(), [](const HistoryEntry& a, const HistoryEntry& b) { return a.when > b.when; });
    return entries;
}

UndoResult SettingsSync::undo(const QString& historyId, bool force)
{
    return m_engine.undo(historyId, force);
}

}  // namespace Sync
