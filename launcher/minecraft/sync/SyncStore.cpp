// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncStore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include "KeptFile.h"
#include "SetAside.h"
#include "minecraft/sync/SyncRules.h"

namespace Sync {

namespace {

constexpr int FormatVersion = 1;

enum class JsonRead { Missing, Ok, Damaged, Unreadable, Newer };

QString timeText(const QDateTime& when)
{
    return when.toUTC().toString(Qt::ISODateWithMs);
}

QDateTime timeFrom(const QJsonValue& value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

JsonRead readObject(const QString& path, QJsonObject& object, int tries = 5)
{
    KeptFile::State state = KeptFile::State::NotRead;
    const auto bytes = KeptFile::bytesOf(path, &state, tries);
    if (!bytes)
        return state == KeptFile::State::Missing ? JsonRead::Missing : JsonRead::Unreadable;
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(*bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject())
        return JsonRead::Damaged;
    object = doc.object();
    const int version = object.value(QLatin1String("formatVersion")).toInt(-1);
    // a file from a newer launcher may mean things we would get wrong. Nothing is wrong with it, so it stays as it is
    if (version > FormatVersion)
        return JsonRead::Newer;
    return version >= 1 ? JsonRead::Ok : JsonRead::Damaged;
}

bool writeObject(const QString& path, const QJsonObject& object, QString* error)
{
    const QString problem = KeptFile::save(path, QJsonDocument(object).toJson(QJsonDocument::Compact));
    if (problem.isEmpty())
        return true;
    if (error)
        *error = QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), problem);
    return false;
}

QJsonObject toJson(const Participant& instance)
{
    return {
        { QLatin1String("id"), instance.id },
        { QLatin1String("name"), instance.name },
        { QLatin1String("gameDir"), instance.gameDir },
        { QLatin1String("minecraftVersion"), instance.minecraftVersion },
    };
}

Participant participantFrom(const QJsonObject& object)
{
    Participant instance;
    instance.id = object.value(QLatin1String("id")).toString();
    instance.name = object.value(QLatin1String("name")).toString();
    instance.gameDir = object.value(QLatin1String("gameDir")).toString();
    instance.minecraftVersion = object.value(QLatin1String("minecraftVersion")).toString();
    return instance;
}

QJsonObject toJson(const Change& change)
{
    QJsonObject object{
        { QLatin1String("file"), change.file },
        { QLatin1String("key"), change.key },
        { QLatin1String("category"), categoryId(change.category) },
        { QLatin1String("from"), change.from },
        { QLatin1String("to"), change.to },
    };
    if (change.additions != 0)
        object.insert(QLatin1String("additions"), change.additions);
    return object;
}

Change changeFrom(const QJsonObject& object)
{
    Change change;
    change.file = object.value(QLatin1String("file")).toString();
    change.key = object.value(QLatin1String("key")).toString();
    change.category = categoryFromId(object.value(QLatin1String("category")).toString());
    change.from = object.value(QLatin1String("from")).toString();
    change.to = object.value(QLatin1String("to")).toString();
    change.additions = object.value(QLatin1String("additions")).toInt();
    return change;
}

QJsonObject toJson(const HistoryEntry& entry)
{
    QJsonArray changes;
    for (const Change& change : entry.changes)
        changes.append(toJson(change));
    QJsonArray files;
    for (const BackedUpFile& file : entry.files) {
        files.append(QJsonObject{
            { QLatin1String("file"), file.file },
            { QLatin1String("existedBefore"), file.existedBefore },
            { QLatin1String("hashAfter"), QString::fromLatin1(file.hashAfter.toHex()) },
        });
    }
    return {
        { QLatin1String("id"), entry.id },
        { QLatin1String("when"), timeText(entry.when) },
        { QLatin1String("instance"), toJson(entry.instance) },
        { QLatin1String("backupDir"), entry.backupDir },
        { QLatin1String("undone"), entry.undone },
        { QLatin1String("changes"), changes },
        { QLatin1String("files"), files },
    };
}

HistoryEntry historyFrom(const QJsonObject& object)
{
    HistoryEntry entry;
    entry.id = object.value(QLatin1String("id")).toString();
    entry.when = timeFrom(object.value(QLatin1String("when")));
    entry.instance = participantFrom(object.value(QLatin1String("instance")).toObject());
    entry.backupDir = object.value(QLatin1String("backupDir")).toString();
    entry.undone = object.value(QLatin1String("undone")).toBool();
    const QJsonArray changes = object.value(QLatin1String("changes")).toArray();
    for (const QJsonValue& change : changes)
        entry.changes.append(changeFrom(change.toObject()));
    const QJsonArray files = object.value(QLatin1String("files")).toArray();
    for (const QJsonValue& value : files) {
        const QJsonObject file = value.toObject();
        BackedUpFile backedUp;
        backedUp.file = file.value(QLatin1String("file")).toString();
        backedUp.existedBefore = file.value(QLatin1String("existedBefore")).toBool(true);
        backedUp.hashAfter = QByteArray::fromHex(file.value(QLatin1String("hashAfter")).toString().toLatin1());
        entry.files.append(backedUp);
    }
    return entry;
}

}  // namespace

