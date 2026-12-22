// SPDX-License-Identifier: GPL-3.0-only
#include "PackChanges.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace PortalSocial {

namespace {

const QStringList kDo{ QStringLiteral("add"), QStringLiteral("remove"), QStringLiteral("set"), QStringLiteral("loader") };
const QStringList kTypes{ QStringLiteral("mod"), QStringLiteral("resourcepack"), QStringLiteral("shader") };
const QStringList kLoaders{ QStringLiteral("fabric"), QStringLiteral("quilt"), QStringLiteral("forge"), QStringLiteral("neoforge") };

bool matches(const char* pattern, const QString& text)
{
    return QRegularExpression(QRegularExpression::anchoredPattern(QString::fromLatin1(pattern))).match(text).hasMatch();
}
bool isId(const QString& text)
{
    return matches("[A-Za-z0-9]{8}", text);
}
bool isSha1(const QString& text)
{
    return matches("[0-9a-f]{40}", text);
}
bool isLoaderVersion(const QString& text)
{
    return matches("[A-Za-z0-9_.+-]{1,48}", text);
}

const SnapshotFile* fileOf(const QString& project, const PackNow& now)
{
    const auto it = std::find_if(now.files.cbegin(), now.files.cend(), [&](const SnapshotFile& file) { return file.projectId == project; });
    return it == now.files.cend() ? nullptr : &*it;
}

// What is there after a change and what was there before it: a hash, a loader's version, or nothing.
QString after(const PackChange& change)
{
    return change.what == PackChange::Do::Loader ? change.version : change.what == PackChange::Do::Remove ? QString() : change.sha1;
}
QString before(const PackChange& change)
{
    return change.what == PackChange::Do::Loader ? change.wasVersion : change.what == PackChange::Do::Add ? QString() : change.wasSha1;
}

// Where such a file lives, by the name of its project: which file it is there is another matter.
QString relOf(const QString& type, const QString& project)
{
    return (type == QLatin1String("mod") ? QStringLiteral("mods/") : type == QLatin1String("shader") ? QStringLiteral("shaderpacks/") : type == QLatin1String("resourcepack") ? QStringLiteral("resourcepacks/") : QString()) + project;
}

}  // namespace

QString typeOf(const VersionFacts& facts)
{
    const auto has = [&](const char* loader) { return facts.loaders.contains(QLatin1String(loader)); };
    if (has("fabric") || has("quilt") || has("forge") || has("neoforge"))
        return kTypes.at(0);
    if (has("iris") || has("optifine") || has("canvas") || has("vanilla"))
        return kTypes.at(2);
    if (has("minecraft"))
        return kTypes.at(1);
    return facts.loaders.isEmpty() && facts.fileName.endsWith(QLatin1String(".jar")) ? kTypes.at(0) : QString();
}

PackNow packOf(const RemoteVersion& version, const QHash<QString, VersionFacts>& known)
{
    PackNow out;
    out.loader = version.loader;
    out.loaderVersion = version.loaderVersion;
    for (const QString& id : version.modrinthIds) {
        const VersionFacts facts = known.value(id);
        SnapshotFile file;
        file.source = QStringLiteral("modrinth:") + id;
        file.projectId = facts.projectId;
        file.sha1 = facts.sha1;
        file.rel = relOf(typeOf(facts), facts.projectId);
        out.files.append(file);
    }
    return out;
}

QString typeOfFolder(const QString& rel)
{
    if (rel.startsWith(QLatin1String("mods/")))
        return kTypes.at(0);
    if (rel.startsWith(QLatin1String("resourcepacks/")))
        return kTypes.at(1);
    return rel.startsWith(QLatin1String("shaderpacks/")) ? kTypes.at(2) : QString();
}

QJsonObject PackChange::json() const
{
    QJsonObject was;
    QJsonObject out{ { QStringLiteral("do"), kDo.at(static_cast<int>(what)) } };
    if (what == Do::Loader) {
        out.insert(QStringLiteral("loader"), loader);
        out.insert(QStringLiteral("version"), version);
        out.insert(QStringLiteral("was"), QJsonObject{ { QStringLiteral("version"), wasVersion } });
        return out;
    }
    out.insert(QStringLiteral("type"), type);
    out.insert(QStringLiteral("site"), QStringLiteral("modrinth"));
    out.insert(QStringLiteral("project"), project);
    if (what != Do::Remove) {
        out.insert(QStringLiteral("version"), version);
        out.insert(QStringLiteral("hash"), sha1);
    }
    if (what != Do::Add) {
        was.insert(QStringLiteral("hash"), wasSha1);
        if (!wasVersion.isEmpty())
            was.insert(QStringLiteral("version"), wasVersion);
        out.insert(QStringLiteral("was"), was);
    }
    return out;
}

