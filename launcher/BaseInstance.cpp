// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (c) 2022 Jamie Mansfield <jmansfield@cadixdev.org>
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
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

#include "BaseInstance.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <utility>

#include "Application.h"
#include "Json.h"
#include "LaunchController.h"
#include "icons/IconList.h"
#include "launch/LaunchTask.h"
#include "settings/INISettingsObject.h"
#include "settings/Setting.h"

#include "BuildConfig.h"
#include "Commandline.h"

int getConsoleMaxLines(SettingsObject* settings)
{
    auto lineSetting = settings->getSetting("ConsoleMaxLines");
    bool conversionOk = false;
    int maxLines = lineSetting->get().toInt(&conversionOk);
    if (!conversionOk) {
        maxLines = lineSetting->defValue().toInt();
        qWarning() << "ConsoleMaxLines has nonsensical value, defaulting to" << maxLines;
    }
    return maxLines;
}

bool shouldStopOnConsoleOverflow(SettingsObject* settings)
{
    return settings->get("ConsoleOverflowStop").toBool();
}

BaseInstance::BaseInstance(SettingsObject* globalSettings, std::unique_ptr<SettingsObject> settings, QString rootDir)
    : m_rootDir(std::move(rootDir)), m_settings(std::move(settings)), m_globalSettings(globalSettings)
{
    // id() sits on paint and lookup hot paths (delegates, group resolution,
    // O(N) list scans); deriving it through QFileInfo every call is measurable
    // with large instance counts, so derive it exactly once.
    m_id = QFileInfo(m_rootDir).fileName();

    m_settings->registerSetting("name", "Unnamed Instance");
    m_settings->registerSetting("iconKey", "default");

    // The old instance icons were removed; an instance still pointing at one moves to its new name.
    // Only those keys are looked at, so nothing is written for any other instance, and without a
    // launcher around (the tests make instances on their own) the icon list is not asked.
    {
        static const QHash<QString, QString> s_legacyIconMapping{
            { "bee_legacy", "bee" },
            { "brick_legacy", "brick" },
            { "chicken_legacy", "chicken" },
            { "creeper_legacy", "creeper" },
            { "diamond_legacy", "diamond" },
            { "dirt_legacy", "dirt" },
            { "enderman_legacy", "enderman" },
            { "enderpearl_legacy", "enderpearl" },
            { "flame_legacy", "flame" },
            { "fox_legacy", "fox" },
            { "ftb_logo_legacy", "ftb_logo" },
            { "ftb_glow", "ftb_logo" },
            { "gear_legacy", "gear" },
            { "gold_legacy", "gold" },
            { "grass_legacy", "grass" },
            { "herobrine_legacy", "herobrine" },
            { "iron_legacy", "iron" },
            { "magitech_legacy", "magitech" },
            { "meat_legacy", "meat" },
            { "netherstar_legacy", "netherstar" },
            { "planks_legacy", "planks" },
            { "skeleton_legacy", "skeleton" },
            { "squarecreeper_legacy", "squarecreeper" },
            { "steve_legacy", "steve" },
            { "stone_legacy", "stone" },
            { "tnt_legacy", "tnt" },
        };
        const auto currentIconKey = m_settings->get("iconKey").toString();
        if (const auto legacy = s_legacyIconMapping.constFind(currentIconKey); legacy != s_legacyIconMapping.constEnd()) {
            auto* app = APPLICATION_DYN;
            if (!app || !app->icons() || app->icons()->getIconIndex(currentIconKey) == -1) {
                m_settings->set("iconKey", legacy.value());
            }
        }
    }

    m_settings->registerSetting("notes", "");

    m_settings->registerSetting("lastLaunchTime", 0);
    m_settings->registerSetting("totalTimePlayed", 0);
    if (m_settings->get("totalTimePlayed").toLongLong() < 0) {
        m_settings->reset("totalTimePlayed");
    }
    m_settings->registerSetting("lastTimePlayed", 0);
    // Which instance's time the counter holds, through every copy of it (lifetime/Ledger.h).
    m_settings->registerSetting("LifetimeOrigin", QString());
    m_settings->registerSetting("LifetimeUndated", -1);
    m_settings->registerSetting("LifetimeOwner", QString());
    // The start of the last stretch of play that is in the total, so that none is added twice.
    m_settings->registerSetting("countedSession", 0);

    m_settings->registerSetting("linkedInstances", "[]");
    m_settings->registerSetting("shortcuts", QString());
    // The instance list may have given it one already, see InstanceList::loadInstance.
    m_settings->getOrRegisterSetting("uuid", QString());

    const auto takeUuid = [this] {
        const auto savedUUID = m_settings->get("uuid").toString();
        if (!savedUUID.isEmpty()) {
            m_uuid = savedUUID;
        } else if (m_settings->isRead()) {
            regenerateUuid();
        }
    };
    takeUuid();
    // The name and everything else come with the file, once it can be read.
    connect(m_settings.get(), &SettingsObject::readAgain, this, [this, takeUuid] {
        takeUuid();
        emit propertiesChanged();
    });

    // Game time override
    auto gameTimeOverride = m_settings->registerSetting("OverrideGameTime", false);
    m_settings->registerOverride(globalSettings->getSetting("ShowGameTime"), gameTimeOverride);
    m_settings->registerOverride(globalSettings->getSetting("RecordGameTime"), gameTimeOverride);
    m_settings->registerSetting("CountGameTime", true);
    // Nobody on Discord is told when this one is played.
    m_settings->registerSetting("HideFromDiscord", false);

    // NOTE: Sometimees InstanceType is already registered, as it was used to identify the type of
    // a locally stored instance
    if (!m_settings->getSetting("InstanceType")) {
        m_settings->registerSetting("InstanceType", "");
    }

    // Custom Commands
    auto commandSetting = m_settings->registerSetting({ "OverrideCommands", "OverrideLaunchCmd" }, false);
    m_settings->registerOverride(globalSettings->getSetting("PreLoadCommand"), commandSetting);
    m_settings->registerOverride(globalSettings->getSetting("PreLaunchCommand"), commandSetting);
    m_settings->registerOverride(globalSettings->getSetting("WrapperCommand"), commandSetting);
    m_settings->registerOverride(globalSettings->getSetting("PostExitCommand"), commandSetting);

    // Console
    auto consoleSetting = m_settings->registerSetting("OverrideConsole", false);
    m_settings->registerOverride(globalSettings->getSetting("ShowConsole"), consoleSetting);
    m_settings->registerOverride(globalSettings->getSetting("AutoCloseConsole"), consoleSetting);
    m_settings->registerOverride(globalSettings->getSetting("ShowConsoleOnError"), consoleSetting);
    m_settings->registerOverride(globalSettings->getSetting("LogPrePostOutput"), consoleSetting);

    m_settings->registerPassthrough(globalSettings->getSetting("ConsoleMaxLines"), nullptr);
    m_settings->registerPassthrough(globalSettings->getSetting("ConsoleOverflowStop"), nullptr);

    // Managed Packs
    m_settings->registerSetting("ManagedPack", false);
    m_settings->registerSetting("ManagedPackType", "");
    m_settings->registerSetting("ManagedPackID", "");
    m_settings->registerSetting("ManagedPackName", "");
    m_settings->registerSetting("ManagedPackVersionID", "");
    m_settings->registerSetting("ManagedPackVersionName", "");
    m_settings->registerSetting("ManagedPackURL", "");
    m_settings->registerSetting("ManagedPackUpdateOnLaunch", false);

    m_settings->registerSetting("Profiler", "");
}

