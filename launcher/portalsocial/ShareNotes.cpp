// SPDX-License-Identifier: GPL-3.0-only
#include "ShareNotes.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "KeptFile.h"

#include "PrivateServers.h"

namespace PortalSocial {

QString ShareNotes::filePath(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("portal-share.json"));
}

void ShareNotes::sentServers(const QList<ServersDat::Entry>& sent, double at)
{
    serversAt = at;
    serversKnown = true;
    servers = sent;
}

QString ShareNotes::privateSince(const QList<ServersDat::Entry>& now, const PrivateServers::Store& kept) const
{
    for (const ServersDat::Entry& entry : serversKnown ? servers : now) {
        if (!kept.contains(entry.address) || (!serversKnown && static_cast<double>(kept.since(entry.address)) < serversAt))
            continue;
        return entry.name.trimmed().isEmpty() ? entry.address : entry.name;
    }
    return {};
}

QByteArray ShareNotes::toJson() const
{
    QJsonArray files;
    for (const SnapshotFile& file : snapshot) {
        files.append(QJsonObject{ { "rel", file.rel },
                                  { "sha1", file.sha1 },
                                  { "size", static_cast<double>(file.size) },
                                  { "source", file.source },
                                  { "projectId", file.projectId },
                                  { "name", file.name },
                                  { "version", file.version } });
    }
    QJsonObject root{ { "format", 1 },
                            { "link", link },
                            { "linkMadeAt", linkMadeAt },
                            { "linkDays", linkDays },
                            { "linkMaxUses", linkMaxUses },
                            { "lastPushAt", lastPushAt },
                            { "serversAt", serversAt },
                            { "snapshotVersion", snapshotVersion },
                            { "snapshot", files } };
    if (serversKnown) {
        QJsonArray sent;
        for (const ServersDat::Entry& entry : servers)
            sent.append(QJsonObject{ { "name", entry.name }, { "address", entry.address } });
        root.insert(QStringLiteral("servers"), sent);
    }
    if (!held.isEmpty()) {
        QJsonArray stayed;
        for (const HeldFile& file : held)
            stayed.append(QJsonObject{ { "path", file.path }, { "why", file.why } });
        root.insert(QStringLiteral("held"), stayed);
    }
    if (!letGo.isEmpty())
        root.insert(QStringLiteral("letGo"), QJsonArray::fromStringList(letGo));
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

ShareNotes ShareNotes::fromJson(const QByteArray& json)
{
    ShareNotes notes;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    notes.link = root.value(QStringLiteral("link")).toString();
    notes.linkMadeAt = root.value(QStringLiteral("linkMadeAt")).toDouble();
    notes.linkDays = root.value(QStringLiteral("linkDays")).toInt();
    notes.linkMaxUses = root.value(QStringLiteral("linkMaxUses")).toInt();
    notes.lastPushAt = root.value(QStringLiteral("lastPushAt")).toDouble();
    notes.serversAt = root.value(QStringLiteral("serversAt")).toDouble();
    notes.serversKnown = root.value(QStringLiteral("servers")).isArray();
    for (const QJsonValue& value : root.value(QStringLiteral("servers")).toArray()) {
        ServersDat::Entry entry;
        entry.name = value[QStringLiteral("name")].toString();
        entry.address = value[QStringLiteral("address")].toString();
        if (!entry.address.isEmpty())
            notes.servers.append(entry);
    }
    for (const QJsonValue& value : root.value(QStringLiteral("held")).toArray()) {
        if (const QString path = value[QStringLiteral("path")].toString(); !path.isEmpty())
            notes.held.append({ path, value[QStringLiteral("why")].toString() });
    }
    for (const QJsonValue& value : root.value(QStringLiteral("letGo")).toArray())
        notes.letGo.append(value.toString());
    notes.snapshotVersion = root.value(QStringLiteral("snapshotVersion")).toInt(-1);
    for (const QJsonValue& value : root.value(QStringLiteral("snapshot")).toArray()) {
        const QJsonObject object = value.toObject();
        SnapshotFile file;
        file.rel = object.value(QStringLiteral("rel")).toString();
        file.sha1 = object.value(QStringLiteral("sha1")).toString();
        file.size = static_cast<qint64>(object.value(QStringLiteral("size")).toDouble(-1));
        file.source = object.value(QStringLiteral("source")).toString();
        file.projectId = object.value(QStringLiteral("projectId")).toString();
        file.name = object.value(QStringLiteral("name")).toString();
        file.version = object.value(QStringLiteral("version")).toString();
        if (!file.rel.isEmpty())
            notes.snapshot.append(file);
    }
    return notes;
}

ShareNotes ShareNotes::load(const QString& instanceRoot)
{
    auto state = KeptFile::State::NotRead;
    const auto bytes = KeptFile::bytesOf(filePath(instanceRoot), &state);
    ShareNotes notes = bytes ? fromJson(*bytes) : ShareNotes();
    notes.unread = state == KeptFile::State::Unreadable;
    return notes;
}

bool ShareNotes::save(const QString& instanceRoot) const
{
    // These are not what the file says, only what was learned since: the file is worth more.
    if (unread)
        return false;
    return KeptFile::save(filePath(instanceRoot), toJson()).isEmpty();
}

void ShareNotes::remove(const QString& instanceRoot)
{
    QFile::remove(filePath(instanceRoot));
}

QList<SnapshotFile> snapshotOf(const QList<ManifestRow>& rows)
{
    QList<SnapshotFile> out;
    for (const ManifestRow& row : rows) {
        if (row.rel.isEmpty() || row.leftOut || row.source == QLatin1String("disabled") || row.source == QLatin1String("blocked"))
            continue;
        SnapshotFile file;
        file.rel = row.rel;
        file.sha1 = row.sha1;
        file.size = static_cast<qint64>(row.fileSize);
        file.source = row.versionId.isEmpty() ? QStringLiteral("external") : QStringLiteral("modrinth:") + row.versionId;
        file.projectId = row.projectId;
        file.name = row.name;
        file.version = row.version;
        out.append(file);
    }
    return out;
}

}  // namespace PortalSocial
