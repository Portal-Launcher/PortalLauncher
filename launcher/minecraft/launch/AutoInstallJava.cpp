// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023-2024 Trial97 <alexandru.tripon97@gmail.com>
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
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "AutoInstallJava.h"
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <memory>
#include <utility>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "Json.h"
#include "MessageLevel.h"
#include "QObjectPtr.h"
#include "SysInfo.h"
#include "java/JavaCare.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "java/JavaUtils.h"
#include "java/download/ArchiveDownloadTask.h"
#include "java/download/ManifestDownloadTask.h"
#include "meta/Index.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/VersionFile.h"
#include "net/Mode.h"
#include "portalsettings/SettingsCatalog.h"
#include "portalsettings/SettingsInherit.h"
#if defined(Q_OS_MACOS)
#include "java/download/SymlinkTask.h"
#include "tasks/SequentialTask.h"
#endif

namespace {

// Who publishes a list, for the log.
QString publisherOf(const QString& source)
{
    if (source == QLatin1String("net.minecraft.java"))
        return QStringLiteral("Mojang");
    if (source == QLatin1String("net.adoptium.java"))
        return QStringLiteral("Eclipse Temurin");
    if (source == QLatin1String("com.azul.java"))
        return QStringLiteral("Azul Zulu");
    return source;
}

}  // namespace

AutoInstallJava::AutoInstallJava(LaunchTask* parent, bool online)
    : LaunchStep(parent), m_instance(m_parent->instance()), m_supported_arch(SysInfo::getSupportedJavaArchitecture()), m_online(online) {};

void AutoInstallJava::executeTask()
{
    auto* settings = m_instance->settings();
    auto* global = APPLICATION->settings();
    const MinecraftInstance::StartJava java = m_instance->startJava();
    if (java.letGo) {
        // The steps after this one read the path from the settings. A Java check of the instance's own stays.
        const PortalSettings::InheritStore store{ [settings](const QString& id) { return settings->get(id); },
                                                  [global](const QString& id) { return global->get(id); },
                                                  [settings](const QString& id, const QVariant& value) { settings->set(id, value); },
                                                  [settings](const QString& id) { settings->reset(id); } };
        const QString gate = QStringLiteral("OverrideJavaLocation");
        PortalSettings::resetOwn(store, gate, PortalSettings::gateIds(PortalSettings::instanceCatalog(), gate), { QStringLiteral("JavaPath") });
    }
    const QString current = java.path;
    const bool autoSwitch = global->get("AutomaticJavaSwitch").toBool();
    // Updates only when they are on, Java may be downloaded at all, and this step chose the instance's Java before.
    m_shouldCheckForUpdate = autoSwitch && global->get("AutomaticJavaUpdate").toBool() && global->get("AutomaticJavaDownload").toBool() &&
                             settings->get("AutomaticJava").toBool() && m_online && !m_supported_arch.isEmpty();
    if (!autoSwitch || !current.isEmpty()) {
        const QString folder = m_shouldCheckForUpdate ? JavaCare::managedFolder(current, APPLICATION->javaPath()) : QString();
        if (folder.isEmpty()) {
            replaceIfBuggy(current, [this] { emitSucceeded(); });
        } else {
            updateIfOutdated(folder, [this, folder, current] {
                // Another publisher's build may keep its program elsewhere in the folder.
                const QString program = QFileInfo::exists(current) ? current : JavaCare::programIn(folder);
                if (program != current)
                    m_instance->settings()->set("JavaPath", program);
                replaceIfBuggy(program, [this] { emitSucceeded(); });
            });
        }
    } else {
        chooseInstalled();
    }
    // Last, because the older window does not come back from this until the step is over.
    if (isRunning())
        emit progressReportingRequest();
}