std::optional<PackChange> PackChange::read(const QJsonObject& from)
{
    PackChange out;
    const auto what = kDo.indexOf(from.value(QStringLiteral("do")).toString());
    if (what < 0)
        return std::nullopt;
    out.what = static_cast<Do>(what);
    const int is = from.value(QStringLiteral("s")).toInt();
    if (is < 0 || is > static_cast<int>(Is::Live))
        return std::nullopt;
    out.is = static_cast<Is>(is);
    out.inVersion = from.value(QStringLiteral("v")).toInt();
    out.madeFor = from.value(QStringLiteral("b")).toInt();
    out.until = from.value(QStringLiteral("u")).toInt();
    out.version = from.value(QStringLiteral("version")).toString();
    const QJsonObject was = from.value(QStringLiteral("was")).toObject();
    out.wasVersion = was.value(QStringLiteral("version")).toString();
    if (out.what == Do::Loader) {
        out.loader = from.value(QStringLiteral("loader")).toString();
        if (!kLoaders.contains(out.loader) || !isLoaderVersion(out.version) || !isLoaderVersion(out.wasVersion))
            return std::nullopt;
        return out;
    }
    out.type = from.value(QStringLiteral("type")).toString();
    out.project = from.value(QStringLiteral("project")).toString();
    if (!kTypes.contains(out.type) || from.value(QStringLiteral("site")).toString() != QLatin1String("modrinth") || !isId(out.project))
        return std::nullopt;
    if (out.what != Do::Remove) {
        out.sha1 = from.value(QStringLiteral("hash")).toString();
        if (!isId(out.version) || !isSha1(out.sha1))
            return std::nullopt;
    } else {
        out.version.clear();
    }
    if (out.what != Do::Add) {
        out.wasSha1 = was.value(QStringLiteral("hash")).toString();
        if (!isSha1(out.wasSha1) || (!out.wasVersion.isEmpty() && !isId(out.wasVersion)))
            return std::nullopt;
    } else {
        out.wasVersion.clear();
    }
    return out;
}

PackDifference packDifference(const PackNow& before, const PackNow& after)
{
    PackDifference out;
    QHash<QString, SnapshotFile> had;
    QSet<QString> hadSums;
    for (const SnapshotFile& file : before.files) {
        hadSums.insert(file.sha1);
        if (!file.projectId.isEmpty())
            had.insert(file.projectId, file);
    }
    QSet<QString> hasSums;
    for (const SnapshotFile& file : after.files)
        hasSums.insert(file.sha1);

    QSet<QString> seen;
    for (const SnapshotFile& file : after.files) {
        const QString type = typeOfFolder(file.rel);
        const QString version = versionIdOfSource(file.source);
        if (type.isEmpty())
            continue;
        if (file.projectId.isEmpty() || version.isEmpty() || !isSha1(file.sha1)) {
            if (!hadSums.contains(file.sha1))
                out.unlisted.append(file.name.isEmpty() ? file.rel.section(QLatin1Char('/'), -1) : file.name);
            continue;
        }
        // The same project twice is a mistake in the folder, and one of them says all there is to say.
        if (seen.contains(file.projectId))
            continue;
        seen.insert(file.projectId);
        PackChange change;
        change.type = type;
        change.project = file.projectId;
        change.version = version;
        change.sha1 = file.sha1;
        if (const auto old = had.constFind(file.projectId); old != had.cend()) {
            // A version can come as more than one file. It is the same version all the same.
            if (old->sha1 == file.sha1 || versionIdOfSource(old->source) == version)
                continue;
            change.what = PackChange::Do::Set;
            change.wasSha1 = old->sha1;
            change.wasVersion = versionIdOfSource(old->source);
        }
        out.changes.append(change);
    }
    for (const SnapshotFile& file : before.files) {
        const QString type = typeOfFolder(file.rel);
        if (type.isEmpty() || hasSums.contains(file.sha1) || seen.contains(file.projectId))
            continue;
        if (file.projectId.isEmpty() || !isSha1(file.sha1)) {
            out.unlisted.append(file.name.isEmpty() ? file.rel.section(QLatin1Char('/'), -1) : file.name);
            continue;
        }
        seen.insert(file.projectId);
        PackChange change;
        change.what = PackChange::Do::Remove;
        change.type = type;
        change.project = file.projectId;
        change.wasSha1 = file.sha1;
        change.wasVersion = versionIdOfSource(file.source);
        out.changes.append(change);
    }
    // Another loader is another pack: only its version is a change to this one.
    if (before.loader == after.loader && kLoaders.contains(after.loader) && before.loaderVersion != after.loaderVersion && isLoaderVersion(before.loaderVersion) &&
        isLoaderVersion(after.loaderVersion)) {
        PackChange change;
        change.what = PackChange::Do::Loader;
        change.loader = after.loader;
        change.version = after.loaderVersion;
        change.wasVersion = before.loaderVersion;
        out.changes.append(change);
    }
    out.unlisted.removeDuplicates();
    return out;
}

