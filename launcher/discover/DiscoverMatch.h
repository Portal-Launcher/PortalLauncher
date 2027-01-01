// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

// The decisions Discover makes about what is installed, what fits and what comes
// along with an install. Pure logic over plain values, so it can be tested without
// an instance or the network.
namespace Discovery {

// A project's key. Modrinth ids stand as they are and CurseForge ids carry a
// prefix, so the two sites can never collide in one list. A pack from GitHub is "gh:<owner>/<name>".
QString projectKey(const QString& source, const QString& id);
QString sourceOfKey(const QString& key);
QString rawIdOfKey(const QString& key);
// The site a pack is from, by what its instance calls it ("modrinth", "flame" or "github"), and the other way round.
QString sourceOfPack(const QString& packType);
QString packTypeOf(const QString& source);

// The project behind a pack as a friend's game names it, "modrinth:<project>:<version>". That comes from
// somebody else's PC and ends up in addresses, so anything that does not look like an id gives nothing.
QString packKey(const QString& said);

// One thing an instance has, as its .index folder describes it.
struct Installed {
    QString key;
    QString versionId;
    QString versionNumber;
    QString fileName;
    QString hash;
    QString hashFormat;
    QString type;
    // Switched off: it is there, and the game does not see it.
    bool off = false;
};

class InstalledSet {
   public:
    void add(const Installed& entry);
    const Installed* find(const QString& key) const;
    const Installed* findByHash(const QString& hash) const;
    QList<Installed> all() const { return m_byKey.values(); }
    int count() const { return static_cast<int>(m_byKey.size()); }
    bool contains(const QString& key) const { return m_byKey.contains(key); }

   private:
    QHash<QString, Installed> m_byKey;
    QHash<QString, QString> m_keyByHash;
};

// What an instance runs: its game version and its loader as the sites name it
// ("fabric"; empty for vanilla).
struct Target {
    QString mcVersion;
    QString loader;
    bool isVanilla() const { return loader.isEmpty(); }
};

// The loaders whose mods run on this one: Fabric's run on Quilt too, and in Minecraft 1.20.1, before the two went
// apart, Forge's run on NeoForge (the same as PackProfile::getSupportedModLoaders).
QStringList usableLoaders(const QString& loader, const QString& mcVersion);

struct Fit {
    bool ok = true;
    QString reason;
    QString detail;
};

// What something another project needs is here. One Modrinth project can be both a mod and a data pack; then it
// is what the one asking for it can use. `loaders` as the site lists them, `type` as it sorts the project.
QString kindOfNeed(const QString& type, const QStringList& loaders, const QString& askerKind, const QString& targetLoader);

// Whether a build made for these game versions and loaders runs on the target.
bool versionFits(const QString& type, const QStringList& gameVersions, const QStringList& loaders, const Target& target);

// The same of a version row, which also knows whether it is a build of that kind at all: a project that is a mod and a
// data pack at once has builds of both.
bool isOfKind(const QString& type, const QVariantMap& version);
bool rowFits(const QString& type, const QVariantMap& version, const Target& target);

// Whether a project can go into the target at all, judged from what the project
// lists as a whole (newest first). When it cannot, says why in a sentence.
Fit projectFits(const QString& type, const QStringList& gameVersions, const QStringList& loaders, const Target& target);

// From version rows (id, number, channel, gameVersions, loaders, published) the
// index of the newest build that fits the target, releases before betas and
// alphas; -1 when none fits.
int pickVersion(const QVariantList& versions, const QString& type, const Target& target);

// The same rows, newest first, and the one picked: the index of what is installed when that is the newer of the two, as a
// beta is next to the last release; otherwise the picked one. Going back to an older build is never an update. A build that
// does not run on the target, as after the instance moved to another Minecraft version, does not count.
int notOlder(const QVariantList& versions, const QString& installedId, int picked, const QString& type, const Target& target);

struct Status {
    QString state = QStringLiteral("available");  // available, installed, update, incompatible
    QString installed;
    QString latest;
    QString reason;
    QString detail;
};

// `latestId` and `latestNumber` are empty when the newest fitting build is not known yet.
Status statusFor(const Installed* have, const QString& latestId, const QString& latestNumber, const Fit& fit);

struct Require {
    QString key;
    QString title;
};

// Follows required dependencies from a project, leaving out what the instance
// already has and what an earlier step of the walk already named.
QList<Require> requiredFor(const QString& rootKey, const std::function<QList<Require>(const QString& key)>& requiresOf, const InstalledSet& have);

// Results from both sites folded into one list, without the same project twice.
struct MergeState {
    QSet<QString> seen;
    QHash<QString, int> byName;  // normalised title -> row in the output
};

// Adds one page. `sort` decides how the two sites' rows are interleaved: for
// relevance each site's own order, then lifted by how well the title answers
// `query` and how many people use the project; otherwise by the number the sort is about.
void mergeHits(QVariantList& out,
               MergeState& state,
               const QList<QVariantMap>& modrinth,
               const QList<QVariantMap>& curseforge,
               const QString& sort,
               const QString& query = QString());

// How well a title answers what was typed: 100 for the title itself, less for a
// title that starts with it or holds all of its words, 0 for none of that.
int titleMatch(const QString& title, const QString& query);

// The score a result is ranked by when the sort is relevance. `place` is where its
// own site put it, from 0.
double relevanceScore(const QVariantMap& row, const QString& query, int place);

QString normalisedName(const QString& text);

}  // namespace Discovery