SyncStore::SyncStore(const QString& dir) : m_dir(dir) {}

QString SyncStore::filePath() const
{
    return QDir(m_dir).filePath(QStringLiteral("settings-sync.json"));
}

QString SyncStore::blobPath(const QString& file) const
{
    return QDir(m_dir).filePath(QLatin1String("files/") + file);
}

QString SyncStore::snapshotPath(const QString& instanceId) const
{
    // Instance ids are folder names. Percent-encoding keeps them readable and
    // legal as file names; anything unreasonably long gets a hash instead.
    QString name = QString::fromLatin1(QUrl::toPercentEncoding(instanceId));
    if (name.isEmpty() || name.size() > 100)
        name = QString::fromLatin1(QCryptographicHash::hash(instanceId.toUtf8(), QCryptographicHash::Sha1).toHex());
    return QDir(m_dir).filePath(QLatin1String("snapshots/instance-") + name + QLatin1String(".json"));
}

SyncStore::LoadState SyncStore::load(int tries)
{
    m_values.clear();
    m_history.clear();
    m_newer = false;

    QJsonObject root;
    switch (readObject(filePath(), root, tries)) {
        case JsonRead::Missing:
            m_state = LoadState::Empty;
            return m_state;
        case JsonRead::Damaged:
            SetAside::keep(filePath(), {});
            m_state = LoadState::Recovered;
            return m_state;
        case JsonRead::Newer:
            m_newer = true;
            [[fallthrough]];
        case JsonRead::Unreadable:
            // Nothing is saved over it: see save().
            m_state = LoadState::Unreadable;
            return m_state;
        case JsonRead::Ok:
            break;
    }

    const QJsonObject files = root.value(QLatin1String("values")).toObject();
    for (auto file = files.constBegin(); file != files.constEnd(); ++file) {
        const QJsonObject keys = file.value().toObject();
        QHash<QString, StoredValue>& target = m_values[file.key()];
        target.reserve(keys.size());
        for (auto key = keys.constBegin(); key != keys.constEnd(); ++key) {
            const QJsonObject object = key.value().toObject();
            StoredValue value;
            value.value = object.value(QLatin1String("value")).toString();
            value.sourceId = object.value(QLatin1String("sourceId")).toString();
            value.sourceName = object.value(QLatin1String("sourceName")).toString();
            value.sourceVersion = object.value(QLatin1String("sourceVersion")).toString();
            value.updatedAt = timeFrom(object.value(QLatin1String("updatedAt")));
            target.insert(key.key(), value);
        }
    }

    const QJsonArray history = root.value(QLatin1String("history")).toArray();
    for (const QJsonValue& entry : history)
        m_history.append(historyFrom(entry.toObject()));

    m_state = LoadState::Loaded;
    return m_state;
}

bool SyncStore::ready(QString* error)
{
    if (m_state == LoadState::Unreadable)
        load(1);
    if (m_state != LoadState::Unreadable)
        return true;
    if (error) {
        const QString path = QDir::toNativeSeparators(filePath());
        *error = m_newer ? QObject::tr("%1 was written by a newer version of Portal.").arg(path)
                         : QObject::tr("%1 could not be read. Another program may have it open.").arg(path);
    }
    return false;
}

bool SyncStore::save(QString* error) const
{
    if (m_state == LoadState::Unreadable) {
        // What is in memory was put together without what the file says.
        if (error)
            *error = QObject::tr("%1 could not be read. Another program may have it open.").arg(QDir::toNativeSeparators(filePath()));
        return false;
    }
    QJsonObject files;
    for (auto file = m_values.constBegin(); file != m_values.constEnd(); ++file) {
        QJsonObject keys;
        for (auto key = file->constBegin(); key != file->constEnd(); ++key) {
            keys.insert(key.key(), QJsonObject{
                                       { QLatin1String("value"), key->value },
                                       { QLatin1String("sourceId"), key->sourceId },
                                       { QLatin1String("sourceName"), key->sourceName },
                                       { QLatin1String("sourceVersion"), key->sourceVersion },
                                       { QLatin1String("updatedAt"), timeText(key->updatedAt) },
                                   });
        }
        files.insert(file.key(), keys);
    }

    QJsonArray history;
    for (const HistoryEntry& entry : m_history)
        history.append(toJson(entry));

    const QJsonObject root{
        { QLatin1String("formatVersion"), FormatVersion },
        { QLatin1String("values"), files },
        { QLatin1String("history"), history },
    };
    return writeObject(filePath(), root, error);
}

