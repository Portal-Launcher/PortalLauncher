// SPDX-License-Identifier: GPL-3.0-only
#include "ShellCatalog.h"

#include <QDate>
#include <QDebug>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <functional>

#include "Application.h"
#include "ShellLibrary.h"
#include "Version.h"
#include "icons/IconList.h"
#include "meta/Index.h"

namespace Portal {

namespace {

struct LoaderInfo {
    const char* name;
    const char* uid;
    // Fabric and Quilt are not tied to a game version in the metadata; what
    // limits them is whether an intermediary mapping exists for it.
    bool usesIntermediary;
};

const LoaderInfo kLoaders[] = {
    { "Fabric", "net.fabricmc.fabric-loader", true },
    { "NeoForge", "net.neoforged", false },
    { "Forge", "net.minecraftforge", false },
    { "Quilt", "org.quiltmc.quilt-loader", true },
};

const char* const kGameUid = "net.minecraft";
const char* const kIntermediaryUid = "net.fabricmc.intermediary";

QVariantMap entry(const QString& loader, const QString& version, bool available, const QString& why)
{
    return QVariantMap{ { "loader", loader }, { "version", version }, { "available", available }, { "why", why } };
}

bool requiresGame(const Meta::Version::Ptr& version, const QString& mcVersion)
{
    for (const Meta::Require& require : version->requiredSet()) {
        if (require.uid == QLatin1String(kGameUid))
            return require.equalsVersion == mcVersion;
    }
    return false;
}

// Recommended builds first, then releases over betas, then the newest.
int rank(const Meta::Version::Ptr& version)
{
    return (version->isRecommended() ? 2 : 0) + (version->type() == QLatin1String("release") ? 1 : 0);
}

QString kindOf(const QString& type)
{
    if (type == QLatin1String("release"))
        return QStringLiteral("release");
    if (type == QLatin1String("snapshot") || type == QLatin1String("experiment"))
        return QStringLiteral("snapshot");
    return QStringLiteral("old");
}

}  // namespace

Catalog::Catalog(Library* library, QObject* parent) : QObject(parent), m_library(library)
{
    // The lists the dialogs need are fetched now, so they are ready by the
    // time anyone opens one. Cached copies make this quick, and a failure only
    // shows up when something asks for the lists.
    start(false);
}

void Catalog::start(bool force)
{
    m_error.clear();
    Meta::Index* index = APPLICATION->metadataIndex();
    // The index first, then each list on its own. Going through the lists'
    // own load tasks would fetch the index once per list.
    track(index->loadTask(Net::Mode::Online, force), [this, force] {
        Meta::Index* index = APPLICATION->metadataIndex();
        track(index->get(QLatin1String(kGameUid))->loadTask(Net::Mode::Online, force), nullptr);
        for (const LoaderInfo& loader : kLoaders)
            track(index->get(QLatin1String(loader.uid))->loadTask(Net::Mode::Online, force), nullptr);
        track(index->get(QLatin1String(kIntermediaryUid))->loadTask(Net::Mode::Online, force), nullptr);
    });
}

void Catalog::track(const Task::Ptr& task, std::function<void()> then)
{
    m_tasks.append(task);
    if (m_pending++ == 0)
        emit loadingChanged();

    connect(task.get(), &Task::failed, this, [](const QString& reason) { qWarning() << "Loading the version lists failed:" << reason; });
    Task* raw = task.get();
    connect(raw, &Task::finished, this, [this, raw, then = std::move(then)] {
        // A follow-up counts as pending before this one stops, so `loading` never flickers off between them.
        if (then)
            then();
        m_tasks.removeIf([raw](const Task::Ptr& other) { return other.get() == raw; });
        rebuildVersions();
        if (--m_pending == 0) {
            if (m_versions.isEmpty())
                m_error = tr("The list of Minecraft versions could not be loaded. Check your connection and try again.");
            emit loadingChanged();
        }
    });
    if (!task->isRunning())
        task->start();
}

void Catalog::reload()
{
    if (m_pending > 0)
        return;
    start(true);
}

void Catalog::rebuildVersions()
{
    QList<Meta::Version::Ptr> all = APPLICATION->metadataIndex()->get(QLatin1String(kGameUid))->versions();
    std::stable_sort(all.begin(), all.end(), [](const Meta::Version::Ptr& a, const Meta::Version::Ptr& b) { return a->rawTime() > b->rawTime(); });

    QVariantList next;
    QHash<QString, QString> kinds;
    next.reserve(all.size());
    for (const Meta::Version::Ptr& version : all) {
        const QString kind = kindOf(version->type());
        kinds.insert(version->version(), kind);
        next.append(QVariantMap{ { "id", version->version() },
                                 { "kind", kind },
                                 { "date", version->rawTime() > 0 ? version->time().date().toString(Qt::ISODate) : QString() } });
    }
    m_kinds = kinds;
    // The same list again would reset the dialog's choice for nothing.
    if (next != m_versions) {
        m_versions = next;
        emit versionsChanged();
    }
}

Meta::Version::Ptr Catalog::newestFor(const Meta::VersionList::Ptr& list, const QString& mcVersion, bool perGameVersion) const
{
    Meta::Version::Ptr best;
    for (const Meta::Version::Ptr& version : list->versions()) {
        if (perGameVersion && !requiresGame(version, mcVersion))
            continue;
        if (!best || rank(version) > rank(best) || (rank(version) == rank(best) && version->rawTime() > best->rawTime()))
            best = version;
    }
    return best;
}

QString Catalog::loaderUid(const QString& loader)
{
    for (const LoaderInfo& info : kLoaders) {
        if (loader == QLatin1String(info.name))
            return QLatin1String(info.uid);
    }
    return {};
}

QStringList Catalog::loaders() const
{
    QStringList out{ QStringLiteral("Vanilla") };
    for (const LoaderInfo& info : kLoaders)
        out.append(QLatin1String(info.name));
    return out;
}

QVariantList Catalog::loadersFor(const QString& mcVersion) const
{
    QVariantList out;
    out.append(entry(QStringLiteral("Vanilla"), QString(), true, QString()));

    Meta::Index* index = APPLICATION->metadataIndex();
    const bool snapshot = m_kinds.value(mcVersion, QStringLiteral("release")) != QLatin1String("release");
    const Meta::VersionList::Ptr intermediary = index->get(QLatin1String(kIntermediaryUid));

    for (const LoaderInfo& info : kLoaders) {
        const QString name = QLatin1String(info.name);
        const Meta::VersionList::Ptr list = index->get(QLatin1String(info.uid));
        if (!list->isLoaded()) {
            out.append(entry(name, QString(), false, loading() ? tr("Still loading the %1 versions").arg(name) : tr("Could not load the %1 versions").arg(name)));
            continue;
        }

        Meta::Version::Ptr pick;
        QString why;
        if (info.usesIntermediary) {
            // The same cut-off the older dialog uses for these two.
            if (::Version(mcVersion) < ::Version(QStringLiteral("1.14")))
                why = tr("%1 starts at 1.14").arg(name);
            else if (intermediary->isLoaded() && !intermediary->hasVersion(mcVersion))
                why = snapshot ? tr("No %1 build for snapshots yet").arg(name) : tr("No %1 build for this version yet").arg(name);
            else
                pick = newestFor(list, mcVersion, false);
        } else {
            pick = newestFor(list, mcVersion, true);
            if (!pick) {
                if (snapshot)
                    why = tr("No %1 build for snapshots").arg(name);
                else if (name == QLatin1String("NeoForge") && ::Version(mcVersion) < ::Version(QStringLiteral("1.20.1")))
                    why = tr("NeoForge starts at 1.20.1");
                else
                    why = tr("No %1 build for this version yet").arg(name);
            }
        }
        if (pick)
            out.append(entry(name, pick->version(), true, QString()));
        else
            out.append(entry(name, QString(), false, why.isEmpty() ? tr("No %1 build for this version").arg(name) : why));
    }
    return out;
}

QStringList Catalog::loaderVersions(const QString& loader, const QString& mcVersion) const
{
    QStringList out;
    const QString uid = loaderUid(loader);
    if (uid.isEmpty())
        return out;
    const auto list = APPLICATION->metadataIndex()->get(uid);
    for (const auto& version : list->versions()) {
        if (loader == QLatin1String("Fabric") || loader == QLatin1String("Quilt") || requiresGame(version, mcVersion))
            out.append(version->version());
    }
    return out;
}

QVariantList Catalog::loaderBuilds(const QString& loader, const QString& mcVersion) const
{
    QVariantList out;
    const LoaderInfo* info = nullptr;
    for (const LoaderInfo& candidate : kLoaders) {
        if (loader == QLatin1String(candidate.name))
            info = &candidate;
    }
    if (!info)
        return out;
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(QLatin1String(info->uid));
    if (!list->isLoaded())
        return out;

    QList<Meta::Version::Ptr> fits;
    for (const Meta::Version::Ptr& version : list->versions()) {
        if (info->usesIntermediary || requiresGame(version, mcVersion))
            fits.append(version);
    }
    // The same order the dialog's own pick comes from, so the first one is that pick.
    std::stable_sort(fits.begin(), fits.end(), [](const Meta::Version::Ptr& a, const Meta::Version::Ptr& b) {
        return rank(a) != rank(b) ? rank(a) > rank(b) : a->rawTime() > b->rawTime();
    });
    const Meta::Version::Ptr pick = fits.isEmpty() ? nullptr : fits.first();
    std::stable_sort(fits.begin(), fits.end(), [&pick](const Meta::Version::Ptr& a, const Meta::Version::Ptr& b) {
        if ((a == pick) != (b == pick))
            return a == pick;
        return a->rawTime() > b->rawTime();
    });
    // A loader can have hundreds of builds; the newest are the ones anybody picks by hand.
    constexpr qsizetype most = 80;
    for (const Meta::Version::Ptr& version : fits.mid(0, most)) {
        out.append(QVariantMap{ { "version", version->version() },
                                { "recommended", version->isRecommended() },
                                { "date", version->rawTime() > 0 ? version->time().date().toString(Qt::ISODate) : QString() } });
    }
    return out;
}

QVariantList Catalog::icons() const
{
    // The icons the launcher ships with that suit an instance, in the order they are offered.
    static const QStringList names = { "grass",     "dirt",     "stone",   "planks",   "brick",    "iron",     "gold",
                                       "diamond",   "tnt",      "netherstar", "enderpearl", "creeper", "skeleton", "enderman",
                                       "chicken",   "bee",      "fox",     "steve",    "herobrine", "gear",    "magitech",
                                       "meat",      "flame",    "fabricmc", "neoforged", "quiltmc", "modrinth", "ftb_logo" };
    QVariantList out;
    for (const QString& name : names) {
        if (APPLICATION->icons()->getIconIndex(name) < 0)
            continue;
        out.append(QVariantMap{ { "key", name }, { "url", QUrl(QStringLiteral("image://icon/") + name) } });
    }
    return out;
}

QVariantList Catalog::covers() const
{
    QVariantList out;
    for (const QString& name : m_library->artNames())
        out.append(QVariantMap{ { "key", name }, { "url", m_library->artUrl(name) } });
    return out;
}

QStringList Catalog::groupIcons() const
{
    return { "folder", "users",  "package",  "flask-conical", "server",  "archive", "star", "heart", "swords", "pickaxe",
             "hammer", "wrench", "rocket",   "sparkles",      "gamepad-2", "globe",  "castle", "trees", "flame",  "snowflake",
             "skull",  "ghost",  "zap",      "music",         "book-open", "camera", "trophy", "bug" };
}

QStringList Catalog::groupColors() const
{
    return { "", "#ff4fd8", "#b46cff", "#6cb8ff", "#2fe07a", "#ffb84d", "#ff5d7c", "#8a7fa3" };
}

}  // namespace Portal
