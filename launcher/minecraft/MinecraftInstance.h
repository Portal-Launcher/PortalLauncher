// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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

#pragma once

#include <java/JavaVersion.h>
#include <QDir>
#include <QProcess>

#include <utility>
#include "BaseInstance.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "minecraft/update/GameFiles.h"

class DataPackFolderModel;
class LaunchStep;
class LaunchProfile;
class Mod;
class ModFolderModel;
class RuntimeLaunch;
namespace Sandbox {
class BoxSession;
}
class PackProfile;
class ResourceFolderModel;
class ResourcePackFolderModel;
class ShaderPackFolderModel;
class TexturePackFolderModel;
class WorldList;

class MinecraftInstance : public BaseInstance {
    Q_OBJECT
   public:
    MinecraftInstance(SettingsObject* globalSettings, std::unique_ptr<SettingsObject> settings, const QString& rootDir);
    virtual ~MinecraftInstance();
    virtual void saveNow() override;
    // The component list on disk was replaced by an update, or by one that was undone.
    void componentsChangedOnDisk();

    void loadSpecificSettings() override;

    // FIXME: remove
    QSet<QString> traits() const override;

    bool canEdit() const override { return true; }

    bool canExport() const override { return true; }

    void populateLaunchMenu(QMenu* menu) override;

    ////// Directories and files //////
    QString jarModsDir() const;
    QString resourcePacksDir() const;
    QString texturePacksDir() const;
    QString shaderPacksDir() const;
    QString modsRoot() const override;
    QString coreModsDir() const;
    QString nilModsDir() const;
    QString dataPacksDir();
    QString libDir() const;
    QString worldDir() const;
    QString resourcesDir() const;
    QDir jarmodsPath() const;
    QDir librariesPath() const;
    QString instanceConfigFolder() const override;

    // Path to the instance's minecraft directory.
    QString gameRoot() const override;

    // Path to the instance's minecraft bin directory.
    QString binRoot() const;

    // where to put the natives during/before launch
    QString getNativePath() const;

    // where the instance-local libraries should be
    QString getLocalLibraryPath() const;

    /** Returns whether the instance, with its version, has support for demo mode. */
    bool supportsDemo() const;

    void updateRuntimeContext() override;

    //////  Profile management //////
    PackProfile* getPackProfile() const;
    /// The component list, read from mmc-pack.json first if nothing has read it yet. Null when the
    /// file cannot be read, with the reason in `error`: an unread list looks like vanilla, which it is not.
    PackProfile* loadedPackProfile(QString* error = nullptr);

    //////  Mod Lists  //////
    ModFolderModel* loaderModList();
    ModFolderModel* coreModList();
    ModFolderModel* nilModList();
    ResourcePackFolderModel* resourcePackList();
    TexturePackFolderModel* texturePackList();
    ShaderPackFolderModel* shaderPackList();
    DataPackFolderModel* dataPackList();
    QList<ResourceFolderModel*> resourceLists();
    WorldList* worldList();

    //////  Portal Runtime //////
    /// What Portal Runtime does for the launch being prepared or running, null when it is off for this instance
    std::shared_ptr<RuntimeLaunch> runtimeLaunch() const { return m_runtimeLaunch; }
    /** The sandbox of the game that is starting or running, null when it plays without one. */
    std::shared_ptr<Sandbox::BoxSession> boxSession() const { return m_boxSession; }
    /** The next launch goes without the sandbox, because the player said so. That one only. */
    void requestOpenLaunch(bool open) { m_openLaunchRequested = open; }
    /// The next launch starts with the game held at its window until it is released
    void requestWarmLaunch() { m_warmLaunchRequested = true; }
    /// The next launch goes without the boost, whatever the settings say; for finding out whether it causes a crash
    void requestPlainLaunch() { m_plainLaunchRequested = true; }
    /// The last launch was one of those
    bool ranPlain() const { return m_ranPlain; }

    //////  Game files //////
    /// How closely the next start looks at the files of the game, see GameFiles::depthFor
    GameFiles::Depth fileCheckDepth();
    /// The person asked for every file to be read and compared
    void requestFullFileCheck() { m_fullFileCheckRequested = true; }
    /// The last run ended in a way that damaged files could be to blame for
    void suspectFiles();
    /// Files that were missing or damaged are being fetched again. takeFilesReplaced() says how many since it was last asked.
    void filesReplaced(int count) { m_filesReplaced += count; }
    int takeFilesReplaced() { return std::exchange(m_filesReplaced, 0); }
    /// Every file has been looked at and is in place
    void filesChecked();

    //////  Launch stuff //////
    QList<Task::Ptr> createUpdateTask() override;
    LaunchTask* createLaunchTask(AuthSessionPtr account, MinecraftTarget::Ptr targetToJoin) override;
    QStringList extraArguments() override;
    QStringList verboseDescription(AuthSessionPtr session, MinecraftTarget::Ptr targetToJoin) override;
    QList<Mod*> getJarMods() const;
    QString createLaunchScript(AuthSessionPtr session, MinecraftTarget::Ptr targetToJoin);
    struct StartJava {
        // Empty when there is none yet and Portal has to find one.
        QString path;
        // The instance still holds a Java Portal chose for it, and the one picked in the settings takes its place.
        bool letGo = false;
    };
    /// which Java a start uses as things stand, before AutoInstallJava has looked for a better one
    StartJava startJava();
    /// get arguments passed to java. heapLowered becomes true when a 32-bit Java gets less memory than was set.
    QStringList javaArguments(bool* heapLowered = nullptr);
    QString getLauncher();
    bool shouldApplyOnlineFixes();

    /// get variables for launch command variable substitution/environment
    QMap<QString, QString> getVariables() override;

    /// create an environment for launching processes
    QProcessEnvironment createEnvironment() override;
    QProcessEnvironment createLaunchEnvironment() override;

    QStringList getLogFileSearchPaths() override;

    QString getStatusbarDescription() override;

    // FIXME: remove
    virtual QStringList getClassPath();
    // FIXME: remove
    virtual QStringList getNativeJars();
    // FIXME: remove
    virtual QString getMainClass() const;

    // FIXME: remove
    virtual QStringList processMinecraftArgs(AuthSessionPtr account, MinecraftTarget::Ptr targetToJoin) const;

    virtual JavaVersion getJavaVersion();

   protected:
    QMap<QString, QString> createCensorFilterFromSession(AuthSessionPtr session);
    QMap<QString, QString> makeProfileVarMapping(std::shared_ptr<LaunchProfile> profile) const;

   protected:  // data
    std::unique_ptr<PackProfile> m_components;
    std::unique_ptr<ModFolderModel> m_loader_mod_list;
    std::unique_ptr<ModFolderModel> m_core_mod_list;
    std::unique_ptr<ModFolderModel> m_nil_mod_list;
    std::unique_ptr<ResourcePackFolderModel> m_resource_pack_list;
    std::unique_ptr<ShaderPackFolderModel> m_shader_pack_list;
    std::unique_ptr<TexturePackFolderModel> m_texture_pack_list;
    std::unique_ptr<DataPackFolderModel> m_data_pack_list;
    std::unique_ptr<WorldList> m_world_list;
    std::shared_ptr<RuntimeLaunch> m_runtimeLaunch;
    bool m_warmLaunchRequested = false;
    bool m_plainLaunchRequested = false;
    bool m_openLaunchRequested = false;
    std::shared_ptr<Sandbox::BoxSession> m_boxSession;
    bool m_ranPlain = false;
    bool m_fullFileCheckRequested = false;
    int m_filesReplaced = 0;
};