void AutoInstallJava::chooseInstalled()
{
    auto* packProfile = m_instance->getPackProfile();
    // java installations the user pinned to a specific major in the global settings win over
    // both the detected installations and the Mojang downloads
    const auto pinnedJavas = Json::toMap(APPLICATION->settings()->get("PinnedJavaPaths").toString());
    for (int major : packProfile->getProfile()->getCompatibleJavaMajors()) {
        auto pinned = pinnedJavas.value(QString::number(major)).toString();
        if (pinned.isEmpty()) {
            continue;
        }
        auto resolved = FS::ResolveExecutable(pinned);
        if (resolved.isNull()) {
            emit logLine(tr("The Java %1 path pinned in the settings does not exist: %2").arg(major).arg(pinned), MessageLevel::Warning);
            continue;
        }
        replaceIfBuggy(resolved, [this, resolved] { setJavaPath(resolved); });
        return;
    }
    if (!APPLICATION->settings()->get("AutomaticJavaDownload").toBool()) {
        auto* javas = APPLICATION->javalist();
        m_current_task = javas->getLoadTask();
        connect(m_current_task.get(), &Task::finished, this, [this, javas, packProfile] {
            for (auto i = 0; i < javas->count(); i++) {
                auto java = std::dynamic_pointer_cast<JavaInstall>(javas->at(i));
                if (java && packProfile->getProfile()->getCompatibleJavaMajors().contains(java->id.major())) {
                    if (!java->is_64bit) {
                        emit logLine(tr("The automatic Java mechanism detected a 32-bit installation of Java."), MessageLevel::Launcher);
                    }
                    setJavaPath(java->path);
                    return;
                }
            }
            emit logLine(tr("No compatible Java version was found. Using the default one."), MessageLevel::Warning);
            emitSucceeded();
        });
        follow(m_current_task.get());
        return;
    }
    if (m_supported_arch.isEmpty()) {
        emit logLine(tr("Your system (%1-%2) is not compatible with automatic Java installation. Using the default Java path.")
                         .arg(SysInfo::currentSystem(), SysInfo::useQTForArch()),
                     MessageLevel::Warning);
        emitSucceeded();
        return;
    }
    auto wantedJavaName = packProfile->getProfile()->getCompatibleJavaName();
    if (wantedJavaName.isEmpty()) {
        emit logLine(tr("Your meta information is out of date or doesn't have the information necessary to determine what installation of "
                        "Java should be used. "
                        "Using the default Java path."),
                     MessageLevel::Warning);
        emitSucceeded();
        return;
    }
    const QString wantedFolder = QDir(APPLICATION->javaPath()).absoluteFilePath(wantedJavaName);
    if (const QString program = JavaCare::programIn(wantedFolder); !program.isEmpty()) {
        if (!m_shouldCheckForUpdate) {
            replaceIfBuggy(program, [this, program] { setJavaPath(program); });
            return;
        }
        updateIfOutdated(wantedFolder, [this, wantedFolder, program] {
            const QString updated = JavaCare::programIn(wantedFolder);
            const QString use = updated.isEmpty() ? program : updated;
            replaceIfBuggy(use, [this, use] { setJavaPath(use); });
        });
        return;
    }
    m_attempts = JavaCare::attempts(packProfile->getProfile()->getCompatibleJavaMajors());
    // Started offline, the lists may be out of reach: a Java that is on this PC already comes before a download.
    if (!m_online) {
        lookOnThisPc();
        return;
    }
    tryNextJava();
}

void AutoInstallJava::setJavaPath(QString path)
{
    auto* settings = m_instance->settings();
    settings->set("OverrideJavaLocation", true);
    settings->set("JavaPath", path);
    settings->set("AutomaticJava", true);
    emit logLine(tr("Compatible Java found at: %1.").arg(path), MessageLevel::Launcher);
    emitSucceeded();
}

void AutoInstallJava::follow(Task* task)
{
    connect(task, &Task::progress, this, &AutoInstallJava::setProgress);
    connect(task, &Task::stepProgress, this, &AutoInstallJava::propagateStepProgress);
    connect(task, &Task::status, this, &AutoInstallJava::setStatus);
    connect(task, &Task::details, this, &AutoInstallJava::setDetails);
}

