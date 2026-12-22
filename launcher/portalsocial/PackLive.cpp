// SPDX-License-Identifier: GPL-3.0-only
#include "PackLive.h"

#include <QCoreApplication>
#include <QDebug>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <utility>

#include "Application.h"
#include "PackChanges.h"
#include "meta/Index.h"
#include "meta/VersionList.h"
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
// So many pushes that broke off one after the other are looked past.
constexpr int kLookPast = 4;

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

void finish(const std::shared_ptr<Asking>& job, const QStringList& listed, const QStringList& loaders)
{
    const LaidOver out = layOver(job->version, job->live, job->known, listed, loaders);
    qDebug() << "Changes of friends in a shared pack:" << placesOf(job->live) << "of them laid over version" << job->version.value(str("version")).toInt() << ":" << liveMark(out.live);
    job->then(out.version, {});
}

// Only asked for when somebody changed the loader. A list that can't be had leaves that change out.
void askLoaders(const std::shared_ptr<Asking>& job, const QStringList& listed)
{
    static const QHash<QString, QString> uids{ { str("fabric"), str("net.fabricmc.fabric-loader") }, { str("quilt"), str("org.quiltmc.quilt-loader") }, { str("forge"), str("net.minecraftforge") }, { str("neoforge"), str("net.neoforged") } };
    const QString uid = uids.value(job->version.value(str("loader")).toString());
    const bool asked = std::any_of(job->live.cbegin(), job->live.cend(), [](const QJsonValue& one) { return one.toObject().value(str("do")).toString() == QLatin1String("loader"); });
    if (!asked || uid.isEmpty())
        return finish(job, listed, {});
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(uid);
    const auto known = [job, listed, list] {
        QStringList loaders;
        for (const Meta::Version::Ptr& version : list->versions())
            loaders.append(version->version());
        finish(job, listed, loaders);
    };
    const Task::Ptr task = list->isLoaded() ? nullptr : list->getLoadTask();
    if (!task)
        return known();
    QObject::connect(task.get(), &Task::finished, job->ctx, [task, known] { known(); }, static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
    if (!task->isRunning())
        task->start();
}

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
        askLoaders(job, listed);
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

LaidOver layOver(const QJsonObject& version, const QJsonArray& live, const QHash<QString, VersionFacts>& known, const QStringList& listed, const QStringList& loaders)
{
    const RemoteVersion remote = parseRemoteVersion(QJsonDocument(version)).value_or(RemoteVersion{});
    PackNow now = packOf(remote, known);

    LaidOver out;
    out.version = version;
    for (qsizetype from = 0; from < live.size();) {
        // What was sent together belongs together: a mod without the library that came with it would not start.
        const int set = live.at(from).toObject().value(str("n")).toInt();
        QJsonArray items;
        PackNow trial = now;
        bool right = true;
        for (; from < live.size() && live.at(from).toObject().value(str("n")).toInt() == set; ++from) {
            QJsonObject item = live.at(from).toObject();
            item.remove(str("laid"));
            const auto change = PackChange::read(item);
            const Stands stands = change ? howItStands(*change, trial) : Stands::Differs;
            bool fits = change && change->is == PackChange::Is::Live && stands != Stands::Differs && (change->until <= 0 || remote.version < change->until);
            if (fits && stands == Stands::Fits && (change->what == PackChange::Do::Add || change->what == PackChange::Do::Set)) {
                const auto facts = known.constFind(change->version);
                // The very file that was named, and nothing Modrinth took down. A pack that moved to another Minecraft
                // since does not get what was meant for the old one.
                fits = facts != known.cend() && facts->projectId == change->project && facts->sha1 == change->sha1 && listed.contains(change->project) &&
                       (change->madeFor == remote.version || runsOn(*facts, change->type, remote.gameVersion, trial.loader));
            }
            if (fits && stands == Stands::Fits && change->what == PackChange::Do::Loader)
                fits = loaders.contains(change->version);
            right = right && fits;
            // The owner's version can have it already. Then there is nothing to lay over it, and nothing against the rest.
            if (right && stands == Stands::Fits) {
                apply(*change, &trial);
                item.insert(str("laid"), true);
            }
            items.append(item);
        }
        if (right)
            now = trial;
        for (const QJsonValue& one : std::as_const(items)) {
            QJsonObject item = one.toObject();
            if (!right)
                item.remove(str("laid"));
            out.live.append(item);
        }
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

QString listOf(const QList<ListHere>& lists, const QString& share, bool owner, const QString& named)
{
    for (const ListHere& one : lists) {
        if (one.share == share && (owner ? one.mine : !named.isEmpty() && one.id == named))
            return one.id;
    }
    return {};
}

bool wouldLose(const ModrinthShared::Attachment& here, int newest)
{
    return here.appliedVersion >= 0 && newest != here.appliedVersion && !liveMark(here.live).isEmpty();
}

int versionBefore(const QJsonObject& version, int applied)
{
    const int number = version.value(str("version")).toInt();
    return !version.value(str("ready")).toBool(true) && number > 1 && number - 1 >= applied ? number - 1 : 0;
}

namespace {

// `newest` is what it was asked for, and stays the answer when none before it can be had.
void lookPast(QObject* ctx, const ModrinthShared::Attachment& here, const QJsonObject& newest, const QJsonObject& unfinished, int tries, const Laid& then, const Earlier& earlier)
{
    const int number = tries > 0 ? versionBefore(unfinished, here.appliedVersion) : 0;
    if (number <= 0)
        return then(newest, {});
    earlier(ctx, here.id, number, [ctx, here, newest, number, tries, then, earlier](const ModrinthShared::Response& res) {
        const QJsonObject before = res.json.object();
        if (!res.ok || before.value(str("version")).toInt(-1) != number)
            return then(newest, {});
        if (before.value(str("ready")).toBool(true))
            return withLive(ctx, here, before, then);
        lookPast(ctx, here, newest, before, tries - 1, then, earlier);
    });
}

}  // namespace

void withLive(QObject* ctx, const ModrinthShared::Attachment& here, const QJsonObject& version, const Laid& then, const Earlier& earlier)
{
    using PortalAccount::Service;
    static const QRegularExpression word(QStringLiteral("^[A-Za-z0-9_-]{16,64}$"));
    if (!word.match(here.crew).hasMatch())
        return then(version, {});
    if (!version.value(str("ready")).toBool(true))
        return lookPast(ctx, here, version, version, kLookPast, then, earlier ? earlier : Earlier(&ModrinthShared::getVersion));
    // Without an answer they stay over the version they are over already. A newer one of the owner's can have settled any
    // of them, so nothing is laid over that until Portal says what still counts, and it is said that this isn't known.
    const auto unanswered = [ctx, here, version, then] {
        const int newest = version.value(str("version")).toInt(-1);
        QJsonObject bare = version;
        if (wouldLose(here, newest))
            bare.insert(str("portal_unsure"), true);
        lay(ctx, here, bare, newest == here.appliedVersion ? here.live : QJsonArray(), then);
    };
    if (!Service::available() || !Service::get()->signedIn())
        return unanswered();
    // The first of the two counts: the answer, or the end of the patience for it.
    auto open = std::make_shared<bool>(true);
    const auto answered = [open, ctx, here, version, then](const QJsonArray& live) {
        if (std::exchange(*open, false))
            lay(ctx, here, version, live, then);
    };
    Service::get()->call(ctx, "GET", str("/packs/") + here.crew + str("/live"), {}, [answered, unanswered, open, here](const PortalAccount::Reply& reply) {
        const bool ours = reply.ok && reply.body.value(str("share")).toString() == here.id;
        // The owner ended the list, somebody blocked somebody, or it is another pack's: nothing of it counts any more.
        if (reply.ok || reply.status == 404)
            answered(ours ? reply.body.value(str("items")).toArray() : QJsonArray());
        else if (std::exchange(*open, false))
            unanswered();
    });
    QTimer::singleShot(kPatience, ctx, [open, unanswered] {
        if (std::exchange(*open, false))
            unanswered();
    });
}

}  // namespace PortalSocial