BaseInstance::~BaseInstance() = default;

QString BaseInstance::getPreLaunchCommand()
{
    return settings()->get("PreLaunchCommand").toString();
}

QString BaseInstance::getPreLoadCommand()
{
    return settings()->get("PreLoadCommand").toString();
}

QString BaseInstance::getWrapperCommand()
{
    return settings()->get("WrapperCommand").toString();
}

QString BaseInstance::getPostExitCommand()
{
    return settings()->get("PostExitCommand").toString();
}

bool BaseInstance::isManagedPack() const
{
    return m_settings->get("ManagedPack").toBool();
}

QString BaseInstance::getManagedPackType() const
{
    return m_settings->get("ManagedPackType").toString();
}

QString BaseInstance::getManagedPackID() const
{
    return m_settings->get("ManagedPackID").toString();
}

QString BaseInstance::getManagedPackName() const
{
    return m_settings->get("ManagedPackName").toString();
}

QString BaseInstance::getManagedPackVersionID() const
{
    return m_settings->get("ManagedPackVersionID").toString();
}

QString BaseInstance::getManagedPackVersionName() const
{
    return m_settings->get("ManagedPackVersionName").toString();
}

void BaseInstance::setManagedPack(const QString& type,
                                  const QString& id,
                                  const QString& name,
                                  const QString& versionId,
                                  const QString& version)
{
    // What was found for the version before says nothing about this one.
    const bool another = id != getManagedPackID() || versionId != getManagedPackVersionID() || version != getManagedPackVersionName();
    m_settings->set("ManagedPack", true);
    m_settings->set("ManagedPackType", type);
    m_settings->set("ManagedPackID", id);
    m_settings->set("ManagedPackName", name);
    m_settings->set("ManagedPackVersionID", versionId);
    m_settings->set("ManagedPackVersionName", version);

    if (m_globalSettings->get("AutomaticJavaSwitch").toBool() && m_settings->get("AutomaticJava").toBool() &&
        m_settings->get("OverrideJavaLocation").toBool()) {
        m_settings->set("OverrideJavaLocation", false);
        m_settings->set("JavaPath", "");
    }
    if (another) {
        setUpdateAvailableVersion(QString());
        setUpdateAvailable(false);
    }
}