void AutoInstallJava::findBuilds(const JavaCare::Attempt& attempt, const std::function<void(const QList<Java::MetadataPtr>& builds)>& found)
{
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(attempt.source);
    const QString id = QString("java%1").arg(attempt.major);

    auto read = [this, attempt, id, found] {
        if (!isRunning())
            return;
        const Meta::Version::Ptr version = APPLICATION->metadataIndex()->get(attempt.source, id);
        const bool loaded = version && version->data();
        if (!loaded && m_current_task && m_current_task->isFinished() && !m_current_task->wasSuccessful())
            m_problem = m_current_task->failReason();
        found(loaded ? version->data()->runtimes : QList<Java::MetadataPtr>());
    };
    auto listed = [this, attempt, id, list, found, read] {
        if (!isRunning())
            return;
        if (!list->hasVersion(id)) {
            // Nothing from before either: the list could not be fetched, which is not the same as there being no such Java.
            if (list->versions().isEmpty() && m_current_task && m_current_task->isFinished() && !m_current_task->wasSuccessful())
                m_problem = m_current_task->failReason();
            found({});
            return;
        }
        // A replacement is only worth anything when the list is today's.
        m_current_task = APPLICATION->metadataIndex()->loadVersion(attempt.source, id, Net::Mode::Online, !m_replacement.folder.isEmpty());
        if (!m_current_task) {
            read();
            return;
        }
        follow(m_current_task.get());
        connect(m_current_task.get(), &Task::finished, this, read);
        if (!m_current_task->isRunning())
            m_current_task->start();
    };

    m_current_task = list->getLoadTask();
    if (!m_current_task) {
        listed();
        return;
    }
    follow(m_current_task.get());
    connect(m_current_task.get(), &Task::finished, this, listed);
    if (!m_current_task->isRunning())
        m_current_task->start();
}

void AutoInstallJava::download(const Java::MetadataPtr& build, const QString& finalPath, const std::function<void(const QString& problem)>& done)
{
    switch (build->downloadType) {
        case Java::DownloadType::Manifest:
            m_current_task = makeShared<Java::ManifestDownloadTask>(build->url, finalPath, build->checksumType, build->checksumHash);
            break;
        case Java::DownloadType::Archive:
            m_current_task = makeShared<Java::ArchiveDownloadTask>(build->url, finalPath, build->checksumType, build->checksumHash);
            break;
        case Java::DownloadType::Unknown:
            done(tr("Could not determine Java download type!"));
            return;
    }
#if defined(Q_OS_MACOS)
    auto seq = makeShared<SequentialTask>(tr("Install Java"));
    seq->addTask(m_current_task);
    seq->addTask(makeShared<Java::SymlinkTask>(finalPath));
    m_current_task = seq;
#endif
    follow(m_current_task.get());
    connect(m_current_task.get(), &Task::succeeded, this, [this, finalPath, done, checksum = build->checksumHash] {
        if (!isRunning())
            return;
        const bool hasProgram = !JavaCare::programIn(finalPath).isEmpty();
        if (hasProgram)
            rememberBuild(QFileInfo(finalPath).fileName(), checksum);
        done(hasProgram ? QString() : tr("There was no Java program in the download"));
    });
    connect(m_current_task.get(), &Task::failed, this, [this, done](const QString& reason) {
        if (isRunning())
            done(reason.isEmpty() ? tr("The download stopped") : reason);
    });
    connect(m_current_task.get(), &Task::aborted, this, [this] {
        if (isRunning())
            emitAborted();
    });
    m_current_task->start();
}

void AutoInstallJava::tryNextJava()
{
    const auto profile = m_instance->getPackProfile()->getProfile();
    if (m_next >= m_attempts.size()) {
        giveUp();
        return;
    }
    const JavaCare::Attempt attempt = m_attempts.at(m_next);
    const bool own = attempt.source == JavaCare::sources().first();
    if (!own && !m_lookedAround) {
        m_lookedAround = true;
        // One that came from somewhere else earlier does just as well as getting it again.
        if (const QString program = JavaCare::findFitting(APPLICATION->javaPath(), profile->getCompatibleJavaMajors()); !program.isEmpty()) {
            replaceIfBuggy(program, [this, program] { setJavaPath(program); });
            return;
        }
    }
    m_next++;

    findBuilds(attempt, [this, attempt, own, wanted = profile->getCompatibleJavaName()](QList<Java::MetadataPtr> builds) {
        // Of its publisher's runtimes the game names the one it wants.
        if (own)
            builds.removeIf([&wanted](const Java::MetadataPtr& one) { return !one || one->m_name != wanted; });
        // A build with the heap bug is never downloaded: another publisher may have a fixed one.
        bool passedOver = false;
        const Java::MetadataPtr build = JavaCare::newestGoodFor(builds, m_supported_arch, &passedOver);
        if (!build && passedOver) {
            m_buggyMajor = attempt.major;
            emit logLine(tr("Every Java %1 build from %2 for this PC is older than %3 and has a bug that can crash the game, so none "
                            "of them is downloaded.")
                             .arg(QString::number(attempt.major), publisherOf(attempt.source), JavaCare::heapBugFixedIn(QString())),
                         MessageLevel::Warning);
        }
        const QString folder = build ? JavaCare::safeFolder(build->m_name) : QString();
        if (folder.isEmpty()) {
            tryNextJava();
            return;
        }
        const QString finalPath = QDir(APPLICATION->javaPath()).absoluteFilePath(folder);
        // The same build is here already, unless what lies under its name is an older one with the bug.
        const JavaCare::Release there = JavaCare::releaseIn(finalPath);
        if (const QString program = JavaCare::programIn(finalPath);
            !program.isEmpty() && !JavaCare::hasHeapBug(there.version, there.vendor)) {
            setJavaPath(program);
            return;
        }
        emit logLine(tr("Downloading Java %1 (%2).").arg(QString::number(attempt.major), folder), MessageLevel::Launcher);
        download(build, finalPath, [this, finalPath, folder](const QString& problem) {
            if (problem.isEmpty()) {
                setJavaPath(JavaCare::programIn(finalPath));
                return;
            }
            m_problem = problem;
            emit logLine(tr("%1 could not be downloaded: %2").arg(folder, problem), MessageLevel::Warning);
            tryNextJava();
        });
    });
}

