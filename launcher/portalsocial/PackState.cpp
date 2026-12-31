// SPDX-License-Identifier: GPL-3.0-only
#include "PackState.h"

#include <QCryptographicHash>
#include <QFileInfo>

#include <algorithm>

#include "modplatform/modrinth/shared/ModrinthSharedApi.h"

namespace PortalSocial {

namespace {

// One file of a pack, whichever way it is known.
struct Row {
    QString name;
    QString version;
    QString source;  // "modrinth" or "upload"
    // Equal stamps mean the same content. Empty when it cannot be told.
    QString stamp;
    double size = 0;
};
using Rows = QHash<QString, Row>;

QString baseName(const QString& path)
{
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? path : path.mid(slash + 1);
}

QString stem(const QString& fileName)
{
    return QFileInfo(fileName).completeBaseName();
}

Row modrinthRow(const QString& versionId, const VersionFacts* facts, const QHash<QString, QString>& titles, const QString& fallbackName,
                QString& keyOut)
{
    Row row;
    row.source = QStringLiteral("modrinth");
    row.stamp = QStringLiteral("v:") + versionId;
    const QString project = facts ? facts->projectId : QString();
    // Two versions of one project are the same mod; a version nobody knows stands for itself.
    keyOut = project.isEmpty() ? QStringLiteral("version:") + versionId : QStringLiteral("project:") + project;
    row.name = titles.value(project);
    if (row.name.isEmpty() && facts)
        row.name = facts->title;
    if (row.name.isEmpty())
        row.name = fallbackName.isEmpty() ? versionId : fallbackName;
    if (facts)
        row.version = facts->number;
    return row;
}

Changes compare(const Rows& before, const Rows& after)
{
    Changes out;
    for (auto it = after.constBegin(); it != after.constEnd(); ++it) {
        const auto old = before.constFind(it.key());
        if (old == before.constEnd()) {
            out.added.append({ it->name, it->version, it->source, it->size });
        } else if (!old->stamp.isEmpty() && !it->stamp.isEmpty() && old->stamp != it->stamp) {
            out.updated.append({ it->name, old->version, it->version });
        }
    }
    for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
        if (!after.contains(it.key()))
            out.removed.append({ it->name, it->version, it->source, it->size });
    }
    const auto byName = [](const auto& a, const auto& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; };
    std::sort(out.added.begin(), out.added.end(), byName);
    std::sort(out.updated.begin(), out.updated.end(), byName);
    std::sort(out.removed.begin(), out.removed.end(), byName);
    return out;
}

}  // namespace

UpdateState updateState(int appliedVersion, const std::optional<RemoteVersion>& remote, const QString& live)
{
    if (appliedVersion < 0)
        return UpdateState::NotInstalled;
    if (!remote)
        return UpdateState::Unknown;
    if (!remote->ready)
        return UpdateState::Uploading;
    return remote->version == appliedVersion && remote->live == live ? UpdateState::UpToDate : UpdateState::Available;
}

QString versionIdOfSource(const QString& source)
{
    static const QString prefix = QStringLiteral("modrinth:");
    return source.startsWith(prefix) ? source.mid(prefix.size()) : QString();
}

Changes diffSnapshots(const QList<SnapshotFile>& before, const QList<SnapshotFile>& after)
{
    const auto rows = [](const QList<SnapshotFile>& files) {
        Rows out;
        for (const SnapshotFile& file : files) {
            Row row;
            const bool known = !file.projectId.isEmpty();
            row.name = file.name.isEmpty() ? stem(baseName(file.rel)) : file.name;
            row.version = file.version;
            row.source = file.source.startsWith(QLatin1String("modrinth:")) ? QStringLiteral("modrinth") : QStringLiteral("upload");
            row.stamp = file.sha1;
            row.size = file.size > 0 ? static_cast<double>(file.size) : 0;
            out.insert(known ? QStringLiteral("project:") + file.projectId : QStringLiteral("file:") + baseName(file.rel).toLower(), row);
        }
        return out;
    };
    return compare(rows(before), rows(after));
}

