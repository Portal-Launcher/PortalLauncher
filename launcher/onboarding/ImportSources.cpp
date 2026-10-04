// SPDX-License-Identifier: GPL-3.0-only
#include "ImportSources.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace Onboarding {

using LauncherImport::Source;

namespace {

// The order launchers are listed in: the ones people leave most often first.
const QStringList kOrder = { "prism",       "multimc", "polymc",   "modrinth", "curseforge",
                             "mojang",      "gdlauncher", "atlauncher", "xmcl",   "technic" };

bool sameOrInside(const QString& path, const QString& folder)
{
    const QString a = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const QString b = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
    if (b.isEmpty())
        return false;
    return a.compare(b, Qt::CaseInsensitive) == 0 || a.startsWith(b + QLatin1Char('/'), Qt::CaseInsensitive);
}

QString commonFolder(const QStringList& paths)
{
    if (paths.isEmpty())
        return {};
    QStringList common = QDir::cleanPath(paths.first()).split('/');
    for (const QString& path : paths) {
        const QStringList parts = QDir::cleanPath(path).split('/');
        int n = 0;
        while (n < common.size() && n < parts.size() && common[n].compare(parts[n], Qt::CaseInsensitive) == 0)
            n++;
        common = common.mid(0, n);
    }
    return QDir::toNativeSeparators(common.join('/'));
}

}  // namespace

QString groupIdFor(Source source)
{
    switch (source) {
        case Source::Vanilla:
            return QStringLiteral("mojang");
        case Source::CurseForge:
            return QStringLiteral("curseforge");
        case Source::ModrinthApp:
            return QStringLiteral("modrinth");
        case Source::MultiMC:
            return QStringLiteral("multimc");
        case Source::PolyMC:
            return QStringLiteral("polymc");
        case Source::Prism:
            return QStringLiteral("prism");
        case Source::GDLauncher:
        case Source::GDLauncherLegacy:
            return QStringLiteral("gdlauncher");
        case Source::ATLauncher:
            return QStringLiteral("atlauncher");
        case Source::XMCL:
            return QStringLiteral("xmcl");
        case Source::Technic:
            return QStringLiteral("technic");
    }
    return QStringLiteral("other");
}

QString groupNameFor(Source source)
{
    if (source == Source::GDLauncherLegacy)
        return LauncherImport::sourceName(Source::GDLauncher);
    return LauncherImport::sourceName(source);
}

QString loaderLabel(const QString& loaderUid)
{
    if (loaderUid.isEmpty())
        return QStringLiteral("Vanilla");
    if (loaderUid == QLatin1String("net.fabricmc.fabric-loader"))
        return QStringLiteral("Fabric");
    if (loaderUid == QLatin1String("net.neoforged"))
        return QStringLiteral("NeoForge");
    if (loaderUid == QLatin1String("net.minecraftforge"))
        return QStringLiteral("Forge");
    if (loaderUid == QLatin1String("org.quiltmc.quilt-loader"))
        return QStringLiteral("Quilt");
    if (loaderUid == QLatin1String("com.mumfrey.liteloader"))
        return QStringLiteral("LiteLoader");
    return loaderUid.section('.', -1);
}

QList<ImportGroup> groupFound(const QList<LauncherImport::FoundInstance>& found)
{
    QList<ImportGroup> groups;
    for (const auto& inst : found) {
        const QString id = groupIdFor(inst.source);
        auto it = std::find_if(groups.begin(), groups.end(), [&id](const ImportGroup& g) { return g.id == id; });
        if (it == groups.end()) {
            groups.append(ImportGroup{ id, groupNameFor(inst.source), {}, {} });
            it = std::prev(groups.end());
        }
        ImportCandidate candidate;
        candidate.found = inst;
        candidate.loader = loaderLabel(inst.loaderUid);
        it->instances.append(candidate);
    }
    for (ImportGroup& group : groups) {
        std::sort(group.instances.begin(), group.instances.end(),
                  [](const ImportCandidate& a, const ImportCandidate& b) { return a.found.name.compare(b.found.name, Qt::CaseInsensitive) < 0; });
        QStringList parents;
        for (const ImportCandidate& c : std::as_const(group.instances))
            parents << QFileInfo(c.found.location()).absolutePath();
        group.folder = commonFolder(parents);
    }
    std::sort(groups.begin(), groups.end(), [](const ImportGroup& a, const ImportGroup& b) {
        const qsizetype x = kOrder.indexOf(a.id);
        const qsizetype y = kOrder.indexOf(b.id);
        return (x < 0 ? kOrder.size() : x) < (y < 0 ? kOrder.size() : y);
    });
    return groups;
}

QList<LauncherImport::FoundInstance> withoutInside(const QList<LauncherImport::FoundInstance>& found, const QStringList& folders)
{
    QList<LauncherImport::FoundInstance> out;
    for (const auto& inst : found) {
        const bool own = std::any_of(folders.begin(), folders.end(), [&inst](const QString& folder) { return sameOrInside(inst.location(), folder); });
        if (!own)
            out.append(inst);
    }
    return out;
}

QStringList launchersLookedFor()
{
    QStringList names;
    for (Source source : { Source::Prism, Source::MultiMC, Source::PolyMC, Source::ModrinthApp, Source::CurseForge, Source::Vanilla,
                           Source::GDLauncher, Source::ATLauncher, Source::XMCL, Source::Technic }) {
        names << groupNameFor(source);
    }
    return names;
}

QStringList launchersNotFound(const QList<ImportGroup>& groups)
{
    QStringList found;
    for (const ImportGroup& group : groups)
        found << group.name;
    QStringList out;
    for (const QString& name : launchersLookedFor()) {
        if (!found.contains(name))
            out << name;
    }
    return out;
}

}  // namespace Onboarding