void AutoInstallJava::lookOnThisPc()
{
    m_lookedOnPc = true;
    const QList<int> majors = m_instance->getPackProfile()->getProfile()->getCompatibleJavaMajors();
    // The launcher's own first: what they are is written in their folders, so none has to be started to know.
    if (!m_lookedAround) {
        m_lookedAround = true;
        if (const QString program = JavaCare::findFitting(APPLICATION->javaPath(), majors); !program.isEmpty()) {
            replaceIfBuggy(program, [this, program] { setJavaPath(program); });
            return;
        }
    }
    auto* javas = APPLICATION->javalist();
    auto choose = [this, javas, majors] {
        if (!isRunning())
            return;
        // One without the heap bug before one with it, 64-bit before 32-bit, on a Mac with Apple silicon its own kind
        // before one for Intel (which runs translated, and slower), the version the game names first before the others
        // it accepts, and of equals the newest.
        [[maybe_unused]] const bool appleSilicon = SysInfo::getSupportedJavaArchitecture() == QLatin1String("mac-os-arm64");
        JavaInstallPtr best;
        int bestScore = -1;
        bool bestBuggy = false;
        for (int i = 0; i < javas->count(); i++) {
            const auto java = std::dynamic_pointer_cast<JavaInstall>(javas->at(i));
            if (!java || !majors.contains(java->id.major()))
                continue;
            // Where it really is: /usr/bin/java is a link into the Java it belongs to, whose folder says who built it.
            const QString real = QFileInfo(java->path).canonicalFilePath();
            const QString vendor = JavaCare::releaseIn(JavaCare::homeOf(real.isEmpty() ? java->path : real)).vendor;
            const bool buggy = JavaCare::hasHeapBug(java->id, vendor);
            const bool translated = appleSilicon && java->arch != QLatin1String("aarch64") && java->arch != QLatin1String("arm64");
            const int score =
                (buggy ? 0 : 8) + (java->is_64bit ? 4 : 0) + (translated ? 0 : 2) + (java->id.major() == majors.first() ? 1 : 0);
            if (score > bestScore || (score == bestScore && best->id < java->id)) {
                best = java;
                bestScore = score;
                bestBuggy = buggy;
            }
        }
        if (!best) {
            tryNextJava();
            return;
        }
        if (!best->is_64bit)
            emit logLine(tr("The automatic Java mechanism detected a 32-bit installation of Java."), MessageLevel::Launcher);
        if (bestBuggy) {
            emit logLine(tr("Java %1 has a bug that can crash the game. It is the only fitting Java on this PC, so the game starts with it.")
                             .arg(best->id.toString()),
                         MessageLevel::Warning);
        }
        setJavaPath(best->path);
    };
    // Finding them starts each one once, which takes a moment.
    m_current_task = javas->getLoadTask();
    if (!m_current_task) {
        choose();
        return;
    }
    follow(m_current_task.get());
    connect(m_current_task.get(), &Task::finished, this, choose);
}