QStringList versionIdsToResolve(const QList<ModrinthShared::ManagedFile>& installed, const RemoteVersion& remote)
{
    QStringList ids;
    QSet<QString> seen;
    const auto add = [&](const QString& id) {
        if (!id.isEmpty() && !seen.contains(id)) {
            seen.insert(id);
            ids.append(id);
        }
    };
    for (const auto& file : installed)
        add(versionIdOfSource(file.source));
    for (const QString& id : remote.modrinthIds)
        add(id);
    return ids;
}

Changes diffAgainstRemote(const QList<ModrinthShared::ManagedFile>& installed, const RemoteVersion& remote,
                          const QHash<QString, VersionFacts>& facts, const QHash<QString, QString>& titles)
{
    Rows before;
    for (const auto& file : installed) {
        const QString id = versionIdOfSource(file.source);
        QString key;
        Row row;
        if (!id.isEmpty()) {
            const auto known = facts.constFind(id);
            row = modrinthRow(id, known == facts.constEnd() ? nullptr : &*known, titles, stem(baseName(file.rel)), key);
        } else {
            key = QStringLiteral("file:") + baseName(file.rel).toLower();
            row.name = stem(baseName(file.rel));
            row.source = QStringLiteral("upload");
            row.stamp = file.size >= 0 ? QStringLiteral("s:") + QString::number(file.size) : QString();
            row.size = file.size > 0 ? static_cast<double>(file.size) : 0;
        }
        before.insert(key, row);
    }

    Rows after;
    for (const QString& id : remote.modrinthIds) {
        const auto known = facts.constFind(id);
        QString key;
        const Row row = modrinthRow(id, known == facts.constEnd() ? nullptr : &*known, titles, QString(), key);
        after.insert(key, row);
    }
    for (const ExternalFile& file : remote.externalFiles) {
        // The config bundle and the fork's own metadata are not files in the pack's folders.
        if (file.type == QLatin1String("configs") || file.name == QLatin1String(ModrinthShared::SHARE_META_FILE_NAME))
            continue;
        Row row;
        row.name = stem(file.name);
        row.source = QStringLiteral("upload");
        row.stamp = file.size >= 0 ? QStringLiteral("s:") + QString::number(static_cast<qint64>(file.size)) : QString();
        // Another upload under the same name and as big is still another file.
        for (const auto& old : installed) {
            if (versionIdOfSource(old.source).isEmpty() && baseName(old.rel).compare(file.name, Qt::CaseInsensitive) == 0 &&
                !ModrinthShared::sameUpload(old, static_cast<qint64>(file.size), ModrinthShared::uploadLink(file.url)))
                row.stamp += QStringLiteral(" other");
        }
        row.size = file.size > 0 ? file.size : 0;
        after.insert(QStringLiteral("file:") + file.name.toLower(), row);
    }
    return compare(before, after);
}

QString sharedMark(const QString& packId, const QString& userId)
{
    if (packId.isEmpty() || userId.isEmpty())
        return {};
    const QByteArray said = "portal-pack\n" + packId.toUtf8() + '\n' + QString(userId).remove(QLatin1Char('-')).toLower().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(said, QCryptographicHash::Sha256).toHex().left(32));
}

PlayingMatch matchPlaying(const QString& userId, const QString& playing, const QList<PackRef>& packs, const QList<InviteRef>& invites, const QString& mark)
{
    PlayingMatch match;
    if (!mark.isEmpty()) {
        for (const PackRef& pack : packs) {
            if (sharedMark(pack.packId, userId) == mark) {
                match.packId = pack.packId;
                match.instanceId = pack.instanceId;
                match.server = pack.server;
                return match;
            }
        }
    }
    const QString wanted = playing.trimmed().toLower();
    if (wanted.isEmpty())
        return match;
    for (const PackRef& pack : packs) {
        if (pack.membersKnown && pack.name.trimmed().toLower() == wanted && pack.memberIds.contains(userId)) {
            match.packId = pack.packId;
            match.instanceId = pack.instanceId;
            match.server = pack.server;
            return match;
        }
    }
    for (const InviteRef& invite : invites) {
        if (invite.name.trimmed().toLower() == wanted) {
            match.packId = invite.packId;
            match.inviteId = invite.inviteId;
            return match;
        }
    }
    return match;
}

bool hasUnpushedChanges(const QString& stored, const QString& current)
{
    return !stored.isEmpty() && stored != current;
}

}  // namespace PortalSocial
