// SPDX-License-Identifier: GPL-3.0-only
#include "MovePlan.h"

#include <QVersionNumber>

#include <algorithm>
#include <functional>
#include <utility>

#include "discover/DiscoverQuery.h"
#include "modplatform/ModIndex.h"
#include "updates/KnownFiles.h"
#include "updates/TakeSteps.h"

namespace MoveVersion {

namespace {

using Updates::Build;
using Updates::Have;

bool isMod(const Have& have)
{
    return have.type == QLatin1String("mod");
}

bool sameFile(const Have& have, const Build& build)
{
    return build.id == have.versionId || (!build.hash.isEmpty() && build.hash.compare(have.hash, Qt::CaseInsensitive) == 0) || build.fileName == have.fileName;
}

// Fabric API and the like, which a file for several loaders names for all of them. On Forge and NeoForge there is none and nothing
// asks for it.
bool onlyOnFabric(const QString& key, const QString& loader)
{
    if (loader == QLatin1String("fabric") || loader == QLatin1String("quilt"))
        return false;
    const QString raw = Discovery::rawIdOfKey(key);
    const auto provider = Discovery::sourceOfKey(key) == QLatin1String("curseforge") ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH;
    return std::ranges::any_of(ModPlatform::getOverrideDeps(), [&](const ModPlatform::OverrideDep& one) { return one.provider == provider && (one.fabric == raw || one.quilt == raw); });
}

// The line a release is of: 1.21 for 1.21.4, and 26.1 for 26.1.2.
QString lineOf(const QString& id)
{
    return id.section(QLatin1Char('.'), 0, 1);
}

}  // namespace

Plan work(const Facts& facts)
{
    Plan out;
    const QString& loader = facts.target.loader;
    QSet<QString> here;
    QSet<QString> taken;  // projects with a file that is on
    for (const Have& have : facts.haves)
        here.insert(have.key);

    for (const Have& have : facts.haves) {
        Item item;
        item.have = have;
        const Build newest = facts.newest.value(have.key);
        const Build current = facts.current.value(have.key);
        if (isMod(have) && facts.target.isVanilla()) {
            // Without a loader none of them is read.
            item.state = State::None;
        } else if (Updates::KnownFiles::stranger(have.key)) {
            item.state = State::Unknown;
        } else if (current.valid() && Discovery::versionFits(have.type, current.gameVersions, current.loaders, facts.target)) {
            item.state = State::Fits;
        } else if (newest.valid() && sameFile(have, newest)) {
            item.state = State::Fits;
        } else if (newest.valid()) {
            item.state = State::Ready;
            item.build = newest;
            item.note = facts.notes.value(have.key);
        } else {
            item.state = State::None;
        }
        // The same mod twice, one of them off: an older one that was kept. Only one of them can have the new file.
        if (item.state == State::Ready && have.disabled && std::any_of(facts.haves.cbegin(), facts.haves.cend(), [&have](const Have& other) { return other.key == have.key && !other.disabled; }))
            item.state = State::None;
        if (item.state == State::Ready && taken.contains(have.key))
            item.state = State::None;
        if (item.state == State::Ready)
            taken.insert(have.key);

        if (item.state == State::Ready && item.build.browserOnly() && !facts.byHandHere.contains(item.build.id)) {
            item.why = QStringLiteral("hand");
            item.page = Updates::filePage(item.build, have.type, {}, have.slug);
        } else if (item.state == State::Ready && facts.clashes.contains(have.key)) {
            item.why = QStringLiteral("clash");
            item.note = facts.clashes.value(have.key);
        } else if (item.state == State::None) {
            item.why = QStringLiteral("none");
        }
        // A pack of pictures made for another version is only an untidy look, and the game asks before it takes one. Only what
        // would keep it from starting is switched off.
        item.goesOff = !have.disabled && !item.why.isEmpty() && isMod(have);
        if (!isMod(have) && item.why == QLatin1String("hand"))
            item.build = Build();
        out.items.append(item);
    }

    const auto itemOf = [&out](const QString& key) -> Item* {
        Item* found = nullptr;
        for (Item& item : out.items) {
            if (item.have.key == key && (!found || found->have.disabled))
                found = &item;
        }
        return found;
    };
    const auto titleOf = [&](const QString& key) {
        const Item* item = itemOf(key);
        return item ? item->have.title : facts.names.value(key).title;
    };
    const auto available = [&facts](const QString& key) {
        const Build build = facts.needed.value(key);
        return build.valid() && (!build.browserOnly() || facts.byHandHere.contains(build.id)) && !facts.clashes.contains(key);
    };
    // What this build waits for and will not get: the project, or nothing. `before` is the build that is there now.
    std::function<QString(const Build&, const Build&, QSet<QString>&)> missing = [&](const Build& build, const Build& before, QSet<QString>& asked) -> QString {
        const QStringList already = before.requiredKeys(loader);
        for (const QString& wanted : build.requiredKeys(loader)) {
            const QString key = Updates::needOn(wanted, loader, here);
            if (asked.contains(key))
                continue;
            if (const Item* item = itemOf(key)) {
                if (item->goesOff)
                    return key;
                continue;
            }
            // It did without it until now: it is there from the other site, or the page asks for more than the mod does.
            if (already.contains(wanted) || already.contains(key))
                continue;
            if (!available(key)) {
                if (onlyOnFabric(key, loader))
                    continue;
                return key;
            }
            asked.insert(key);
            if (const QString deeper = missing(facts.needed.value(key), {}, asked); !deeper.isEmpty())
                return deeper;
        }
        return {};
    };
    for (bool again = true; again;) {
        again = false;
        for (Item& item : out.items) {
            if (!item.mod() || item.goesOff || item.have.disabled || (item.state != State::Ready && item.state != State::Fits))
                continue;
            const Build before = facts.current.value(item.have.key);
            QSet<QString> asked;
            const QString lacks = missing(item.state == State::Ready ? item.build : before, before, asked);
            if (lacks.isEmpty())
                continue;
            item.goesOff = true;
            item.why = QStringLiteral("needs");
            item.because = titleOf(lacks);
            again = true;
        }
    }

    // Only for mods that will run is anything brought along.
    std::function<void(const Build&, const Build&, const QString&)> bring = [&](const Build& build, const Build& before, const QString& title) {
        const QStringList already = before.requiredKeys(loader);
        for (const QString& wanted : build.requiredKeys(loader)) {
            const QString key = Updates::needOn(wanted, loader, here);
            if (here.contains(key) || already.contains(wanted) || already.contains(key) || !available(key))
                continue;
            const auto there = std::find_if(out.extras.begin(), out.extras.end(), [&key](const Extra& extra) { return extra.build.key == key; });
            if (there != out.extras.end()) {
                if (!there->by.contains(title))
                    there->by.append(title);
                continue;
            }
            Extra extra;
            extra.build = facts.needed.value(key);
            const Facts::Name name = facts.names.value(key);
            extra.title = name.title.isEmpty() ? Updates::KnownFiles::plainTitle(extra.build.fileName) : name.title;
            extra.slug = name.slug;
            extra.by = QStringList{ title };
            out.extras.append(extra);
            bring(extra.build, {}, extra.title);
        }
    };
    for (const Item& item : std::as_const(out.items)) {
        if (item.mod() && item.replaced() && !item.have.disabled)
            bring(item.build, facts.current.value(item.have.key), item.have.title);
    }

    for (const Item& item : std::as_const(out.items)) {
        if (item.replaced())
            out.bytes += item.build.size;
        if (!item.mod() || item.have.disabled)
            continue;
        out.off += item.goesOff ? 1 : 0;
        if (item.state == State::Unknown) {
            out.unknown++;
            continue;
        }
        out.known++;
        out.running += item.goesOff ? 0 : 1;
    }
    for (const Extra& extra : std::as_const(out.extras))
        out.bytes += extra.build.size;
    return out;
}

bool isNeeded(const Plan& plan, const QString& key, const QString& loader)
{
    const auto asks = [&](const Build& build) { return std::ranges::any_of(build.requiredKeys(loader), [&](const QString& wanted) { return Updates::needsOn(wanted, loader).contains(key) || wanted == key; }); };
    return std::ranges::any_of(plan.items, [&](const Item& item) { return item.replaced() && !item.have.disabled && item.have.key != key && asks(item.build); }) ||
           std::ranges::any_of(plan.extras, [&](const Extra& extra) { return extra.build.key != key && asks(extra.build); });
}

QList<Discovery::InstallStep> stepsOf(const Plan& plan, const std::function<QString(const QString& type)>& folderOf)
{
    QList<Discovery::InstallStep> out;
    for (const Item& item : plan.items) {
        if (!item.replaced() || !item.build.valid())
            continue;
        Discovery::InstallStep step = Updates::stepOf(item.build, &item.have, item.have.title, item.have.slug, folderOf(item.have.type));
        step.packOrigin = item.have.origin;
        out.append(step);
    }
    for (const Extra& extra : plan.extras) {
        Discovery::InstallStep step = Updates::stepOf(extra.build, nullptr, extra.title, extra.slug, folderOf(QStringLiteral("mod")));
        step.packOrigin = QStringLiteral("added");
        out.append(step);
    }
    return out;
}

QString listedName(const QString& savedBy)
{
    QString out = savedBy.trimmed();
    out.replace(QLatin1String(" Pre-Release "), QLatin1String("-pre"), Qt::CaseInsensitive);
    out.replace(QLatin1String(" Release Candidate "), QLatin1String("-rc"), Qt::CaseInsensitive);
    return out;
}

bool newerThan(const QString& one, const QString& other, const QList<Version>& versions)
{
    const QString a = listedName(one);
    const QString b = listedName(other);
    if (a.isEmpty() || a == b)
        return false;
    const auto placeOf = [&versions](const QString& id) { return std::distance(versions.cbegin(), std::find_if(versions.cbegin(), versions.cend(), [&id](const Version& version) { return version.id == id; })); };
    const auto at = placeOf(a);
    const auto than = placeOf(b);
    if (at < versions.size() && than < versions.size())
        return at < than;
    const QVersionNumber left = QVersionNumber::fromString(a);
    const QVersionNumber right = QVersionNumber::fromString(b);
    // "24w14a" starts with a number too, and that one says nothing.
    if (left.segmentCount() < 2 || right.segmentCount() < 2)
        return true;
    return left > right;
}

QStringList worthAsking(const QList<Version>& versions, const QString& now, qsizetype newer, qsizetype older)
{
    QStringList after;
    QStringList before;
    bool passed = false;
    for (const Version& version : versions) {
        if (version.id == now) {
            passed = true;
            continue;
        }
        if (version.kind == QLatin1String("release"))
            (passed ? before : after).append(version.id);
    }
    if (!passed)
        return after.mid(0, newer);
    const auto trim = [](const QStringList& all, qsizetype most) {
        if (all.size() <= most)
            return all;
        // The last of each line first, since that is where the mods are; then the newest of the others.
        QStringList picked;
        QSet<QString> lines;
        for (const QString& id : all) {
            if (picked.size() < most && !lines.contains(lineOf(id))) {
                lines.insert(lineOf(id));
                picked.append(id);
            }
        }
        for (const QString& id : all) {
            if (picked.size() < most && !picked.contains(id))
                picked.append(id);
        }
        QStringList out;
        for (const QString& id : all) {
            if (picked.contains(id))
                out.append(id);
        }
        return out;
    };
    return trim(after, newer) + trim(before, older);
}

}  // namespace MoveVersion