void AutoInstallJava::giveUp()
{
    // Nothing was downloaded. A Java that is on this PC already starts the game just as well.
    if (!m_lookedOnPc) {
        lookOnThisPc();
        return;
    }
    if (m_problem.isEmpty() && m_buggyMajor == 0) {
        emit logLine(
            tr("No versions of Java were found for your operating system: %1-%2").arg(SysInfo::currentSystem(), SysInfo::useQTForArch()),
            MessageLevel::Warning);
        emit logLine(tr("No compatible version of Java was found. Using the default one."), MessageLevel::Warning);
        emitSucceeded();
        return;
    }
    // Here no Java that fits is on this PC: lookOnThisPc() would have taken one, even one with the bug.
    const auto majors = m_instance->getPackProfile()->getProfile()->getCompatibleJavaMajors();
    const QString wanted = majors.isEmpty() ? QString() : QString::number(majors.first());
    // The sentence it goes into ends by itself.
    QString problem = m_problem.trimmed();
    while (problem.endsWith(QLatin1Char('.')))
        problem.chop(1);
    const QString fixed = JavaCare::heapBugFixedIn(QString());
    QString reason;
    if (m_buggyMajor == 0) {
        reason = tr("This game needs Java %1. There is none on this PC, and downloading it failed: %2. Press Play to try again.")
                     .arg(wanted, problem);
    } else if (problem.isEmpty()) {
        reason = tr("This game needs Java %1. There is none on this PC, and every Java %2 build on offer is older than %3 and has a bug "
                    "that can crash the game, so Portal did not download one. Install Java %3 or newer, then press Play again.")
                     .arg(wanted, QString::number(m_buggyMajor), fixed);
    } else {
        reason = tr("This game needs Java %1. There is none on this PC. Some Java %2 builds on offer are older than %3 and have a bug "
                    "that can crash the game, so Portal did not download them, and downloading another one failed: %4. Press Play to "
                    "try again.")
                     .arg(wanted, QString::number(m_buggyMajor), fixed, problem);
    }
    emit logLine(reason, MessageLevel::Fatal);
    emitFailed(reason);
}

void AutoInstallJava::replaceIfBuggy(const QString& program, const std::function<void()>& then)
{
    // Once per run of the launcher is enough: a replacement that fails now fails again a minute later.
    static QSet<QString> s_tried;
    const QString folder = JavaCare::managedFolder(program, APPLICATION->javaPath());
    if (folder.isEmpty() || !m_online || m_supported_arch.isEmpty() || s_tried.contains(folder) ||
        !APPLICATION->settings()->get("AutomaticJavaDownload").toBool()) {
        then();
        return;
    }
    const JavaCare::Release release = JavaCare::releaseIn(folder);
    if (!JavaCare::hasHeapBug(release.version, release.vendor)) {
        then();
        return;
    }
    if (otherGameRunning()) {
        then();
        return;
    }
    s_tried.insert(folder);
    emit logLine(tr("Java %1 has a bug that can crash the game. Replacing it with a fixed build.").arg(release.version.toString()),
                 MessageLevel::Launcher);
    m_replacement = { folder, program, JavaCare::sourcesFor(release.vendor), release.version.major(), then };
    tryNextReplacement();
}

void AutoInstallJava::tryNextReplacement()
{
    auto finish = [this] {
        const Replacement done = std::exchange(m_replacement, {});
        done.then();
    };
    if (m_replacement.sources.isEmpty()) {
        emit logLine(tr("The fixed Java could not be put in place, so the game starts with the one that is here. Portal tries again next time."),
                     MessageLevel::Warning);
        finish();
        return;
    }
    const QString source = m_replacement.sources.takeFirst();
    findBuilds({ source, m_replacement.major }, [this, finish](const QList<Java::MetadataPtr>& builds) {
        // The folder keeps its name, and with it everything that points at it. For the publisher's own builds
        // the name also says which of them it is.
        QList<Java::MetadataPtr> same;
        for (const auto& one : builds) {
            if (one && one->m_name == QFileInfo(m_replacement.folder).fileName())
                same.append(one);
        }
        // Only a build without the bug is worth the exchange. When the one of the same name still has it (it may
        // be the very build that is here), a newer one of the same publisher will do.
        auto build = JavaCare::newestGoodFor(same, m_supported_arch);
        if (!build)
            build = JavaCare::newestGoodFor(builds, m_supported_arch);
        if (!build) {
            tryNextReplacement();
            return;
        }
        download(build, m_replacement.folder, [this, finish](const QString& problem) {
            if (!problem.isEmpty()) {
                emit logLine(tr("The replacement failed: %1").arg(problem), MessageLevel::Warning);
                tryNextReplacement();
                return;
            }
            // Another publisher may have the program somewhere else in the folder.
            if (!QFileInfo::exists(m_replacement.program))
                m_instance->settings()->set("JavaPath", JavaCare::programIn(m_replacement.folder));
            finish();
        });
    });
}