const StoredValue* SyncStore::find(const QString& file, const QString& key) const
{
    const auto values = m_values.constFind(file);
    if (values == m_values.constEnd())
        return nullptr;
    const auto value = values->constFind(key);
    return value == values->constEnd() ? nullptr : &*value;
}

const QHash<QString, StoredValue>& SyncStore::valuesFor(const QString& file) const
{
    static const QHash<QString, StoredValue> none;
    const auto values = m_values.constFind(file);
    return values == m_values.constEnd() ? none : *values;
}

void SyncStore::put(const QString& file, const QString& key, const StoredValue& value)
{
    m_values[file].insert(key, value);
}

Snapshot SyncStore::loadSnapshot(const QString& instanceId, bool* unreadable) const
{
    if (unreadable)
        *unreadable = false;
    Snapshot snapshot;
    const QString path = snapshotPath(instanceId);
    QJsonObject root;
    switch (readObject(path, root)) {
        case JsonRead::Missing:
            return snapshot;
        case JsonRead::Damaged:
            // Without a baseline nothing this instance has counts as a change,
            // so the worst a lost snapshot can do is drop one session's edits.
            SetAside::keep(path, {});
            return snapshot;
        case JsonRead::Newer:
        case JsonRead::Unreadable:
            if (unreadable)
                *unreadable = true;
            return snapshot;
        case JsonRead::Ok:
            break;
    }
    const QJsonObject files = root.value(QLatin1String("values")).toObject();
    for (auto file = files.constBegin(); file != files.constEnd(); ++file) {
        const QJsonObject keys = file.value().toObject();
        QHash<QString, QString>& target = snapshot[file.key()];
        target.reserve(keys.size());
        for (auto key = keys.constBegin(); key != keys.constEnd(); ++key)
            target.insert(key.key(), key.value().toString());
    }
    return snapshot;
}

bool SyncStore::saveSnapshot(const QString& instanceId, const Snapshot& snapshot, QString* error) const
{
    QJsonObject files;
    for (auto file = snapshot.constBegin(); file != snapshot.constEnd(); ++file) {
        QJsonObject keys;
        for (auto key = file->constBegin(); key != file->constEnd(); ++key)
            keys.insert(key.key(), key.value());
        files.insert(file.key(), keys);
    }
    const QJsonObject root{
        { QLatin1String("formatVersion"), FormatVersion },
        { QLatin1String("instanceId"), instanceId },
        { QLatin1String("values"), files },
    };
    return writeObject(snapshotPath(instanceId), root, error);
}

bool SyncStore::removeSnapshot(const QString& instanceId) const
{
    const QString path = snapshotPath(instanceId);
    return QFile::remove(path) || !QFile::exists(path);
}

bool SyncStore::renameInstance(const QString& from, const QString& to, const std::function<QString(const QString&)>& moved, QString* error)
{
    if (!ready(error))
        return false;
    bool unreadable = false;
    const Snapshot snapshot = loadSnapshot(from, &unreadable);
    if (unreadable) {
        if (error)
            *error = QObject::tr("%1 could not be read. Another program may have it open.").arg(QDir::toNativeSeparators(snapshotPath(from)));
        return false;
    }
    // One that is there already belonged to an instance that is gone.
    if (snapshot.isEmpty() ? !removeSnapshot(to) : !saveSnapshot(to, snapshot, error))
        return false;

    const Values valuesBefore = m_values;
    const QList<HistoryEntry> historyBefore = m_history;
    bool touched = false;
    for (auto& keys : m_values) {
        for (StoredValue& value : keys) {
            if (value.sourceId != from)
                continue;
            value.sourceId = to;
            touched = true;
        }
    }
    for (HistoryEntry& entry : m_history) {
        if (entry.instance.id != from)
            continue;
        entry.instance.id = to;
        entry.instance.gameDir = moved(entry.instance.gameDir);
        entry.backupDir = moved(entry.backupDir);
        touched = true;
    }
    if (touched && !save(error)) {
        m_values = valuesBefore;
        m_history = historyBefore;
        return false;
    }
    // "pack" and "Pack" are one file on Windows.
    if (snapshotPath(from).compare(snapshotPath(to), Qt::CaseInsensitive) != 0)
        removeSnapshot(from);
    return true;
}

}  // namespace Sync
