// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceMatch.h"

#include <tuple>

namespace PortalAccount {

namespace {

// "modrinth:<project>:<version>" without the version: an update apart is still the same pack.
QString project(const QString& pack)
{
    return pack.section(QLatin1Char(':'), 0, 1);
}

// Fabric's mods run on Quilt too, and the two talk to each other.
QString family(const QString& loader)
{
    return loader == QLatin1String("quilt") ? QStringLiteral("fabric") : loader;
}

}  // namespace

Match matchInstance(const Game& wanted, const QList<Candidate>& here)
{
    Match best;
    if (!wanted.valid())
        return best;
    std::tuple<bool, bool, int, bool, qint64> bestRank{ false, false, -1, false, -1 };
    for (const Candidate& one : here) {
        // a server only lets in the very same version
        if (one.game.minecraft != wanted.minecraft)
            continue;
        Match match;
        match.id = one.id;
        const bool samePack = !wanted.pack.isEmpty() && project(one.game.pack) == project(wanted.pack);
        const bool exactPack = samePack && one.game.pack == wanted.pack;
        const bool sameLoader = family(one.game.loader) == family(wanted.loader);
        // Two instances of one name, version and loader are the same thing made by hand on two PCs.
        const bool sameName = sameLoader && wanted.pack.isEmpty() && one.game.pack.isEmpty() &&
                              one.game.name.trimmed().compare(wanted.name.trimmed(), Qt::CaseInsensitive) == 0;
        match.fit = samePack     ? Match::Fit::Pack
                    : sameLoader ? Match::Fit::Loader
                                 : Match::Fit::Version;
        // A friend without mods takes anybody of that version; one with mods only who has the same.
        match.sure = wanted.loader.isEmpty() ? one.game.loader.isEmpty() : samePack || sameName;
        const std::tuple<bool, bool, int, bool, qint64> rank{ match.sure, match.sure && one.running, static_cast<int>(match.fit), exactPack,
                                                              one.lastPlayed };
        if (rank > bestRank) {
            bestRank = rank;
            best = match;
        }
    }
    return best;
}

}  // namespace PortalAccount