void BaseInstance::unlinkManagedPack()
{
    m_settings->set("ManagedPack", false);
    m_settings->set("ManagedPackType", "");
    m_settings->set("ManagedPackID", "");
    m_settings->set("ManagedPackName", "");
    m_settings->set("ManagedPackVersionID", "");
    m_settings->set("ManagedPackVersionName", "");
    m_settings->set("ManagedPackURL", "");
    setUpdateAvailable(false);
    setUpdateAvailableVersion(QString());
}

QStringList BaseInstance::getLinkedInstances() const
{
    auto setting = m_settings->get("linkedInstances").toString();
    return Json::toStringList(setting);
}

void BaseInstance::setLinkedInstances(const QStringList& list)
{
    m_settings->set("linkedInstances", Json::fromStringList(list));
}

void BaseInstance::addLinkedInstanceId(const QString& id)
{
    m_settings->update("linkedInstances", [id](const QVariant& was) {
        return Json::fromStringList(Json::toStringList(was.toString()) << id);
    });
}

bool BaseInstance::removeLinkedInstanceId(const QString& id)
{
    auto linkedInstances = getLinkedInstances();
    auto numRemoved = linkedInstances.removeAll(id);
    setLinkedInstances(linkedInstances);
    return numRemoved > 0;
}

bool BaseInstance::isLinkedToInstanceId(const QString& id) const
{
    auto linkedInstances = getLinkedInstances();
    return linkedInstances.contains(id);
}

void BaseInstance::iconUpdated(const QString& key)
{
    // An empty key is a broadcast: anything may have changed.
    if (key.isEmpty() || iconKey() == key) {
        emit propertiesChanged();
    }
}

void BaseInstance::invalidate()
{
    // Saving makes the folder, and one that was deleted must not come back with nothing but this in it.
    if (auto* ini = dynamic_cast<INISettingsObject*>(m_settings.get()))
        ini->stopSaving();
    changeStatus(Status::Gone);
    qDebug() << "Instance" << id() << "has been invalidated.";
}

