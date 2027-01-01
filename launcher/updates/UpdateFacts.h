// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

#include "discover/DiscoverMatch.h"

// What the launcher needs to know to say which mods have a newer version: the
// requests to send (few, and batched), what the answers mean, how long to wait
// after a service says no, and what taking a set of updates would bring along.
// Plain values in and out: nothing here touches the network or the disk.
namespace Updates {

// One installed file, as the check needs it.
struct Have {
    QString key;  // Discovery's project key: a Modrinth id, or "cf:" and a CurseForge id
    QString versionId;
    QString versionNumber;
    QString fileName;  // without .disabled
    QString hash;
    QString hashFormat;  // sha1 or sha512
    QString type = QStringLiteral("mod");
    QString title;
    QString slug;
    // "pack" for a file the instance's modpack brought, "added" for one put in later, else "".
    QString origin;
    bool disabled = false;
};

// One build of a project, as much of it as updating needs.
struct Build {
    struct Need {
        QString key;
        QString versionId;  // a build of exactly this version, when the site says so
        QString kind;       // required, optional, incompatible, embedded
    };

    QString key;
    QString id;
    QString number;
    QString channel = QStringLiteral("release");
    // "listed" unless the author took it down (Modrinth's archived, unlisted, draft; CurseForge's unavailable).
    QString status = QStringLiteral("listed");
    qint64 published = 0;
    qint64 size = 0;
    QString fileName;
    // Empty when the site does not let launchers download it: it is fetched in a browser.
    QString url;
    QString hash;
    QString hashType;
    QStringList gameVersions;
    QStringList loaders;
    QList<Need> needs;
    QString changelog;
    bool changelogHtml = false;
    // The site's own answer, kept for the installer and the cache.
    QJsonObject raw;
    QString site;  // modrinth or curseforge

