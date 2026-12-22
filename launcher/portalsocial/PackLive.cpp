// SPDX-License-Identifier: GPL-3.0-only
#include "PackLive.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <utility>

#include "PackChanges.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "portalaccount/Service.h"

namespace PortalSocial {

namespace {

struct Words {
    Q_DECLARE_TR_FUNCTIONS(PortalSocial::PackLive)
};

// The game waits for this answer before it starts.
constexpr int kPatience = 4000;
constexpr int kAtOnce = 100;

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

QString placeOf(const QJsonObject& item)
{
    return QString::number(item.value(str("n")).toInt()) + QLatin1Char('.') + QString::number(item.value(str("i")).toInt());
}

QString placesOf(const QJsonArray& live)
{
    QStringList out;
    for (const QJsonValue& one : live)
        out.append(placeOf(one.toObject()));
    return out.join(QLatin1Char(' '));
}

// A Quilt pack runs Fabric's mods too.
bool runsOn(const VersionFacts& facts, const QString& type, const QString& game, const QString& loader)
{
    if (!facts.gameVersions.contains(game))
        return false;
    return type != QLatin1String("mod") || facts.loaders.contains(loader) || (loader == QLatin1String("quilt") && facts.loaders.contains(str("fabric")));
}

struct Asking {
    QObject* ctx = nullptr;
    QJsonObject version;
    QJsonArray live;
    Laid then;
    QStringList ids;
    QHash<QString, VersionFacts> known;
};

void askProjects(const std::shared_ptr<Asking>& job)
{
    QStringList projects;
    for (const QJsonValue& one : std::as_const(job->live)) {
        const auto change = PackChange::read(one.toObject());
        if (change && !change->project.isEmpty() && change->what != PackChange::Do::Remove && !projects.contains(change->project))
            projects.append(change->project);
    }
    ModrinthShared::getProjectsBulk(job->ctx, projects, [job](const ModrinthShared::Response& res) {
        if (!res.ok || !res.json.isArray())
            return job->then({}, res.error.isEmpty() ? Words::tr("Modrinth's answer about the mods of this pack made no sense.") : res.error);
        QStringList listed;
        for (const QJsonValue& one : res.json.array()) {
            const QString status = one.toObject().value(str("status")).toString();
            if (status == QLatin1String("approved") || status == QLatin1String("archived"))
                listed.append(one.toObject().value(str("id")).toString());
        }
        const LaidOver out = layOver(job->version, job->live, job->known, listed);
        job->then(out.version, {});
    });
}

void askVersions(const std::shared_ptr<Asking>& job, qsizetype from)
{
    if (from >= job->ids.size())
        return askProjects(job);
    ModrinthShared::getVersionsBulk(job->ctx, job->ids.mid(from, kAtOnce), [job, from](const ModrinthShared::Response& res) {
        if (!res.ok || !res.json.isArray())
            return job->then({}, res.error.isEmpty() ? Words::tr("Modrinth's answer about the mods of this pack made no sense.") : res.error);
        job->known.insert(parseVersions(res.json));
        askVersions(job, from + kAtOnce);
    });
}

void lay(QObject* ctx, const ModrinthShared::Attachment& here, const QJsonObject& version, const QJsonArray& live, const Laid& then)
{
    if (live.isEmpty())
        return then(version, {});
    // Nothing is new: what was found out about them the last time still holds.
    if (version.value(str("version")).toInt(-1) == here.appliedVersion && placesOf(live) == placesOf(here.live)) {
        QJsonObject same = version;
        same.insert(str("portal_live"), liveMark(here.live));
        same.insert(str("portal_live_items"), here.live);
        return then(same, {});
    }
    auto job = std::make_shared<Asking>();
    job->ctx = ctx;
    job->version = version;
    job->live = live;
    job->then = then;
    const auto want = [&](const QString& id) {
        if (!id.isEmpty() && !job->ids.contains(id))
            job->ids.append(id);
    };
    for (const QJsonValue& id : version.value(str("modrinth_ids")).toArray())
        want(id.toString());
    for (const QJsonValue& one : live) {
        if (const auto change = PackChange::read(one.toObject()); change && change->what != PackChange::Do::Loader)
            want(change->version);
    }
    askVersions(job, 0);
}

}  // namespace

QString liveMark(const QJsonArray& live)
{
    QStringList out;
    for (const QJsonValue& one : live) {
        if (const QJsonObject item = one.toObject(); item.value(str("laid")).toBool())
            out.append(placeOf(item));
    }
    return out.join(QLatin1Char(' '));
}

LaidOver layOver(const QJsonObject& version, const QJsonArray& live, const QHash<QString, VersionFacts>& known, const QStringList& listed)
{
    PackNow now;
    now.loader = version.value(str("loader")).toString();
    now.loaderVersion = version.value(str("loader_version")).toString();
    const QString game = version.value(str("game_version")).toString();
    const int number = version.value(str("version")).toInt(-1);
    for (const QJsonValue& id : version.value(str("modrinth_ids")).toArray()) {
        // One Modrinth no longer knows keeps its place in the list, and nothing can be said about it.
        const VersionFacts facts = known.value(id.toString());
        SnapshotFile file;
        file.source = str("modrinth:") + id.toString();
        file.projectId = facts.projectId;
        file.sha1 = facts.sha1;
        now.files.append(file);
    }

    LaidOver out;
    out.version = version;
    for (const QJsonValue& one : live) {
        QJsonObject item = one.toObject();
        item.remove(str("laid"));
        const auto change = PackChange::read(item);
        const bool brings = change && (change->what == PackChange::Do::Add || change->what == PackChange::Do::Set);
        bool right = change && change->is == PackChange::Is::Live && howItStands(*change, now) == Stands::Fits;
        if (right && brings) {
            const auto facts = known.constFind(change->version);
            // The very file that was named, and nothing Modrinth took down. A pack that moved to another Minecraft
            // since does not get what was meant for the old one.
            right = facts != known.cend() && facts->projectId == change->project && facts->sha1 == change->sha1 && listed.contains(change->project) &&
                    (change->madeFor == number || runsOn(*facts, change->type, game, now.loader));
        }
        if (right) {
            apply(*change, &now);
            item.insert(str("laid"), true);
        }
        out.live.append(item);
    }
    QJsonArray ids;
    for (const SnapshotFile& file : std::as_const(now.files))
        ids.append(versionIdOfSource(file.source));
    out.version.insert(str("modrinth_ids"), ids);
    out.version.insert(str("loader_version"), now.loaderVersion);
    out.version.insert(str("portal_live"), liveMark(out.live));
    out.version.insert(str("portal_live_items"), out.live);
    return out;
}

void withLive(QObject* ctx, const ModrinthShared::Attachment& here, const QJsonObject& version, const Laid& then)
{
    using PortalAccount::Service;
    static const QRegularExpression word(QStringLiteral("^[A-Za-z0-9_-]{16,64}$"));
    if (!version.value(str("ready")).toBool(true) || !word.match(here.crew).hasMatch())
        return then(version, {});
    if (!Service::available() || !Service::get()->signedIn())
        return lay(ctx, here, version, here.live, then);
    // The first of the two counts: the answer, or the end of the patience for it.
    auto open = std::make_shared<bool>(true);
    const auto answered = [open, ctx, here, version, then](const QJsonArray& live) {
        if (std::exchange(*open, false))
            lay(ctx, here, version, live, then);
    };
    Service::get()->call(ctx, "GET", str("/packs/") + here.crew + str("/live"), {}, [answered, here](const PortalAccount::Reply& reply) {
        // The owner ended the list, or somebody blocked somebody: nothing of it counts any more.
        if (reply.status == 404)
            return answered({});
        const bool ours = reply.ok && reply.body.value(str("share")).toString() == here.id;
        answered(ours ? reply.body.value(str("items")).toArray() : here.live);
    });
    QTimer::singleShot(kPatience, ctx, [answered, here] { answered(here.live); });
}

}  // namespace PortalSocial