bool AutoInstallJava::otherGameRunning() const
{
    const auto* instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        if (const MinecraftInstance* other = instances->at(i); other != m_instance && other->isRunning())
            return true;
    }
    return false;
}

void AutoInstallJava::rememberBuild(const QString& folderName, const QString& checksum)
{
    if (folderName.isEmpty() || checksum.isEmpty())
        return;
    auto* settings = APPLICATION->settings();
    auto hashes = Json::toMap(settings->get("AutomaticJavaHashes").toString());
    if (hashes.value(folderName).toString() == checksum)
        return;
    hashes[folderName] = checksum;
    settings->set("AutomaticJavaHashes", Json::fromMap(hashes));
}

void AutoInstallJava::updateIfOutdated(const QString& folder, const std::function<void()>& then)
{
    // Once per run of the launcher is enough: the lists do not change from one start to the next.
    static QSet<QString> s_checked;
    if (s_checked.contains(folder)) {
        then();
        return;
    }
    if (otherGameRunning()) {
        emit logLine(tr("Another game is running, so Java is checked for updates at the next start."), MessageLevel::Launcher);
        then();
        return;
    }
    s_checked.insert(folder);
    emit logLine(tr("Automatic Java updates are enabled"), MessageLevel::Launcher);
    m_problem.clear();
    tryNextUpdateSource(folder, m_instance->getPackProfile()->getProfile()->getCompatibleJavaMajors(), then);
}

void AutoInstallJava::tryNextUpdateSource(const QString& folder, QList<int> majors, const std::function<void()>& then)
{
    if (majors.isEmpty()) {
        // Not one of the game's own Java builds, or the lists could not be read: the one that is here does.
        if (!m_problem.isEmpty())
            emit logLine(tr("Unable to check for Java updates: %1").arg(m_problem), MessageLevel::Warning);
        m_problem.clear();
        then();
        return;
    }
    const int major = majors.takeFirst();
    findBuilds({ JavaCare::sources().first(), major }, [this, folder, majors, then](const QList<Java::MetadataPtr>& builds) {
        const QString name = QFileInfo(folder).fileName();
        QList<Java::MetadataPtr> same;
        for (const auto& one : builds) {
            if (one && one->m_name == name)
                same.append(one);
        }
        if (same.isEmpty()) {
            tryNextUpdateSource(folder, majors, then);
            return;
        }
        m_problem.clear();
        // A build with the heap bug is never downloaded; replaceIfBuggy() looks after one that is here.
        const Java::MetadataPtr build = JavaCare::newestGoodFor(same, m_supported_arch);
        if (!build) {
            then();
            return;
        }
        const QString recorded = Json::toMap(APPLICATION->settings()->get("AutomaticJavaHashes").toString()).value(name).toString();
        if (recorded == build->checksumHash) {
            then();
            return;
        }
        if (recorded.isEmpty()) {
            // Downloaded before builds were remembered: its release file tells whether it is the latest one already,
            // so a Java that is up to date is not downloaded again only to learn that.
            if (const JavaCare::Release here = JavaCare::releaseIn(folder); here.valid() && here.version == build->version) {
                rememberBuild(name, build->checksumHash);
                then();
                return;
            }
            emit logLine(tr("Unable to determine which build of Java %1 is installed. Updating to the latest one.").arg(build->version.toString()),
                         MessageLevel::Launcher);
        } else {
            emit logLine(tr("Updating to the latest build of Java version %1").arg(build->version.toString()), MessageLevel::Launcher);
        }
        // The new build is put together aside and only then takes the old one's place, so a failed update leaves
        // the Java that is here as it was.
        download(build, folder, [this, then](const QString& problem) {
            if (!problem.isEmpty()) {
                emit logLine(tr("Java could not be updated: %1. The game starts with the Java that is here.").arg(problem),
                             MessageLevel::Warning);
            }
            then();
        });
    });
}

bool AutoInstallJava::abort()
{
    if (m_current_task && m_current_task->isRunning()) {
        if (!m_current_task->canAbort())
            return false;
        // Its end is not a failure to find a way around.
        m_current_task->disconnect(this);
        m_current_task->abort();
    }
    if (isRunning())
        emitAborted();
    return true;
}
