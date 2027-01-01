// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "PackUpdateChecker.h"

#include <QDateTime>
#include <QDebug>
#include <QTimer>

#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "Version.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "packsource/GitHubPacks.h"

PackUpdateChecker* PackUpdateChecker::get()
{
    static PackUpdateChecker* s_instance = new PackUpdateChecker(APPLICATION);
    return s_instance;
}

PackUpdateChecker::PackUpdateChecker(QObject* parent) : QObject(parent)
{
    // The launcher tends to stay open for a long time, so re-check now and then.
    auto timer = new QTimer(this);
    timer->setInterval(6 * 60 * 60 * 1000);
    connect(timer, &QTimer::timeout, this, [] { PackUpdateChecker::checkAll(); });
    timer->start();
}

void PackUpdateChecker::checkAll()
{
    if (!APPLICATION->settings()->get("CheckPackUpdates").toBool())
        return;
    get()->enqueueAll();
}

void PackUpdateChecker::enqueueAll()
{
    auto instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        auto inst = instances->at(i);
        if (!inst->isManagedPack() || inst->getManagedPackID().isEmpty())
            continue;
        const QString type = inst->getManagedPackType();
        if (type != "modrinth" && type != "flame")
            continue;
        if (type == "flame" && !(APPLICATION->capabilities() & Application::SupportsFlame))
            continue;
        if (!m_queue.contains(inst->id()))
            m_queue.enqueue(inst->id());
    }
    pump();
}

void PackUpdateChecker::pump()
{
    // A handful of checks in parallel: 20 managed packs at one serialized
    // round-trip each was several seconds of wall-clock for no reason.
    constexpr int MAX_CONCURRENT_CHECKS = 4;
    while (m_jobs.size() < MAX_CONCURRENT_CHECKS && !m_queue.isEmpty())
        startOne(m_queue.dequeue());
}

void PackUpdateChecker::startOne(const QString& instanceId)
{
    auto inst = APPLICATION->instances()->getInstanceById(instanceId);
    if (!inst || !inst->isManagedPack())
        return;
    const QString type = inst->getManagedPackType();

    ResourceAPI::Callback<QVector<ModPlatform::IndexedVersion>> callbacks{};
    callbacks.onSucceed = [this, instanceId, type](QVector<ModPlatform::IndexedVersion>& versions) {
        evaluate(instanceId, type, versions);
    };
    callbacks.onFail = [instanceId](const QString& reason, int) {
        qDebug() << "Pack update check for" << instanceId << "failed:" << reason;
    };
    callbacks.onAbort = []() {};

    ModPlatform::IndexedPack pack;
    pack.addonId = inst->getManagedPackID();

    ResourceAPI* api = type == "modrinth" ? static_cast<ResourceAPI*>(&m_modrinthApi) : static_cast<ResourceAPI*>(&m_flameApi);
    auto job = api->getProjectVersions({ .pack = std::make_shared<ModPlatform::IndexedPack>(pack),
                                         .mcVersions = {},
                                         .loaders = {},
                                         .resourceType = ModPlatform::ResourceType::Modpack,
                                         .includeChangelog = false },
                                       std::move(callbacks));
    m_jobs.append(job);
    Task* raw = job.get();
    connect(raw, &Task::finished, this, [this, raw]() {
        for (int i = 0; i < m_jobs.size(); i++) {
            if (m_jobs[i].get() == raw) {
                m_jobs.removeAt(i);
                break;
            }
        }
        pump();
    });
    job->start();
}

namespace {

QDateTime dateOf(const ModPlatform::IndexedVersion& version)
{
    QDateTime date = QDateTime::fromString(version.date, Qt::ISODateWithMs);
    if (!date.isValid())
        date = QDateTime::fromString(version.date, Qt::ISODate);
    return date;
}

// Whether the one at `a` came out after the one at `b`; without dates, the lists have the newest first.
bool cameLater(const QVector<ModPlatform::IndexedVersion>& versions, int a, int b)
{
    const QDateTime one = dateOf(versions[a]);
    const QDateTime other = dateOf(versions[b]);
    return one.isValid() && other.isValid() ? one > other : a < b;
}

// 1 for a release, 2 for a beta, 3 for an alpha. One that does not say counts as a release.
int channelOf(const ModPlatform::IndexedVersion& version)
{
    if (version.versionType.value() == ModPlatform::IndexedVersionTypeValue::Alpha)
        return 3;
    return version.versionType.value() == ModPlatform::IndexedVersionTypeValue::Beta ? 2 : 1;
}

Version newestGame(const QStringList& games)
{
    Version newest;
    for (const QString& game : games) {
        const Version one(game);
        if (newest.isEmpty() || newest < one)
            newest = one;
    }
    return newest;
}

bool sameGame(const QStringList& a, const QStringList& b)
{
    // A list that names no Minecraft gives nothing to go by.
    if (a.isEmpty() || b.isEmpty())
        return true;
    return std::any_of(a.cbegin(), a.cend(), [&b](const QString& game) { return b.contains(game); });
}

// Where the installed version is in the list, or -1.
int installedIn(const QVector<ModPlatform::IndexedVersion>& versions, const QString& type, const QString& versionId, const QString& versionName)
{
    const int count = static_cast<int>(versions.size());
    for (int i = 0; i < count && !versionId.isEmpty(); i++) {
        if (versions[i].fileId.toString() == versionId)
            return i;
    }
    if (type == "github")
        return GitHubPacks::named(versions, versionName);
    // The version id in a Modrinth pack's own index is unreliable, so its name counts too, as on the Managed Pack page.
    if (type != "modrinth" || versionName.isEmpty())
        return -1;
    for (int i = 0; i < count; i++) {
        if (versions[i].version == versionName)
            return i;
    }
    for (int i = 0; i < count; i++) {
        if (versions[i].versionNumber == versionName)
            return i;
    }
    return -1;
}

// CurseForge gives the newest fifty files and numbers them as they come in: a number below
// all of those is an older file of the pack, not one that was never on the site.
bool olderThanAll(const QVector<ModPlatform::IndexedVersion>& versions, const QString& versionId)
{
    const qint64 number = versionId.toLongLong();
    return number > 0 && std::all_of(versions.cbegin(), versions.cend(),
                                     [number](const ModPlatform::IndexedVersion& version) { return version.fileId.toLongLong() > number; });
}

}  // namespace