void BaseInstance::changeStatus(BaseInstance::Status newStatus)
{
    Status status = currentStatus();
    if (status != newStatus) {
        m_status = newStatus;
        emit statusChanged(status, newStatus);
    }
}

BaseInstance::Status BaseInstance::currentStatus() const
{
    return m_status;
}

QString BaseInstance::id() const
{
    return m_id;
}

void BaseInstance::regenerateUuid()
{
    const auto newUUID = QUuid::createUuid().toString(QUuid::Id128);
    m_settings->set("uuid", newUUID);
    m_uuid = newUUID;
}

bool BaseInstance::isRunning() const
{
    return m_isRunning;
}

void BaseInstance::setRunning(bool running)
{
    if (running == m_isRunning) {
        return;
    }

    m_isRunning = running;
    // Whoever hears of the end closes what there is; nobody has to be told that it goes on first.
    m_isAside = false;

    emit runningStatusChanged(running);
}

void BaseInstance::setAside(bool aside)
{
    if (std::exchange(m_isAside, aside) != aside)
        emit asideChanged(aside);
}

void BaseInstance::setMinecraftRunning(bool running)
{
    emit minecraftRunningChanged(running);

    // Also when the hours are not counted: which game was played last is what orders the library.
    if (running)
        setLastLaunch();
}

void BaseInstance::playingSince(const QDateTime& since, qint64 before)
{
    m_timeStarted = since;
    m_playedBefore = before;
}

void BaseInstance::addTimePlayed(qint64 stretch, qint64 seconds, qint64 sitting)
{
    if (settings()->get("countedSession").toLongLong() == stretch)
        return;
    {
        const SettingsObject::Lock together(settings());
        settings()->update("totalTimePlayed", [seconds](const QVariant& was) { return qMax<qint64>(0, was.toLongLong()) + seconds; });
        settings()->set("lastTimePlayed", sitting);
        settings()->set("countedSession", stretch);
    }
    emit propertiesChanged();
}

int64_t BaseInstance::totalTimePlayed() const
{
    qint64 current = m_settings->get("totalTimePlayed").toLongLong();
    if (m_isRunning && m_timeStarted.isValid()) {
        return current + qMax<qint64>(0, m_timeStarted.secsTo(QDateTime::currentDateTime()));
    }
    return current;
}

int64_t BaseInstance::lastTimePlayed() const
{
    if (m_isRunning && m_timeStarted.isValid()) {
        return m_playedBefore + qMax<qint64>(0, m_timeStarted.secsTo(QDateTime::currentDateTime()));
    }
    return m_settings->get("lastTimePlayed").toLongLong();
}

bool BaseInstance::countTimePlayed() const
{
    return m_settings->get("CountGameTime").toBool();
}

void BaseInstance::resetTimePlayed()
{
    settings()->reset("totalTimePlayed");
    settings()->reset("lastTimePlayed");
}

QString BaseInstance::instanceType() const
{
    return m_settings->get("InstanceType").toString();
}

QString BaseInstance::instanceRoot() const
{
    return m_rootDir;
}

SettingsObject* BaseInstance::settings()
{
    loadSpecificSettings();

    return m_settings.get();
}

bool BaseInstance::canLaunch() const
{
    return (!hasVersionBroken() && !isRunning());
}

bool BaseInstance::reloadSettings()
{
    return m_settings->reload();
}

qint64 BaseInstance::lastLaunch() const
{
    return m_settings->get("lastLaunchTime").value<qint64>();
}

void BaseInstance::setLastLaunch(qint64 val)
{
    // FIXME: if no change, do not set. setting involves saving a file.
    m_settings->set("lastLaunchTime", val);
    emit propertiesChanged();
}

void BaseInstance::setNotes(const QString& val)
{
    // FIXME: if no change, do not set. setting involves saving a file.
    m_settings->set("notes", val);
}

QString BaseInstance::notes() const
{
    return m_settings->get("notes").toString();
}

