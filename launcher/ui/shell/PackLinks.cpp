// SPDX-License-Identifier: GPL-3.0-only
#include "PackLinks.h"

#include <QDateTime>
#include <QDir>
#include <QFutureWatcher>
#include <QSet>
#include <QTimer>
#include <QtConcurrent>

#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "NoticesBackend.h"
#include "OnboardingImport.h"
#include "ShellLibrary.h"
#include "ShellStore.h"
#include "ShellWindow.h"
#include "UpdatesBackend.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/PackRecord.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

const QString kLooked = QStringLiteral("packLinksLooked");
const QString kNotice = QStringLiteral("packs.connect");
const QString kLeave = QStringLiteral("packs.leave");

// The mods by file name, a switched off one under its own.
QSet<QString> modsIn(const QString& folder)
{
    QSet<QString> names;
    for (QString name : QDir(folder).entryList({ QStringLiteral("*.jar"), QStringLiteral("*.jar.disabled") }, QDir::Files)) {
        if (name.endsWith(QLatin1String(".disabled")))
            name.chop(9);
        names.insert(name.toLower());
    }
    return names;
}

// A few may have been added, updated or taken out since. More than that, and it may be another version of the pack.
bool sameMods(const QSet<QString>& theirs, const QSet<QString>& ours)
{
    if (theirs.isEmpty())
        return false;
    qsizetype here = 0;
    for (const QString& name : theirs)
        here += ours.contains(name) ? 1 : 0;
    return here * 10 >= theirs.size() * 9;
}

}  // namespace

QHash<QString, LauncherImport::FoundInstance> PackLinks::match(const QList<Mine>& mine, const QList<LauncherImport::FoundInstance>& found)
{
    QHash<QString, LauncherImport::FoundInstance> links;
    for (const Mine& one : mine) {
        QList<LauncherImport::FoundInstance> fits;
        for (const auto& other : found) {
            if (other.hasPack() && !other.isMultiMCFormat() && other.mcVersion == one.mcVersion && other.name.compare(one.name, Qt::CaseInsensitive) == 0)
                fits.append(other);
        }
        if (fits.isEmpty())
            continue;
        const QSet<QString> ours = modsIn(one.modsFolder);
        fits.removeIf([&ours](const LauncherImport::FoundInstance& other) { return !sameMods(modsIn(FS::PathCombine(other.gameDir, "mods")), ours); });
        if (fits.size() == 1)
            links.insert(one.id, fits.first());
    }
    return links;
}

void PackLinks::startFor(Window* window)
{
    if (!window)
        return;
    // News and nothing more: long after the start has been paid for.
    QTimer::singleShot(75 * 1000, window, [window] {
        auto* links = new PackLinks(window);
        if (!window->library()->store()->value(kLooked).toBool())
            links->look(false);
    });
}

PackLinks::PackLinks(Window* window) : QObject(window), m_library(window->library())
{
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, [this](const QString& action, const QString&) {
        if (action != kNotice && action != kLeave)
            return;
        NoticeCentre::settle(kNotice);
        if (action == kLeave)
            return;
        // The notice outlives a restart, what was found does not.
        if (m_links.isEmpty())
            look(true);
        else
            connectAll(std::exchange(m_links, {}));
    });
}

void PackLinks::look(bool connectThem)
{
    if (m_looking)
        return;
    QList<Mine> mine;
    for (const InstanceItem* item : m_library->instances()) {
        const auto* instance = item->instance();
        if (instance && !instance->isManagedPack())
            mine.append({ item->instanceId(), item->name(), item->mcVersion(), FS::PathCombine(instance->gameRoot(), "mods") });
    }
    if (mine.isEmpty()) {
        m_library->store()->setValue(kLooked, true);
        return;
    }
    m_looking = true;
    const QStringList extras = APPLICATION->settings()->get("ImportLauncherPaths").toString().split(QLatin1Char(';'), Qt::SkipEmptyParts);
    // A scripted run looks only where it is told to, as the import does.
    const QStringList only = OnboardingImport::overrideRoots();
    const bool scripted = OnboardingImport::scriptedScan();
    auto* watcher = new QFutureWatcher<QHash<QString, LauncherImport::FoundInstance>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, connectThem] {
        const auto links = watcher->result();
        watcher->deleteLater();
        m_looking = false;
        m_library->store()->setValue(kLooked, true);
        if (connectThem)
            connectAll(links);
        else
            offer(links);
    });
    watcher->setFuture(QtConcurrent::run([mine, extras, only, scripted] {
        QList<LauncherImport::FoundInstance> found;
        if (!scripted)
            found = LauncherImport::scanDefaultLocations();
        for (const QString& path : extras + only) {
            for (const auto& one : LauncherImport::scanPath(path))
                LauncherImport::addUnique(found, one);
        }
        return match(mine, found);
    }));
}