int PackUpdateChecker::newerVersion(const QVector<ModPlatform::IndexedVersion>& versions,
                                    const QString& type,
                                    const QString& versionId,
                                    const QString& versionName,
                                    const PackRuns& runs)
{
    const int count = static_cast<int>(versions.size());
    const int installed = installedIn(versions, type, versionId, versionName);
    int channel = 1;
    QStringList games;
    QSet<ModLoaderType> loaders;
    if (installed >= 0) {
        channel = channelOf(versions[installed]);
        games = versions[installed].mcVersion;
        loaders = versions[installed].loaders;
    } else if (type != "flame" || !olderThanAll(versions, versionId) || runs.mcVersion.isEmpty() || runs.loaders.isEmpty()) {
        // A custom or unlisted version, or an old file of an instance nothing is known of: don't guess.
        return -1;
    }
    if (games.isEmpty() && !runs.mcVersion.isEmpty())
        games.append(runs.mcVersion);
    // A version for several loaders was put on one of them.
    if (loaders.isEmpty() || loaders.intersects(runs.loaders))
        loaders = runs.loaders;
    const Version game = newestGame(games);

    int best = -1;
    bool bestSame = false;
    for (int i = 0; i < count; i++) {
        if (i == installed || channelOf(versions[i]) > channel || (installed >= 0 && !cameLater(versions, i, installed)))
            continue;
        if (!loaders.isEmpty() && !versions[i].loaders.isEmpty() && !loaders.intersects(versions[i].loaders))
            continue;
        // A release on GitHub can hold one pack for each loader, and only the file's name tells them apart.
        if (type == "github" && !GitHubPacks::follows(versions, i, installed))
            continue;
        // With the installed file out of the list, one that does not say its Minecraft is a guess too.
        if (installed < 0 && versions[i].mcVersion.isEmpty())
            continue;
        const bool same = sameGame(games, versions[i].mcVersion);
        if (!same && newestGame(versions[i].mcVersion) < game)
            continue;
        if (best < 0 || (same != bestSame ? same : cameLater(versions, i, best))) {
            best = i;
            bestSame = same;
        }
    }
    return best;
}

PackRuns PackUpdateChecker::runsOf(BaseInstance* inst)
{
    PackRuns runs;
    auto* minecraft = dynamic_cast<MinecraftInstance*>(inst);
    if (const PackProfile* profile = minecraft ? minecraft->loadedPackProfile() : nullptr) {
        runs.mcVersion = profile->getComponentVersion("net.minecraft");
        runs.loaders = profile->getModLoaders();
    }
    return runs;
}

std::optional<ModPlatform::IndexedVersion> PackUpdateChecker::findNewerVersion(BaseInstance* inst,
                                                                              const QString& type,
                                                                              const QVector<ModPlatform::IndexedVersion>& versions)
{
    if (!inst)
        return std::nullopt;
    const int newer = newerVersion(versions, type, inst->getManagedPackVersionID(), inst->getManagedPackVersionName(), runsOf(inst));
    if (newer < 0)
        return std::nullopt;
    return versions[newer];
}

void PackUpdateChecker::evaluate(const QString& instanceId, const QString& type, const QVector<ModPlatform::IndexedVersion>& versions)
{
    auto inst = APPLICATION->instances()->getInstanceById(instanceId);
    if (!inst)
        return;

    auto newer = findNewerVersion(inst, type, versions);
    if (newer) {
        qDebug() << "Pack update available for" << inst->name() << "-" << newer->version;
        inst->setUpdateAvailableVersion(newer->version);
        inst->setUpdateAvailable(true);
    } else {
        inst->setUpdateAvailableVersion(QString());
        inst->setUpdateAvailable(false);
    }
}