    bool valid() const { return !key.isEmpty() && !id.isEmpty(); }
    bool listed() const { return status == QLatin1String("listed"); }
    bool browserOnly() const { return url.isEmpty(); }
    // As `loader` needs them, see needOn; as the build says without one.
    QStringList requiredKeys(const QString& loader = {}) const;
};

Build modrinthBuild(const QJsonObject& version);
Build flameBuild(const QJsonObject& file);
// The version a CurseForge file is of, from a display name that is often its whole file name.
QString flameVersionNumber(const QString& displayName, const QStringList& gameVersions);

// The loaders whose builds an instance on `loader` runs, its own first: Fabric's too on Quilt, and Forge's too on NeoForge
// for Minecraft 1.20.1, which was still Forge under another name then. Empty for an instance with none.
QStringList loadersThatRun(const QString& loader, const QString& mcVersion);

// The projects that do for a build which needs the project `key` on this loader, the one it would rather have first. On
// Quilt a few Fabric libraries have a twin that takes their place, and either of the two is enough; not every version of
// the game has the twin. Fabric runs its own only.
QStringList needsOn(const QString& key, const QString& loader);
// Whether the build needs any of `either`, as needsOn gives them.
bool needsOneOf(const Build& build, const QStringList& either);
// The one of them that counts: one there is in `there`, else the first.
QString needOn(const QString& key, const QString& loader, const QSet<QString>& there = {});

// The build of a needed library to take out of what its site has for the instance's game: the one asked for by id, else
// the newest release, else the newest of the channels a person accepts, else the newest there is, since the mod does not
// start without it. One that does not say which loader it is for only comes after all that do. Not valid when none is for
// one of these loaders.
Build buildForNeed(const QList<Build>& builds, const QString& versionId, const QStringList& loaders, const QStringList& channels);

// Whether a build is for this version of the game. One that does not say is taken to be.
bool fitsGame(const Build& build, const QString& mcVersion);

// The builds of a project worth a place in a list to pick from: the ones that fit the game, newest first, then the
// newest of the others, `most` in all. The installed one is always among them.
QList<Build> versionsToShow(QList<Build> builds, const QString& mcVersion, const QString& installedId, qsizetype most = 80);

// Where a person gets a build's file by hand. `type` is what kind of content it is, or empty with `folder` the folder it
// lies in, for a run written down before the kind was. Without a `slug` it is the project's own page.
QString filePage(const Build& build, const QString& type, const QString& folder, const QString& slug);

// The release channels a person accepts, from the launcher's ModUpdateReleaseTypes
// setting (a JSON list; empty means every kind).
QStringList channelsFrom(const QString& setting);
bool accepts(const QStringList& channels, const QString& channel);

// One request to one of the sites.
struct Ask {
    QString site;  // modrinth or curseforge
    QString kind;  // current, newest, mods, files
    QString path;  // after the site's base address
    QByteArray body;
    int size = 0;  // how many things it asks about
};

// The most a single request asks about. Both sites take more; fewer is kinder
// and a failure loses less.
constexpr int kBatch = 100;

// Modrinth: per batch of hashes, what the installed files are and the newest
// build of each that fits. Both by hash, two requests a batch.
QList<Ask> modrinthAsks(const QList<Have>& haves, const Discovery::Target& target, const QStringList& channels, int batch = kBatch);
// CurseForge: the projects (whose newest files per game version say whether there is
// anything newer), then the files themselves, installed and newest, in one go.
QList<Ask> flameModAsks(const QList<Have>& haves, int batch = kBatch);
QList<Ask> flameFileAsks(const QStringList& fileIds, int batch = kBatch);

// Modrinth's answers to the asks above: hash -> build.
QHash<QString, Build> parseModrinthByHash(const QByteArray& body);
// Modrinth's list of a project's versions.
QList<Build> parseModrinthVersions(const QByteArray& body);
// The files whose project is known although Modrinth does not know their hash: a jar that was repacked or damaged. The asks above
// say nothing about them, which is not the same as there being no build.
QList<Have> unknownByHash(const QList<Have>& haves, const QHash<QString, Build>& currentByHash);
// The newest of a project's builds that fits and is accepted, as the site would pick it. Not valid when there is none.
Build newestThatFits(const QList<Build>& builds, const QString& type, const Discovery::Target& target, const QStringList& channels);
// CurseForge's /mods answer: project key -> the newest file id that fits and is accepted.
QHash<QString, QString> flameNewest(const QByteArray& body, const Discovery::Target& target, const QStringList& channels);
QList<Build> parseFlameFiles(const QByteArray& body);

struct Offer {
    Have have;
    Build to;
    // The build installed now, when the site still lists it.
    Build from;
    bool fromKnown = false;
};

struct Found {
    QHash<QString, Offer> offers;
    // What each installed file is, by project: the needs of what is there now come from it.
    QHash<QString, Build> current;
    // Projects whose newer build was taken down by its author.
    QStringList withdrawn;
    // Installed files no site knew.
    QStringList unknown;
};

// Puts the answers together. `currentByKey` and `newestByKey` are what the sites said
// about each installed project.
Found settle(const QList<Have>& haves,
             const QHash<QString, Build>& currentByKey,
             const QHash<QString, Build>& newestByKey,
             const QStringList& channels,
             const Discovery::Target& target);

// Waiting before asking again after a service said no. Each failure in a row
// doubles the wait, up to a cap; one success forgets them all.
class Backoff {
   public:
    // `problem` is Discovery's word: offline, rateLimited, server, notFound or failed.
    void failed(const QString& problem, int retryAfterSeconds, qint64 now);
    void succeeded();
    bool waiting(qint64 now) const { return now < m_until; }
    qint64 until() const { return m_until; }
    int strikes() const { return m_strikes; }
    QString problem() const { return m_problem; }

    static qint64 waitFor(const QString& problem, int retryAfterSeconds, int strikes);