void BaseInstance::setIconKey(const QString& val)
{
    // FIXME: if no change, do not set. setting involves saving a file.
    m_settings->set("iconKey", val);
    emit propertiesChanged();
}

QString BaseInstance::iconKey() const
{
    return m_settings->get("iconKey").toString();
}

void BaseInstance::setName(const QString& val)
{
    // FIXME: if no change, do not set. setting involves saving a file.
    m_settings->set("name", val);
    emit propertiesChanged();
}

bool BaseInstance::syncInstanceDirName(const QString& newRoot) const
{
    auto oldRoot = instanceRoot();
    return oldRoot == newRoot || QFile::rename(oldRoot, newRoot);
}

void BaseInstance::registerShortcut(const ShortcutData& data)
{
    auto currentShortcuts = shortcuts();
    currentShortcuts.append(data);
    qDebug() << "Registering shortcut for instance" << id() << "with name" << data.name << "and path" << data.filePath;
    setShortcuts(currentShortcuts);
}

void BaseInstance::setShortcuts(const QList<ShortcutData>& shortcuts)
{
    // FIXME: if no change, do not set. setting involves saving a file.
    QJsonArray array;
    for (const auto& elem : shortcuts) {
        array.append(QJsonObject{ { "name", elem.name }, { "filePath", elem.filePath }, { "target", static_cast<int>(elem.target) } });
    }

    QJsonDocument document;
    document.setArray(array);
    m_settings->set("shortcuts", QString::fromUtf8(document.toJson(QJsonDocument::Compact)));
}

QList<ShortcutData> BaseInstance::shortcuts() const
{
    auto data = m_settings->get("shortcuts").toString().toUtf8();
    auto document = Json::requireArray(data);
    if (!document) {
        return {};
    }

    QList<ShortcutData> results;
    for (const auto& elem : document.value()) {
        if (!elem.isObject()) {
            continue;
        }
        auto dict = elem.toObject();
        if (!dict.contains("name") || !dict.contains("filePath") || !dict.contains("target")) {
            continue;
        }
        // TODO(@getchoo): This should really be represented as a string so internal enum re-orderings don't fuck up how we read this back
        int value = dict["target"].toInt(-1);
        // It would help avoid this messy checking, which is here to avoid easy off-by-one errors in manual int comparision
        // ...and make it more apparent what we're actually checking
        const auto newestKnownTarget = static_cast<int>(ShortcutTarget::Other);
        if (!dict.value("name").isString() || !dict.value("filePath").isString() || value < 0 || value > newestKnownTarget) {
            qWarning() << "Skipping shortcut of target level" << value << "with unknown fields";
            continue;
        }

        QString shortcutName = dict["name"].toString();
        QString filePath = dict["filePath"].toString();
        if (!QFileInfo::exists(filePath)) {
            qWarning() << "Shortcut" << shortcutName << "for instance" << name() << "have non-existent path" << filePath;
            continue;
        }
        results.append({ .name = shortcutName, .filePath = filePath, .target = static_cast<ShortcutTarget>(value) });
    }
    return results;
}

QString BaseInstance::name() const
{
    return m_settings->get("name").toString();
}

QString BaseInstance::windowTitle() const
{
    return BuildConfig.LAUNCHER_DISPLAYNAME + ": " + name();
}

// FIXME: why is this here? move it to MinecraftInstance!!!
QStringList BaseInstance::extraArguments()
{
    return Commandline::splitArgs(settings()->get("JvmArgs").toString());
}

LaunchTask* BaseInstance::getLaunchTask()
{
    return m_launchProcess.get();
}

void BaseInstance::setLaunchController(std::unique_ptr<LaunchController> controller)
{
    m_launchController = std::move(controller);
}

void BaseInstance::updateRuntimeContext()
{
    // NOOP
}

bool BaseInstance::isLegacy() const
{
    return traits().contains("legacyLaunch") || traits().contains("alphaLaunch");
}