Stands howItStands(const PackChange& change, const PackNow& now)
{
    if (change.what == PackChange::Do::Loader) {
        if (change.loader != now.loader)
            return Stands::Differs;
        return now.loaderVersion == change.version ? Stands::Done : now.loaderVersion == change.wasVersion ? Stands::Fits : Stands::Differs;
    }
    const SnapshotFile* there = fileOf(change.project, now);
    switch (change.what) {
        case PackChange::Do::Add:
            return !there ? Stands::Fits : there->sha1 == change.sha1 ? Stands::Done : Stands::Differs;
        case PackChange::Do::Remove:
            return !there ? Stands::Done : there->sha1 == change.wasSha1 ? Stands::Fits : Stands::Differs;
        default:
            return !there ? Stands::Differs : there->sha1 == change.sha1 ? Stands::Done : there->sha1 == change.wasSha1 ? Stands::Fits : Stands::Differs;
    }
}

void apply(const PackChange& change, PackNow* now)
{
    if (change.what == PackChange::Do::Loader) {
        now->loader = change.loader;
        now->loaderVersion = change.version;
        return;
    }
    now->files.removeIf([&](const SnapshotFile& file) { return file.projectId == change.project; });
    if (change.what == PackChange::Do::Remove)
        return;
    SnapshotFile file;
    file.rel = relOf(change.type, change.project);
    file.sha1 = change.sha1;
    file.source = QStringLiteral("modrinth:") + change.version;
    file.projectId = change.project;
    now->files.append(file);
}

QList<PackChange> folded(const QList<PackChange>& changes)
{
    QStringList order;
    QHash<QString, PackChange> bySubject;
    for (const PackChange& change : changes) {
        const QString subject = change.subject();
        const auto before = bySubject.constFind(subject);
        if (before == bySubject.cend()) {
            order.append(subject);
            bySubject.insert(subject, change);
            continue;
        }
        const PackChange first = *before;
        PackChange both = change;
        // What was there at the very beginning, before the first of them.
        const bool wasThere = first.what != PackChange::Do::Add;
        both.wasSha1 = first.wasSha1;
        both.wasVersion = first.wasVersion;
        if (change.what != PackChange::Do::Loader) {
            const bool isThere = change.what != PackChange::Do::Remove;
            if (wasThere == isThere && (!isThere || change.sha1 == first.wasSha1)) {
                // There and back again.
                bySubject.remove(subject);
                order.removeOne(subject);
                continue;
            }
            both.what = !isThere ? PackChange::Do::Remove : wasThere ? PackChange::Do::Set : PackChange::Do::Add;
        } else if (change.version == first.wasVersion) {
            bySubject.remove(subject);
            order.removeOne(subject);
            continue;
        }
        bySubject.insert(subject, both);
    }
    QList<PackChange> out;
    for (const QString& subject : std::as_const(order))
        out.append(bySubject.value(subject));
    return out;
}

bool clash(const PackChange& one, const PackChange& other)
{
    return one.subject() == other.subject() && after(one) != after(other) && before(one) != after(other) && before(other) != after(one);
}

QList<QList<Wish>> clashes(const QList<Wish>& wishes)
{
    QStringList order;
    QHash<QString, QList<Wish>> about;
    for (const Wish& wish : wishes) {
        const QString subject = wish.change.subject();
        if (!about.contains(subject))
            order.append(subject);
        about[subject].append(wish);
    }
    QList<QList<Wish>> out;
    for (const QString& subject : std::as_const(order)) {
        const QList<Wish>& all = about[subject];
        bool any = false;
        for (qsizetype i = 0; i < all.size() && !any; ++i) {
            for (qsizetype j = i + 1; j < all.size() && !any; ++j)
                any = all.at(i).set != all.at(j).set && clash(all.at(i).change, all.at(j).change);
        }
        if (any)
            out.append(all);
    }
    return out;
}

std::optional<PackChange> onTopOf(const PackChange& mine, const PackChange& theirs)
{
    if (after(mine) == after(theirs))
        return std::nullopt;
    PackChange out = mine;
    out.wasSha1 = theirs.what == PackChange::Do::Remove ? QString() : theirs.sha1;
    out.wasVersion = theirs.what == PackChange::Do::Remove ? QString() : theirs.version;
    if (mine.what == PackChange::Do::Loader || mine.what == PackChange::Do::Remove)
        return out;
    out.what = theirs.what == PackChange::Do::Remove ? PackChange::Do::Add : PackChange::Do::Set;
    return out;
}

std::optional<PackChange> saidOf(const PackChange& change, const PackNow& now)
{
    const Stands stands = howItStands(change, now);
    if (stands == Stands::Done || (change.what == PackChange::Do::Loader && change.loader != now.loader))
        return std::nullopt;
    if (stands == Stands::Fits)
        return change;
    PackChange there;
    there.type = change.type;
    there.project = change.project;
    if (change.what == PackChange::Do::Loader) {
        there.what = PackChange::Do::Loader;
        there.loader = now.loader;
        there.version = now.loaderVersion;
    } else if (const SnapshotFile* file = fileOf(change.project, now)) {
        there.what = PackChange::Do::Add;
        there.sha1 = file->sha1;
        there.version = versionIdOfSource(file->source);
    } else {
        there.what = PackChange::Do::Remove;
    }
    return onTopOf(change, there);
}

}  // namespace PortalSocial