   private:
    qint64 m_until = 0;
    int m_strikes = 0;
    QString m_problem;
};

// The same files on the same game asking for the same channels: the last answer stands
// for as long as `fresh` allows.
QString fingerprint(const QList<Have>& haves, const Discovery::Target& target, const QStringList& channels);

// Whether an answer from `checkedAt` stands. `hours` is how often a person wants to be told of updates; with 0 it is only
// when Portal starts (`startedAt`, or 0 when that is switched off too and they only ask themselves).
bool stillFresh(qint64 checkedAt, qint64 now, int hours, qint64 startedAt);

struct Saved {
    QString fingerprint;
    qint64 checkedAt = 0;
    Found found;
};
QByteArray writeSaved(const Saved& saved);
bool readSaved(const QByteArray& bytes, Saved* out);

// A person's choices about updates that are not pins: why a mod is held, and versions to skip.
struct Choices {
    struct Reason {
        QString text;
        qint64 when = 0;
    };
    QHash<QString, Reason> reasons;  // pin key -> why it is held
    QHash<QString, QString> skips;   // pin key -> the version id passed over
    // A version that was taken back after a crash. It is among the skips too; this says why, and stays when a newer
    // one is out.
    struct Crash {
        QString versionId;
        QString version;
        qint64 when = 0;
        // How many were taken back at once: with more than one, nobody knows which of them it was.
        int of = 1;
        bool operator==(const Crash&) const = default;
    };
    QHash<QString, Crash> crashes;  // pin key -> the last version that went out after a crash
    static Choices parse(const QByteArray& json);
    QByteArray write() const;
};

// A version that left when somebody went back to an older one.
struct WentOut {
    QString key;
    QString versionId;
    QString version;
    QString fileName;
    // When it came, 0 when nobody knows.
    qint64 came = 0;
};
// Leaves those versions out from now on, because the game crashed with them. The mod the crash names is the only one
// that is marked when it is among them. What came after the crash had no part in it. Says how many were marked.
int leaveOutAfterCrash(Choices& choices, const QList<WentOut>& out, const QString& culprit, qint64 crashed);

// Pins and choices are kept by site and project ("modrinth:AANobbMI").
QString pinKey(const QString& key);

// Two version names the way a row says them. What both carry and says nothing (the mod's own name,
// a loader, a game version) is left out, so "Bakery - 2.1.11 - NEOFORGE - 1.21.1" against
// "Bakery - 2.1.12 - NEOFORGE - 1.21.1" reads 2.1.11 and 2.1.12. Both come back whole when
// leaving those out would leave nothing, or nothing different. `games` are the game versions the builds are for: a
// yearly one ("26.1") reads like any mod's own version, so without an "mc" in front only these are left out.
struct Told {
    QString from;
    QString to;
};
Told tellApart(const QString& from, const QString& to, const QString& title, const QStringList& games = {});
// One version name said the same way, for a list where it stands alone: "create-1.21.1-6.0.6" of Create reads
// 6.0.6, "v2.1.11+mc1.21.1-neoforge" reads v2.1.11. Whole when nothing would be left.
QString shownVersion(const QString& name, const QString& title, const QStringList& games = {});
// The name a site gives the newer build: CurseForge's display name, Modrinth's version number.
QString shownName(const Build& build);
// An offer's two versions, told apart.
Told told(const Offer& offer);

// How the offers of one instance are counted. Every place that shows a number of
// waiting updates reads it from here, so they cannot disagree.
struct Tally {
    // The updates that count: not held, not skipped, not set by the instance's modpack.
    QStringList counted;
    int held = 0;
    int skipped = 0;
    int packSet = 0;
    // What a row of the instance's lists says is newer: held ones included (they say what
    // they are held from), skipped and pack-set ones left out.
    QHash<QString, QString> rowVersions;
};
// The offers whose mod is in the instance as the build they were made against, each with the file as it is now. A mod that
// was removed keeps its offer, for when it is put back, and is not counted, shown or taken until then.
QHash<QString, Offer> offersHere(const QHash<QString, Offer>& offers, const QList<Have>& haves);
Tally tally(const QHash<QString, Offer>& offers, const std::function<bool(const QString& pinKey)>& pinned, const Choices& choices, bool packManaged);

// What taking some of the offered updates would do.
struct Risk {
    QString kind;  // pack, needsOld, needsMissing, needsOff, browser, channel, game, loader, withdrawn
    QString text;
    QString by;    // the project the risk comes from, when it is another one
};

struct PlanRow {
    QString key;
    QString title;
    QString from;
    QString to;
    QString channel;
    qint64 published = 0;
    qint64 size = 0;
    QString changelog;
    bool changelogHtml = false;
    QStringList adds;   // projects the new build needs that are not here
    QStringList drops;  // projects only the old build needed
    QList<Risk> risks;
    bool browserOnly = false;
};

struct Plan {
    QList<PlanRow> rows;
    QStringList adds;   // all of them, once
    QStringList drops;  // all of them, once
    qint64 size = 0;
    int risky = 0;
    int browser = 0;
};

struct PlanInput {
    QList<Have> haves;
    QHash<QString, Offer> offers;
    QHash<QString, Build> current;
    QStringList chosen;
    // An instance made from a modpack: its files' versions are the pack's.
    bool packManaged = false;
    Discovery::Target target;
    // False when somebody wants to install what a mod needs themselves.
    bool bringsNeeds = true;
    std::function<QString(const QString& key)> titleOf;
};

Plan plan(const PlanInput& input);

}  // namespace Updates