void PackLinks::offer(const QHash<QString, LauncherImport::FoundInstance>& links)
{
    if (links.isEmpty())
        return;
    m_links = links;
    QStringList names;
    QStringList launchers;
    for (const auto& one : links) {
        names.append(one.name);
        if (!launchers.contains(one.launcherName()))
            launchers.append(one.launcherName());
    }
    names.sort(Qt::CaseInsensitive);
    launchers.sort(Qt::CaseInsensitive);
    Notices::Notice notice;
    notice.key = kNotice;
    notice.stamp = names.join(QLatin1Char('|'));
    notice.act = Notices::Act::Update;
    notice.weight = Notices::Weight::Soon;
    notice.icon = QStringLiteral("package");
    notice.title = names.size() == 1 ? tr("%1 can get its updates here").arg(names.first()) : tr("%Ln of your packs can get their updates here", "", static_cast<int>(names.size()));
    notice.detail = names.size() == 1 ? tr("You brought it over from %1. Connect it, and Portal tells you when the pack has a new version.").arg(launchers.join(QStringLiteral(", ")))
                                      : tr("%1. Connect them, and Portal tells you when one has a new version.").arg(names.join(QStringLiteral(", ")));
    notice.button = tr("Connect");
    notice.action = kNotice;
    notice.other = tr("Not now");
    notice.otherAction = kLeave;
    NoticeCentre::tell(notice);
}

void PackLinks::connectAll(const QHash<QString, LauncherImport::FoundInstance>& links)
{
    QStringList done;
    for (auto it = links.cbegin(); it != links.cend(); ++it) {
        InstanceItem* item = m_library->itemFor(it.key());
        BaseInstance* instance = item ? item->instance() : nullptr;
        // It may have been connected or deleted while the notice waited.
        if (!instance || instance->isManagedPack())
            continue;
        const LauncherImport::FoundInstance& from = it.value();
        instance->setManagedPack(from.packType, from.packId, from.packName.isEmpty() ? from.name : from.packName, from.packVersionId, from.packVersion);
        if (!from.packManifest.isEmpty())
            PackRecord::takeManifest(from.packManifest, instance->instanceRoot());
        item->notifyChanged();
        done.append(item->name());
        if (UpdatesBackend* updates = UpdatesBackend::active())
            updates->check(it.key());
    }
    Notices::Notice said;
    said.key = QStringLiteral("packs.connected");
    said.stamp = done.join(QLatin1Char('|'));
    said.act = Notices::Act::See;
    said.weight = Notices::Weight::Quiet;
    said.icon = QStringLiteral("package");
    if (done.isEmpty()) {
        said.title = tr("Nothing was connected");
        said.detail = tr("The other launcher no longer has the same packs, so Portal cannot tell which version yours are.");
    } else {
        done.sort(Qt::CaseInsensitive);
        said.title = done.size() == 1 ? tr("%1 is connected").arg(done.first()) : tr("%Ln packs are connected", "", static_cast<int>(done.size()));
        said.detail = tr("New versions show up under Updates and on the instance itself.");
    }
    NoticeCentre::outcome(QDateTime::currentMSecsSinceEpoch(), done.isEmpty() ? QStringLiteral("info") : QStringLiteral("success"), said);
}

}  // namespace Portal
