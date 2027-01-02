project(application)

################################ FILES ################################

######## Sources and headers ########

set(CORE_SOURCES
    # LOGIC - Base classes and infrastructure
    BaseVersionList.h
    BaseVersionList.cpp
    InstanceList.h
    InstanceList.cpp
    InstanceTask.h
    InstanceTask.cpp
    LoggedProcess.h
    LoggedProcess.cpp
    MessageLevel.cpp
    MessageLevel.h
    BaseVersion.h
    BaseInstance.h
    BaseInstance.cpp
    InstanceDirUpdate.h
    InstanceDirUpdate.cpp
    NullInstance.h
    MMCZip.h
    MMCZip.cpp
    archive/ArchiveReader.cpp
    archive/ArchiveReader.h
    archive/ArchiveRules.cpp
    archive/ArchiveRules.h
    archive/ArchiveWriter.cpp
    archive/ArchiveWriter.h
    archive/Staging.cpp
    archive/Staging.h
    archive/ZipAgain.cpp
    archive/ZipAgain.h
    archive/Unpack.cpp
    archive/Unpack.h
    archive/ExportTree.cpp
    archive/ExportTree.h
    archive/ExportToZipTask.cpp
    archive/ExportToZipTask.h
    archive/ExtractZipTask.cpp
    archive/ExtractZipTask.h
    StringUtils.h
    StringUtils.cpp
    RuntimeContext.h
    PSaveFile.h
    EnumWrapper.h

    # Basic instance manipulation tasks (derived from InstanceTask)
    InstanceCopyPrefs.h
    InstanceCopyPrefs.cpp
    InstanceCopyTask.h
    InstanceCopyTask.cpp
    PlayStats.h
    PlayStats.cpp
    InstanceCfgRules.h
    InstanceCfgRules.cpp
    SecretScan.h
    SecretScan.cpp
    PrivateServers.h
    PrivateServers.cpp
    ExportSift.h
    ExportSift.cpp
    InstanceImportTask.h
    InstanceImportTask.cpp

    # Resource downloading task
    ResourceDownloadTask.h
    ResourceDownloadTask.cpp

    # Use tracking separate from memory management
    Usable.h

    # Prefix tree where node names are strings between separators
    SeparatorPrefixTree.h

    # String filters
    Filter.h

    # JSON parsing helpers
    Json.h
    Json.cpp

    FileSystem.h
    FileSystem.cpp

    # Pages that strangers wrote, for Qt's own text
    WebAddress.h
    CleanHtml.h
    CleanHtml.cpp

    # File names and folders that somebody else wrote down
    SafeNames.h
    SafeNames.cpp

    # Portal starting itself again
    Restart.h
    Restart.cpp
    SystemWords.h
    $<$<PLATFORM_ID:Linux>:LinuxDesktop.cpp>
    LinuxDesktop.h

    # Damaged settings files are copied aside before anything writes over them
    KeptFile.h
    KeptFile.cpp
    SetAside.h
    SetAside.cpp

    # Sign-ins and keys, sealed for the Windows user
    SealedStore.h
    SealedStore.cpp

    Result.h
    Handle.h

    # RW lock protected map
    RWStorage.h

    # a smart pointer wrapper intended for safer use with Qt signal/slot mechanisms
    QObjectPtr.h

    # Compression support
    GZip.h
    GZip.cpp

    # Command line parameter parsing
    Commandline.h
    Commandline.cpp

    # Version number string support
    Version.h
    Version.cpp

    # Time
    MMCTime.h
    MMCTime.cpp

    # Assertion helper
    AssertHelpers.h
)
if (UNIX AND NOT CYGWIN)
    set(CORE_SOURCES
    ${CORE_SOURCES}

    # LibraryUtils
    LibraryUtils.h
    LibraryUtils.cpp
    )
endif()

set(NET_SOURCES
    # network stuffs
    net/ByteArraySink.h
    net/ChecksumValidator.h
    net/ContentCache.cpp
    net/ContentCache.h
    net/ContentPoolDedupTask.cpp
    net/ContentPoolDedupTask.h
    net/DummySink.h
    net/FileSink.cpp
    net/FileSink.h
    net/HttpMetaCache.cpp
    net/HttpMetaCache.h
    net/MetaCacheSink.cpp
    net/MetaCacheSink.h
    net/Logging.h
    net/Logging.cpp
    net/NetJob.cpp
    net/NetJob.h
    net/NetUtils.h
    net/PasteUpload.cpp
    net/PasteUpload.h
    net/Sink.h
    net/SizeValidator.h
    net/Validator.h
    net/HeaderProxy.h
    net/RawHeaderProxy.h
    net/ApiHeaderProxy.h
    net/NetworkAccess.h
    net/ApiRequest.h
    net/Online.cpp
    net/Online.h
    net/LineCheck.cpp
    net/LineCheck.h
    net/MakeWay.cpp
    net/MakeWay.h
    net/SpeedLimit.cpp
    net/SpeedLimit.h
    net/Request.cpp
    net/Request.h
    net/RPCSink.h
    net/RangeSink.cpp
    net/RangeSink.h
    net/ResumableSink.cpp
    net/ResumableSink.h
)

# Game launch logic
set(LAUNCH_SOURCES
    launch/steps/CheckJava.cpp
    launch/steps/CheckJava.h
    launch/steps/LookupServerAddress.cpp
    launch/steps/LookupServerAddress.h
    launch/steps/LaunchCommand.cpp
    launch/steps/LaunchCommand.h
    launch/steps/TextPrint.cpp
    launch/steps/TextPrint.h
    launch/steps/QuitAfterGameStop.cpp
    launch/steps/QuitAfterGameStop.h
    launch/steps/PrintServers.cpp
    launch/steps/PrintServers.h
    launch/LaunchStep.cpp
    launch/LaunchStep.h
    launch/LaunchTask.cpp
    launch/LaunchTask.h
    launch/LogModel.cpp
    launch/LogModel.h
    launch/TaskStepWrapper.cpp
    launch/TaskStepWrapper.h
    logs/GameLogText.cpp
    logs/GameLogText.h
    logs/LogParser.cpp
    logs/LogParser.h
    logs/CrashAnalyzer.cpp
    logs/CrashAnalyzer.h
)

# Old update system
set(UPDATE_SOURCES
    updater/ExternalUpdater.h
)

set(MAC_UPDATE_SOURCES
    updater/MacSparkleUpdater.h
    updater/MacSparkleUpdater.mm
)

set(PRISM_UPDATE_SOURCES
    updater/PrismExternalUpdater.h
    updater/PrismExternalUpdater.cpp
)

# Backend for the news bar... there's usually no news.
set(NEWS_SOURCES
    # News System
    news/NewsChecker.h
    news/NewsChecker.cpp
    news/NewsEntry.h
    news/NewsEntry.cpp
)

# Icon interface
set(ICONS_SOURCES
    # Icons System and related code
    icons/IconUtils.h
    icons/IconUtils.cpp
)

# Support for Minecraft instances and launch
set(MINECRAFT_SOURCES

    # Logging
    minecraft/Logging.h
    minecraft/Logging.cpp

    # Minecraft support
    minecraft/auth/AccountData.cpp
    minecraft/auth/AccountData.h
    minecraft/auth/AccountList.cpp
    minecraft/auth/AccountList.h
    minecraft/auth/AuthSession.cpp
    minecraft/auth/AuthSession.h
    minecraft/auth/AuthStep.h
    minecraft/auth/MinecraftAccount.cpp
    minecraft/auth/MinecraftAccount.h
    minecraft/auth/Parsers.cpp
    minecraft/auth/Parsers.h

    minecraft/auth/AuthFlow.cpp
    minecraft/auth/AuthFlow.h

    minecraft/auth/steps/EntitlementsStep.cpp
    minecraft/auth/steps/EntitlementsStep.h
    minecraft/auth/steps/GetSkinStep.cpp
    minecraft/auth/steps/GetSkinStep.h
    minecraft/auth/steps/LauncherLoginStep.cpp
    minecraft/auth/steps/LauncherLoginStep.h
    minecraft/auth/steps/MinecraftProfileStep.cpp
    minecraft/auth/steps/MinecraftProfileStep.h
    minecraft/auth/steps/MSADeviceCodeStep.cpp
    minecraft/auth/steps/MSADeviceCodeStep.h
    minecraft/auth/steps/MSAStep.cpp
    minecraft/auth/steps/MSAStep.h
    minecraft/auth/steps/XboxAuthorizationStep.cpp
    minecraft/auth/steps/XboxAuthorizationStep.h
    minecraft/auth/steps/XboxUserStep.cpp
    minecraft/auth/steps/XboxUserStep.h

    minecraft/update/AssetUpdateTask.h
    minecraft/update/AssetUpdateTask.cpp
    minecraft/update/LegacyFMLLibrariesTask.cpp
    minecraft/update/LegacyFMLLibrariesTask.h
    minecraft/update/FoldersTask.cpp
    minecraft/update/FoldersTask.h
    minecraft/update/LibrariesTask.cpp
    minecraft/update/LibrariesTask.h
    minecraft/update/FileCheckTask.cpp
    minecraft/update/FileCheckTask.h
    minecraft/update/GameFiles.cpp
    minecraft/update/GameFiles.h

    minecraft/launch/BackupWorlds.cpp
    minecraft/launch/BackupWorlds.h
    minecraft/launch/ClaimAccount.cpp
    minecraft/launch/ClaimAccount.h
    minecraft/launch/CreateGameFolders.cpp
    minecraft/launch/CreateGameFolders.h
    minecraft/launch/EnsureAvailableMemory.cpp
    minecraft/launch/EnsureAvailableMemory.h
    minecraft/launch/EnsureOfflineLibraries.cpp
    minecraft/launch/EnsureOfflineLibraries.h
    minecraft/launch/ModMinecraftJar.cpp
    minecraft/launch/ModMinecraftJar.h
    minecraft/launch/ExtractNatives.cpp
    minecraft/launch/ExtractNatives.h
    minecraft/launch/KeepWorlds.cpp
    minecraft/launch/KeepWorlds.h
    minecraft/launch/LauncherPartLaunch.cpp
    minecraft/launch/LauncherPartLaunch.h
    minecraft/launch/MinecraftTarget.cpp
    minecraft/launch/MinecraftTarget.h
    minecraft/launch/PrintInstanceInfo.cpp
    minecraft/launch/PrintInstanceInfo.h
    minecraft/launch/RuntimePrepare.cpp
    minecraft/launch/RuntimePrepare.h
    minecraft/launch/ReconstructAssets.cpp
    minecraft/launch/ReconstructAssets.h
    minecraft/launch/ScanModFolders.cpp
    minecraft/launch/ScanModFolders.h
    minecraft/launch/VerifyJavaInstall.cpp
    minecraft/launch/VerifyJavaInstall.h
    minecraft/launch/AutoInstallJava.cpp
    minecraft/launch/AutoInstallJava.h

    minecraft/GradleSpecifier.h
    minecraft/MinecraftInstance.cpp
    minecraft/MinecraftInstance.h
    minecraft/LaunchProfile.cpp
    minecraft/LaunchProfile.h
    minecraft/Component.cpp
    minecraft/Component.h
    minecraft/PackProfile.cpp
    minecraft/FolderSwap.cpp
    minecraft/FolderSwap.h
    minecraft/PlayersFiles.cpp
    minecraft/PlayersFiles.h
    modconfig/ConfigFile.cpp
    modconfig/ConfigFile.h
    modconfig/ModSettings.cpp
    modconfig/ModSettings.h
    packsource/GitHubAsk.cpp
    packsource/GitHubAsk.h
    packsource/GitHubPacks.cpp
    packsource/GitHubPacks.h
    packsource/PackPieces.cpp
    packsource/PackPieces.h
    packsource/PackPiecesTask.cpp
    packsource/PackPiecesTask.h
    minecraft/InstanceReady.cpp
    minecraft/InstanceReady.h
    minecraft/PackProfile.h
    minecraft/ComponentUpdateTask.cpp
    minecraft/ComponentUpdateTask.h
    minecraft/MinecraftLoadAndCheck.h
    minecraft/MinecraftLoadAndCheck.cpp
    minecraft/MojangVersionFormat.cpp
    minecraft/MojangVersionFormat.h
    minecraft/Rule.cpp
    minecraft/Rule.h
    minecraft/OneSixVersionFormat.cpp
    minecraft/OneSixVersionFormat.h
    minecraft/ParseUtils.cpp
    minecraft/ParseUtils.h
    minecraft/ProfileUtils.cpp
    minecraft/ProfileUtils.h
    minecraft/ShortcutUtils.cpp
    minecraft/ShortcutUtils.h
    minecraft/Library.cpp
    minecraft/Library.h
    minecraft/MojangDownloadInfo.h
    minecraft/VanillaInstanceCreationTask.cpp
    minecraft/VanillaInstanceCreationTask.h
    minecraft/VersionFile.cpp
    minecraft/VersionFile.h
    minecraft/VersionFilterData.h
    minecraft/VersionFilterData.cpp
    minecraft/NbtText.h
    minecraft/NbtText.cpp
    minecraft/ServersDat.h
    minecraft/ServersDat.cpp
    minecraft/VisitServers.h
    minecraft/VisitServers.cpp
    minecraft/World.h
    minecraft/World.cpp
    minecraft/WorldFiles.h
    minecraft/WorldBackup.h
    minecraft/WorldBackup.cpp
    minecraft/WorldEdit.h
    minecraft/WorldEdit.cpp
    shots/ShotBook.h
    shots/ShotBook.cpp
    shots/ShotLog.h
    shots/ShotLog.cpp
    minecraft/WorldList.h
    minecraft/WorldList.cpp
    minecraft/WorldTasks.h
    minecraft/WorldTasks.cpp
    minecraft/ModLoaderType.h
    minecraft/ModLoaderType.cpp

    minecraft/mod/MetadataHandler.h
    minecraft/mod/Mod.h
    minecraft/mod/Mod.cpp
    minecraft/mod/ModDetails.h
    minecraft/mod/ModFolderModel.h
    minecraft/mod/ModFolderModel.cpp
    minecraft/mod/ModGroups.h
    minecraft/mod/ModGroups.cpp
    minecraft/mod/ModLoadouts.h
    minecraft/mod/ModLoadouts.cpp
    minecraft/mod/ModUpdateBackup.h
    minecraft/mod/ModUpdateBackup.cpp
    minecraft/mod/Resource.h
    minecraft/mod/Resource.cpp
    minecraft/mod/ResourceFolderModel.h
    minecraft/mod/ResourceFolderModel.cpp
    minecraft/mod/DataPack.h
    minecraft/mod/DataPack.cpp
    minecraft/mod/DataPackFolderModel.h
    minecraft/mod/DataPackFolderModel.cpp
    minecraft/mod/ResourcePack.h
    minecraft/mod/ResourcePack.cpp
    minecraft/mod/ResourcePackFolderModel.h
    minecraft/mod/ResourcePackFolderModel.cpp
    minecraft/mod/TexturePack.h
    minecraft/mod/TexturePack.cpp
    minecraft/mod/ShaderPack.h
    minecraft/mod/ShaderPack.cpp
    minecraft/mod/WorldSave.h
    minecraft/mod/WorldSave.cpp
    minecraft/mod/TexturePackFolderModel.h
    minecraft/mod/TexturePackFolderModel.cpp
    minecraft/mod/ShaderPackFolderModel.h
    minecraft/mod/ShaderPackFolderModel.cpp
    minecraft/mod/tasks/ResourceFolderLoadTask.h
    minecraft/mod/tasks/ResourceFolderLoadTask.cpp
    minecraft/mod/tasks/LocalModParseTask.h
    minecraft/mod/tasks/LocalModParseTask.cpp
    minecraft/mod/tasks/LocalResourceUpdateTask.h
    minecraft/mod/tasks/LocalResourceUpdateTask.cpp
    minecraft/mod/tasks/LocalDataPackParseTask.h
    minecraft/mod/tasks/LocalDataPackParseTask.cpp
    minecraft/mod/tasks/LocalTexturePackParseTask.h
    minecraft/mod/tasks/LocalTexturePackParseTask.cpp
    minecraft/mod/tasks/LocalShaderPackParseTask.h
    minecraft/mod/tasks/LocalShaderPackParseTask.cpp
    minecraft/mod/tasks/LocalWorldSaveParseTask.h
    minecraft/mod/tasks/LocalWorldSaveParseTask.cpp
    minecraft/mod/tasks/LocalResourceParse.h
    minecraft/mod/tasks/LocalResourceParse.cpp
    minecraft/mod/tasks/GetModDependenciesTask.h
    minecraft/mod/tasks/GetModDependenciesTask.cpp

    # Assets
    minecraft/AssetsUtils.h
    minecraft/AssetsUtils.cpp

    # Minecraft skins
    minecraft/skins/SkinRequests.cpp
    minecraft/skins/SkinRequests.h
    minecraft/skins/SkinModel.cpp
    minecraft/skins/SkinModel.h
    minecraft/skins/SkinList.cpp
    minecraft/skins/SkinList.h

    minecraft/Agent.h)

# Portal Runtime: the performance layer (JVM flags, mod layer, GPU, process tuning, launch timeline)
set(RUNTIME_SOURCES
    minecraft/AgentWorld.cpp
    minecraft/AgentWorld.h
    minecraft/RuntimeLaunch.cpp
    minecraft/RuntimeLaunch.h
    minecraft/runtime/AgentJar.cpp
    minecraft/runtime/AgentJar.h
    minecraft/runtime/Benchmark.cpp
    minecraft/runtime/Benchmark.h
    minecraft/runtime/BisectPlanner.cpp
    minecraft/runtime/BisectPlanner.h
    minecraft/runtime/GpuAdapters.cpp
    minecraft/runtime/GpuAdapters.h
    minecraft/runtime/GpuPreference.cpp
    minecraft/runtime/GpuPreference.h
    minecraft/runtime/JvmFlags.cpp
    minecraft/runtime/JvmFlags.h
    minecraft/runtime/JvmPolicy.cpp
    minecraft/runtime/JvmPolicy.h
    minecraft/runtime/LaunchStore.cpp
    minecraft/runtime/LaunchStore.h
    minecraft/runtime/LaunchTimeline.cpp
    minecraft/runtime/LaunchTimeline.h
    minecraft/runtime/LoaderInjection.cpp
    minecraft/runtime/LoaderInjection.h
    minecraft/runtime/LoaderNeeds.cpp
    minecraft/runtime/LoaderNeeds.h
    minecraft/runtime/McVersion.cpp
    minecraft/runtime/McVersion.h
    minecraft/runtime/ModCheck.cpp
    minecraft/runtime/ModCheck.h
    minecraft/runtime/ModResolver.cpp
    minecraft/runtime/ModResolver.h
    minecraft/runtime/ModTable.cpp
    minecraft/runtime/ModTable.h
    minecraft/runtime/ModrinthClient.cpp
    minecraft/runtime/ModrinthClient.h
    minecraft/runtime/ModrinthSource.cpp
    minecraft/runtime/ModrinthSource.h
    minecraft/runtime/ProcessTuning.cpp
    minecraft/runtime/ProcessTuning.h
    minecraft/runtime/Registry.cpp
    minecraft/runtime/Registry.h
    minecraft/runtime/RuntimeTypes.cpp
    minecraft/runtime/RuntimeTypes.h
)

# the screenshots feature
set(SCREENSHOTS_SOURCES
    screenshots/Screenshot.h
    screenshots/ImgurAPI.h
    screenshots/ImgurAPI.cpp
)

set(TASKS_SOURCES
    # Tasks
    tasks/Task.h
    tasks/Task.cpp
    tasks/ConcurrentTask.h
    tasks/ConcurrentTask.cpp
    tasks/WorkerTask.h
    tasks/WorkerTask.cpp
    Leaving.h
    Leaving.cpp
    tasks/SequentialTask.h
    tasks/SequentialTask.cpp
    tasks/MultipleOptionsTask.h
    tasks/MultipleOptionsTask.cpp
)

set(SETTINGS_SOURCES
    # Settings
    settings/INIFile.cpp
    settings/INIFile.h
    settings/InstanceDirList.h
    settings/INISettingsObject.cpp
    settings/INISettingsObject.h
    settings/OverrideSetting.cpp
    settings/OverrideSetting.h
    settings/PassthroughSetting.cpp
    settings/PassthroughSetting.h
    settings/Setting.cpp
    settings/Setting.h
    settings/SettingsObject.cpp
    settings/SettingsObject.h
)

set(JAVA_SOURCES
    java/JavaChecker.h
    java/JavaChecker.cpp
    java/JavaInstall.h
    java/JavaInstall.cpp
    java/JavaInstallList.h
    java/JavaInstallList.cpp
    java/JavaUtils.h
    java/JavaUtils.cpp
    java/ThreadDump.h
    java/ThreadDump.cpp
    java/JavaVersion.h
    java/JavaVersion.cpp

    java/JavaCare.h
    java/JavaCare.cpp
    java/JavaMetadata.h
    java/JavaMetadata.cpp
    java/download/ArchiveDownloadTask.cpp
    java/download/ArchiveDownloadTask.h
    java/download/ManifestDownloadTask.cpp
    java/download/ManifestDownloadTask.h
    java/download/PlaceJava.h
    java/download/SymlinkTask.cpp
    java/download/SymlinkTask.h

    ui/java/InstallJavaDialog.h
    ui/java/InstallJavaDialog.cpp
    ui/java/VersionList.h
    ui/java/VersionList.cpp
)

set(TRANSLATIONS_SOURCES
    translations/TranslationsModel.h
    translations/TranslationsModel.cpp
    translations/POTranslator.h
    translations/POTranslator.cpp
    translations/WaitingTranslator.h
)

set(TOOLS_SOURCES
    # Tools
    tools/BaseExternalTool.cpp
    tools/BaseExternalTool.h
    tools/BaseProfiler.cpp
    tools/BaseProfiler.h
    tools/JProfiler.cpp
    tools/JProfiler.h
    tools/JVisualVM.cpp
    tools/JVisualVM.h
    tools/GenericProfiler.cpp
    tools/GenericProfiler.h
)

set(META_SOURCES
    # Metadata sources
    meta/JsonFormat.cpp
    meta/JsonFormat.h
    meta/BaseEntity.cpp
    meta/BaseEntity.h
    meta/VersionList.cpp
    meta/VersionList.h
    meta/Version.cpp
    meta/Version.h
    meta/Index.cpp
    meta/Index.h
)

set(API_SOURCES
    modplatform/ModIndex.h
    modplatform/ModIndex.cpp
    modplatform/ResourceType.h
    modplatform/ResourceType.cpp

    modplatform/ResourceAPI.h
    modplatform/ResourceAPI.cpp

    modplatform/EnsureMetadataTask.h
    modplatform/EnsureMetadataTask.cpp

    modplatform/CheckUpdateTask.h

    modplatform/PackUpdateChecker.h
    modplatform/PackUpdateChecker.cpp

    modplatform/ManagedPackUpdateTask.h
    modplatform/ManagedPackUpdateTask.cpp

    modplatform/flame/FlameAPI.h
    modplatform/flame/FlameAPI.cpp
    modplatform/flame/FlamePackIndex.h
    modplatform/flame/FlamePackIndex.cpp
    modplatform/modrinth/ModrinthAPI.h
    modplatform/modrinth/ModrinthAPI.cpp
    modplatform/helpers/HashUtils.h
    modplatform/helpers/HashUtils.cpp
    modplatform/helpers/OverrideUtils.h
    modplatform/helpers/OverrideUtils.cpp

    modplatform/helpers/ExportToModList.h
    modplatform/helpers/ExportToModList.cpp
)

set(FTB_SOURCES
    modplatform/legacy_ftb/PackFetchTask.h
    modplatform/legacy_ftb/PackFetchTask.cpp
    modplatform/legacy_ftb/PackInstallTask.h
    modplatform/legacy_ftb/PackInstallTask.cpp
    modplatform/legacy_ftb/PrivatePackManager.h
    modplatform/legacy_ftb/PrivatePackManager.cpp

    modplatform/legacy_ftb/PackHelpers.h

    modplatform/import_ftb/PackInstallTask.h
    modplatform/import_ftb/PackInstallTask.cpp
    modplatform/import_ftb/PackHelpers.h
    modplatform/import_ftb/PackHelpers.cpp

    modplatform/PackRecord.h
    modplatform/PackRecord.cpp
    modplatform/import_launchers/LauncherScanner.h
    modplatform/import_launchers/LauncherScanner.cpp
    modplatform/import_launchers/LauncherImportTask.h
    modplatform/import_launchers/LauncherImportTask.cpp

    modplatform/ftb/FTBPackInstallTask.h
    modplatform/ftb/FTBPackInstallTask.cpp
    modplatform/ftb/FTBPackManifest.h
    modplatform/ftb/FTBPackManifest.cpp
)

set(FLAME_SOURCES
    # Flame
    modplatform/flame/FlameModIndex.cpp
    modplatform/flame/FlameModIndex.h
    modplatform/flame/PackManifest.h
    modplatform/flame/PackManifest.cpp
    modplatform/flame/FileResolvingTask.h
    modplatform/flame/FileResolvingTask.cpp
    modplatform/flame/FlameCheckUpdate.cpp
    modplatform/flame/FlameCheckUpdate.h
    modplatform/flame/FlameInstanceCreationTask.h
    modplatform/flame/FlameInstanceCreationTask.cpp
    modplatform/flame/FlamePackExportTask.h
    modplatform/flame/FlamePackExportTask.cpp
)

set(MODRINTH_SOURCES
    modplatform/modrinth/ModrinthPackIndex.cpp
    modplatform/modrinth/ModrinthPackIndex.h
    modplatform/modrinth/ModrinthCheckUpdate.cpp
    modplatform/modrinth/ModrinthCheckUpdate.h
    modplatform/modrinth/ModrinthInstanceCreationTask.cpp
    modplatform/modrinth/ModrinthInstanceCreationTask.h
    modplatform/modrinth/ModrinthPackExportTask.cpp
    modplatform/modrinth/ModrinthPackExportTask.h
    modplatform/modrinth/shared/ModrinthSharedApi.cpp
    modplatform/modrinth/shared/ModrinthSharedApi.h
    modplatform/modrinth/shared/ModrinthSharedAttachment.cpp
    modplatform/modrinth/shared/ModrinthSharedAttachment.h
    modplatform/modrinth/shared/ModrinthSharedJoinTask.cpp
    modplatform/modrinth/shared/ModrinthSharedJoinTask.h
    modplatform/modrinth/shared/ModrinthSharedPublishTask.cpp
    modplatform/modrinth/shared/ModrinthSharedPublishTask.h
    modplatform/modrinth/shared/PackQuestion.cpp
    modplatform/modrinth/shared/PackQuestion.h
    modplatform/modrinth/shared/ModrinthSharedSettle.cpp
    modplatform/modrinth/shared/ModrinthSharedSettle.h
    modplatform/modrinth/shared/ModrinthSharedSyncTask.cpp
    modplatform/modrinth/shared/ModrinthSharedSyncTask.h
    modplatform/modrinth/shared/ModrinthSharedTurn.cpp
    modplatform/modrinth/shared/ModrinthSharedTurn.h
    modplatform/modrinth/shared/ModrinthFriends.cpp
    modplatform/modrinth/shared/ModrinthFriends.h
    modplatform/modrinth/shared/ModrinthJoinFlow.cpp
    modplatform/modrinth/shared/ModrinthJoinFlow.h
    modplatform/modrinth/shared/ModrinthSignInAnswer.cpp
    modplatform/modrinth/shared/ModrinthSignInAnswer.h
    modplatform/modrinth/shared/ModrinthSignInSeal.cpp
    modplatform/modrinth/shared/ModrinthSignInSeal.h
    modplatform/modrinth/shared/ModrinthSignInTask.cpp
    modplatform/modrinth/shared/ModrinthSignInTask.h
    updater/ForkUpdater.cpp
    updater/ForkUpdater.h
    updater/UpdateManifest.h
    updater/UpdateTagFilter.h
    # The launcher's own updates, through the update engine (see tools/dev/INSTALLER.md)
    updater/SelfUpdate.cpp
    updater/SelfUpdate.h
    updater/SelfUpdatePort.cpp
    updater/SelfUpdatePort.h
    updater/SelfUpdateLab.cpp
    updater/SelfUpdateLab.h
    updater/SelfUpdateService.cpp
    updater/SelfUpdateService.h
    updater/WhatsNew.cpp
    updater/WhatsNew.h
    updater/UpdateSettings.cpp
    updater/UpdateSettings.h
)

set(PACKWIZ_SOURCES
    modplatform/packwiz/Packwiz.h
    modplatform/packwiz/Packwiz.cpp
)


set(TECHNIC_SOURCES
    modplatform/technic/SingleZipPackInstallTask.h
    modplatform/technic/SingleZipPackInstallTask.cpp
    modplatform/technic/SolderPackInstallTask.h
    modplatform/technic/SolderPackInstallTask.cpp
    modplatform/technic/SolderPackManifest.h
    modplatform/technic/SolderPackManifest.cpp
    modplatform/technic/TechnicPackProcessor.h
    modplatform/technic/TechnicPackProcessor.cpp
)

set(ATLAUNCHER_SOURCES
    modplatform/atlauncher/ATLPackIndex.cpp
    modplatform/atlauncher/ATLPackIndex.h
    modplatform/atlauncher/ATLPackInstallTask.cpp
    modplatform/atlauncher/ATLPackInstallTask.h
    modplatform/atlauncher/ATLPackManifest.cpp
    modplatform/atlauncher/ATLPackManifest.h
    modplatform/atlauncher/ATLShareCode.cpp
    modplatform/atlauncher/ATLShareCode.h
)

set(LINKEXE_SOURCES
    console/WindowsConsole.h
    console/WindowsConsole.cpp

    filelink/FileLink.h
    filelink/FileLink.cpp
    FileSystem.h
    FileSystem.cpp
    Result.h
    StringUtils.h
    StringUtils.cpp
    WebAddress.h
    DesktopServices.h
    DesktopServices.cpp
)

set(PRISMUPDATER_SOURCES
    updater/UpdateManifest.h
    updater/UpdateTagFilter.h
    updater/AppImageFile.h
    updater/AppImageFile.cpp
    updater/prismupdater/PrismUpdater.h
    updater/prismupdater/PrismUpdater.cpp
    updater/prismupdater/UpdaterDialogs.h
    updater/prismupdater/UpdaterDialogs.cpp
    updater/prismupdater/GitHubRelease.h
    updater/prismupdater/GitHubRelease.cpp

    Json.h
    Json.cpp
    FileSystem.h
    FileSystem.cpp
    StringUtils.h
    StringUtils.cpp
    DesktopServices.h
    DesktopServices.cpp
    Version.h
    Version.cpp
    Markdown.h
    Markdown.cpp
    MediaUtils.h
    MediaUtils.cpp

    # Zip
    MMCZip.h
    MMCZip.cpp
    SafeNames.h
    SafeNames.cpp
    archive/ArchiveReader.cpp
    archive/ArchiveReader.h
    archive/ArchiveRules.cpp
    archive/ArchiveRules.h
    archive/ArchiveWriter.cpp
    archive/ArchiveWriter.h
    archive/Staging.cpp
    archive/Staging.h
    archive/Unpack.cpp
    archive/Unpack.h

    # Time
    MMCTime.h
    MMCTime.cpp

    net/ByteArraySink.h
    net/ChecksumValidator.h
    net/FileSink.cpp
    net/FileSink.h
    net/HttpMetaCache.cpp
    net/HttpMetaCache.h
    net/Logging.h
    net/Logging.cpp
    net/Request.cpp
    net/Request.h
    net/NetJob.cpp
    net/NetJob.h
    net/NetUtils.h
    net/Sink.h
    net/Validator.h
    net/HeaderProxy.h
    net/NetworkAccess.h
    net/RawHeaderProxy.h

    WebAddress.h
    CleanHtml.h
    CleanHtml.cpp
    ui/widgets/PageTextView.h
    ui/widgets/PageTextView.cpp
    ui/dialogs/ProgressDialog.cpp
    ui/dialogs/ProgressDialog.h
    ui/widgets/SubTaskProgressBar.h
    ui/widgets/SubTaskProgressBar.cpp
)

if(WIN32)
    set(PRISMUPDATER_SOURCES
        console/WindowsConsole.h
        console/WindowsConsole.cpp
        ${PRISMUPDATER_SOURCES}
    )
endif()

######## Logging categories ########

ecm_qt_declare_logging_category(CORE_SOURCES
    HEADER Logging.h
    IDENTIFIER authCredentials
    CATEGORY_NAME "launcher.auth.credentials"
    DEFAULT_SEVERITY Warning
    DESCRIPTION "Secrets and credentials for debugging purposes"
    EXPORT "${Launcher_Name}"
)

ecm_qt_export_logging_category(
    IDENTIFIER instanceProfileC
    CATEGORY_NAME "launcher.instance.profile"
    DEFAULT_SEVERITY Debug
    DESCRIPTION "Profile actions"
    EXPORT "${Launcher_Name}"
)

ecm_qt_export_logging_category(
    IDENTIFIER instanceProfileResolveC
    CATEGORY_NAME "launcher.instance.profile.resolve"
    DEFAULT_SEVERITY Debug
    DESCRIPTION "Profile component resolusion actions"
    EXPORT "${Launcher_Name}"
)

ecm_qt_export_logging_category(
    IDENTIFIER taskLogC
    CATEGORY_NAME "launcher.task"
    DEFAULT_SEVERITY Debug
    DESCRIPTION "Task actions"
    EXPORT "${Launcher_Name}"
)

ecm_qt_export_logging_category(
    IDENTIFIER taskNetLogC
    CATEGORY_NAME "launcher.task.net"
    DEFAULT_SEVERITY Debug
    DESCRIPTION "Task network action"
    EXPORT "${Launcher_Name}"
)

ecm_qt_export_logging_category(
    IDENTIFIER taskDownloadLogC
    CATEGORY_NAME "launcher.task.net.download"
    DEFAULT_SEVERITY Debug
    DESCRIPTION "Task network download actions"
    EXPORT "${Launcher_Name}"
)
ecm_qt_export_logging_category(
    IDENTIFIER taskUploadLogC
    CATEGORY_NAME "launcher.task.net.upload"
    DEFAULT_SEVERITY Debug
    DESCRIPTION "Task network upload actions"
    EXPORT "${Launcher_Name}"
)

ecm_qt_export_logging_category(
    IDENTIFIER taskMetaCacheLogC
    CATEGORY_NAME "launcher.task.net.metacache"
    DEFAULT_SEVERITY Debug
    DESCRIPTION "task network meta-cache actions"
    EXPORT "${Launcher_Name}"
)

ecm_qt_export_logging_category(
    IDENTIFIER taskHttpMetaCacheLogC
    CATEGORY_NAME "launcher.task.net.metacache.http"
    DEFAULT_SEVERITY Debug
    DESCRIPTION "task network http meta-cache actions"
    EXPORT "${Launcher_Name}"
)



if(KDE_INSTALL_LOGGINGCATEGORIESDIR)  # only install if there is a standard path for this
    ecm_qt_install_logging_categories(
        EXPORT "${Launcher_Name}"
        DESTINATION "${KDE_INSTALL_LOGGINGCATEGORIESDIR}"
    )
endif()

################################ COMPILE ################################

# settings sync: the engine (minecraft/sync, the files up to SyncValues) and the launcher's side of it
set(SYNC_SOURCES
    minecraft/sync/OptionsDocument.cpp
    minecraft/sync/SyncAccount.cpp
    minecraft/sync/SyncAccount.h
    minecraft/sync/OptionsDocument.h
    minecraft/sync/SettingsSync.cpp
    minecraft/sync/SettingsSync.h
    minecraft/sync/SyncDisplay.cpp
    minecraft/sync/SyncDisplay.h
    minecraft/sync/SyncEngine.cpp
    minecraft/sync/SyncEngine.h
    minecraft/sync/SyncRules.cpp
    minecraft/sync/SyncRules.h
    minecraft/sync/SyncStore.cpp
    minecraft/sync/SyncStore.h
    minecraft/sync/SyncTypes.h
    minecraft/sync/SyncValues.cpp
    minecraft/sync/SyncValues.h
    minecraft/sync/SyncLaunchStep.cpp
    minecraft/sync/SyncLaunchStep.h
    minecraft/sync/SyncServerList.cpp
    minecraft/sync/SyncServerList.h
    minecraft/sync/SyncService.cpp
    minecraft/sync/SyncService.h
    ui/shell/GameWay.cpp
    ui/shell/GameWay.h
    ui/shell/OptionsFollow.cpp
    ui/shell/OptionsFollow.h
    ui/shell/OnlyHere.cpp
    ui/shell/OnlyHere.h
    ui/shell/PackShelf.cpp
    ui/shell/PackShelf.h
    ui/shell/WardrobeFollow.cpp
    ui/shell/WardrobeFollow.h
    ui/shell/SyncBackend.cpp
    ui/shell/SyncBackend.h
)

set(LOGIC_SOURCES
    ${CORE_SOURCES}
    ${NET_SOURCES}
    ${LAUNCH_SOURCES}
    ${UPDATE_SOURCES}
    ${NEWS_SOURCES}
    ${MINECRAFT_SOURCES}
    ${RUNTIME_SOURCES}
    ${SCREENSHOTS_SOURCES}
    ${TASKS_SOURCES}
    ${SETTINGS_SOURCES}
    ${JAVA_SOURCES}
    ${TRANSLATIONS_SOURCES}
    ${TOOLS_SOURCES}
    ${META_SOURCES}
    ${ICONS_SOURCES}
    ${API_SOURCES}
    ${FTB_SOURCES}
    ${FLAME_SOURCES}
    ${MODRINTH_SOURCES}
    ${PACKWIZ_SOURCES}
    ${TECHNIC_SOURCES}
    ${ATLAUNCHER_SOURCES}
    ${SYNC_SOURCES}
)

if(APPLE AND Launcher_ENABLE_UPDATER)
    set (LOGIC_SOURCES ${LOGIC_SOURCES} ${MAC_UPDATE_SOURCES})
else()
    set (LOGIC_SOURCES ${LOGIC_SOURCES} ${PRISM_UPDATE_SOURCES})
endif()

SET(LAUNCHER_SOURCES
    # Application base
    Application.h
    Application.cpp
    StartupGuard.h
    StartupGuard.cpp
    DataMigrationTask.h
    DataMigrationTask.cpp
    ApplicationMessage.h
    ApplicationMessage.cpp
    SysInfo.h
    SysInfo.cpp
    HardwareInfo.cpp
    HardwareInfo.h

    # console utils
    console/Console.h

    # Answering a terminal
    cli/CliCommand.cpp
    cli/CliCommand.h
    cli/CliLibrary.cpp
    cli/CliLibrary.h
    cli/CliOutput.cpp
    cli/CliOutput.h
    cli/CliTalk.cpp
    cli/CliTalk.h
    cli/CliWork.cpp
    cli/CliWork.h

    # GUI - general utilities
    DesktopServices.h
    DesktopServices.cpp
    DesktopIntegration.h
    DesktopIntegration.cpp
    MediaUtils.h
    MediaUtils.cpp
    VersionProxyModel.h
    VersionProxyModel.cpp
    Markdown.h
    Markdown.cpp

    # Super secret!
    KonamiCode.h
    KonamiCode.cpp

    # Icons
    icons/MMCIcon.h
    icons/MMCIcon.cpp
    icons/IconList.h
    icons/IconList.cpp

    # log utils
    logs/AnonymizeLog.cpp
    logs/AnonymizeLog.h
    logs/AnonymizeLogTask.cpp
    logs/AnonymizeLogTask.h

    # GUI - windows
    ui/MainWindow.h
    ui/MainWindow.cpp
    ui/InstanceWindow.h
    ui/InstanceWindow.cpp
    ui/ViewLogWindow.h
    ui/ViewLogWindow.cpp

    # GUI - utilities
    ui/GuiUtil.h
    ui/GuiUtil.cpp
    ui/ToolTipFilter.h
    ui/ToolTipFilter.cpp
    ui/MultiDecorationItemDelegate.h
    ui/MultiDecorationItemDelegate.cpp

    # FIXME: maybe find a better home for this.
    FileIgnoreProxy.cpp
    FileIgnoreProxy.h
    FastFileIconProvider.cpp
    FastFileIconProvider.h

    # GUI - setup wizard
    ui/setupwizard/SetupWizard.h
    ui/setupwizard/SetupWizard.cpp
    ui/setupwizard/BaseWizardPage.h
    ui/setupwizard/JavaWizardPage.cpp
    ui/setupwizard/JavaWizardPage.h
    ui/setupwizard/PasteWizardPage.cpp
    ui/setupwizard/PasteWizardPage.h
    ui/setupwizard/ThemeWizardPage.h
    ui/setupwizard/AutoJavaWizardPage.cpp
    ui/setupwizard/AutoJavaWizardPage.h
    ui/setupwizard/LoginWizardPage.cpp
    ui/setupwizard/LoginWizardPage.h

    # GUI - themes
    ui/themes/FusionTheme.cpp
    ui/themes/FusionTheme.h
    ui/themes/BrightTheme.cpp
    ui/themes/BrightTheme.h
    ui/themes/CustomTheme.cpp
    ui/themes/CustomTheme.h
    ui/themes/DarkTheme.cpp
    ui/themes/DarkTheme.h
    ui/themes/PortalTheme.cpp
    ui/themes/PortalTheme.h
    ui/themes/ITheme.cpp
    ui/themes/ITheme.h
    ui/themes/HintOverrideProxyStyle.cpp
    ui/themes/HintOverrideProxyStyle.h
    ui/themes/SystemTheme.cpp
    ui/themes/SystemTheme.h
    ui/themes/IconTheme.cpp
    ui/themes/IconTheme.h
    ui/themes/ThemeManager.cpp
    ui/themes/ThemeManager.h
    ui/themes/CatPack.cpp
    ui/themes/CatPack.h
    ui/themes/CatPainter.cpp
    ui/themes/CatPainter.h

    # Processes
    LaunchMode.h
    LaunchController.h
    LaunchController.cpp

    # page provider for instances
    InstancePageProvider.h

    # Common java checking UI
    JavaCommon.h
    JavaCommon.cpp

    # The Portal account: friends by Minecraft name, joining each other's worlds, sync
    portalaccount/InstanceMatch.cpp
    portalaccount/InstanceMatch.h
    portalaccount/Keeper.cpp
    portalaccount/Keeper.h
    portalaccount/KeeperHost.cpp
    portalaccount/KeeperHost.h
    portalaccount/SharedWorld.cpp
    portalaccount/SharedWorld.h
    portalaccount/GoogleDrive.cpp
    portalaccount/GoogleDrive.h
    portalaccount/Shelf.cpp
    portalaccount/Shelf.h
    portalaccount/KeepLink.cpp
    portalaccount/KeepLink.h
    portalaccount/PeerLink.cpp
    portalaccount/PeerLink.h
    portalaccount/VoiceWay.cpp
    portalaccount/VoiceWay.h
    portalaccount/Chat.cpp
    portalaccount/Chat.h
    portalaccount/ChatBook.cpp
    portalaccount/ChatBook.h
    portalaccount/People.cpp
    portalaccount/People.h
    portalaccount/PeopleApi.cpp
    portalaccount/PeopleApi.h
    portalaccount/PlayerSignature.cpp
    portalaccount/PlayerSignature.h
    minecraft/WorldModList.cpp
    minecraft/WorldModList.h
    portalaccount/SameMods.cpp
    portalaccount/WorldTalk.cpp
    portalaccount/WorldTalk.h
    portalaccount/SameMods.h
    portalaccount/Service.cpp
    portalaccount/Service.h
    portalaccount/AccountStore.cpp
    portalaccount/AccountStore.h
    portalaccount/Later.cpp
    portalaccount/Later.h
    portalaccount/GuestLists.cpp
    portalaccount/GuestLists.h
    portalaccount/StayAwake.cpp
    portalaccount/StayAwake.h
    portalaccount/WorldDoor.cpp
    portalaccount/WorldDoor.h
    portalaccount/WorldNights.cpp
    portalaccount/WorldNights.h
    portalaccount/Worlds.cpp
    portalaccount/Account.h
    portalaccount/Account.cpp
    portalaccount/AccountSync.h
    portalaccount/AccountSync.cpp
    portalaccount/PlayStats.h
    portalaccount/PlayStats.cpp
    portalaccount/HeldWords.h
    portalaccount/HeldWords.cpp
    portalaccount/SavedPacks.h
    portalaccount/SavedPacks.cpp
    portalaccount/InstallChoice.h
    portalaccount/InstallChoice.cpp
    portalaccount/PlaySession.h
    portalaccount/PlaySession.cpp
    portalaccount/PrivatePlay.h
    portalaccount/PrivatePlay.cpp
    portalaccount/OldStats.h
    portalaccount/OldStats.cpp
    portalaccount/PcParts.h
    portalaccount/PcParts.cpp
    portalaccount/PlayLedger.h
    portalaccount/PlayLedger.cpp
    portalaccount/StatsAgent.h
    portalaccount/StatsAgent.cpp
    portalaccount/Worlds.h

    # Discord Rich Presence over the local IPC pipe
    DiscordPresence.h
    DiscordPresence.cpp
    discord/DiscordFrames.h
    discord/DiscordFrames.cpp
    discord/DiscordLink.h
    discord/DiscordLink.cpp
    discord/PresenceCard.h
    discord/PresenceCard.cpp

    # Bundled resource pack optimizer
    tools/PackSquash.h
    tools/PackSquash.cpp

    # GUI - paged dialog base
    ui/pages/BasePage.h
    ui/pages/BasePageContainer.h
    ui/pages/BasePageProvider.h

    # GUI - instance pages
    ui/pages/instance/ExternalResourcesPage.cpp
    ui/pages/instance/ExternalResourcesPage.h
    ui/pages/instance/VersionPage.cpp
    ui/pages/instance/VersionPage.h
    ui/pages/instance/ManagedPackPage.cpp
    ui/pages/instance/ManagedPackPage.h
    ui/pages/instance/DataPackPage.h
    ui/pages/instance/DataPackPage.cpp
    ui/pages/instance/TexturePackPage.h
    ui/pages/instance/TexturePackPage.cpp
    ui/pages/instance/ResourcePackPage.h
    ui/pages/instance/ResourcePackPage.cpp
    ui/pages/instance/ShaderPackPage.h
    ui/pages/instance/ShaderPackPage.cpp
    ui/pages/instance/ModFolderPage.cpp
    ui/pages/instance/ModFolderPage.h
    ui/pages/instance/NotesPage.cpp
    ui/pages/instance/NotesPage.h
    ui/pages/instance/LogPage.cpp
    ui/pages/instance/LogPage.h
    ui/pages/instance/InstanceSettingsPage.h
    ui/pages/instance/ScreenshotsPage.cpp
    ui/pages/instance/ScreenshotsPage.h
    ui/pages/instance/OtherLogsPage.cpp
    ui/pages/instance/OtherLogsPage.h
    ui/pages/instance/ServersPage.cpp
    ui/pages/instance/ServersPage.h
    ui/pages/instance/WorldListPage.cpp
    ui/pages/instance/WorldListPage.h
    ui/pages/instance/McClient.cpp
    ui/pages/instance/McClient.h
    ui/pages/instance/McResolver.cpp
    ui/pages/instance/McResolver.h
    ui/pages/instance/ServerPingTask.cpp
    ui/pages/instance/ServerPingTask.h
    ui/pages/instance/ServerPinger.cpp
    ui/pages/instance/ServerPinger.h

    # GUI - global settings pages
    ui/pages/global/AccountListPage.cpp
    ui/pages/global/AccountListPage.h
    ui/pages/global/ExternalToolsPage.cpp
    ui/pages/global/ExternalToolsPage.h
    ui/pages/global/JavaPage.cpp
    ui/pages/global/JavaPage.h
    ui/pages/global/LanguagePage.cpp
    ui/pages/global/LanguagePage.h
    ui/pages/global/MinecraftPage.h
    ui/pages/global/LauncherPage.cpp
    ui/pages/global/LauncherPage.h
    ui/pages/global/AppearancePage.h
    ui/pages/global/ProxyPage.cpp
    ui/pages/global/ProxyPage.h
    ui/pages/global/APIPage.cpp
    ui/pages/global/APIPage.h

    # GUI - platform pages
    ui/pages/modplatform/CustomPage.cpp
    ui/pages/modplatform/CustomPage.h

    ui/pages/modplatform/ResourcePage.cpp
    ui/pages/modplatform/ResourcePage.h
    ui/pages/modplatform/ResourceModel.cpp
    ui/pages/modplatform/ResourceModel.h

    ui/pages/modplatform/ModPage.cpp
    ui/pages/modplatform/ModPage.h
    ui/pages/modplatform/ModModel.cpp
    ui/pages/modplatform/ModModel.h

    ui/pages/modplatform/ResourcePackPage.cpp
    ui/pages/modplatform/ResourcePackModel.cpp

    # Needed for MOC to find them without a corresponding .cpp
    ui/pages/modplatform/TexturePackPage.cpp
    ui/pages/modplatform/TexturePackPage.h
    ui/pages/modplatform/TexturePackModel.cpp
    ui/pages/modplatform/TexturePackModel.h

    ui/pages/modplatform/ShaderPackPage.cpp
    ui/pages/modplatform/ShaderPackModel.cpp

    ui/pages/modplatform/DataPackPage.cpp
    ui/pages/modplatform/DataPackModel.cpp

    ui/pages/modplatform/ModpackProviderBasePage.h

    ui/pages/modplatform/atlauncher/AtlFilterModel.cpp
    ui/pages/modplatform/atlauncher/AtlFilterModel.h
    ui/pages/modplatform/atlauncher/AtlListModel.cpp
    ui/pages/modplatform/atlauncher/AtlListModel.h
    ui/pages/modplatform/atlauncher/AtlOptionalModDialog.cpp
    ui/pages/modplatform/atlauncher/AtlOptionalModDialog.h
    ui/pages/modplatform/atlauncher/AtlPage.cpp
    ui/pages/modplatform/atlauncher/AtlPage.h
    ui/pages/modplatform/atlauncher/AtlUserInteractionSupportImpl.cpp
    ui/pages/modplatform/atlauncher/AtlUserInteractionSupportImpl.h

    ui/pages/modplatform/ftb/FtbFilterModel.cpp
    ui/pages/modplatform/ftb/FtbFilterModel.h
    ui/pages/modplatform/ftb/FtbListModel.cpp
    ui/pages/modplatform/ftb/FtbListModel.h
    ui/pages/modplatform/ftb/FtbPage.cpp
    ui/pages/modplatform/ftb/FtbPage.h

    ui/pages/modplatform/legacy_ftb/Page.cpp
    ui/pages/modplatform/legacy_ftb/Page.h
    ui/pages/modplatform/legacy_ftb/ListModel.h
    ui/pages/modplatform/legacy_ftb/ListModel.cpp

    ui/pages/modplatform/import_ftb/ImportFTBPage.cpp
    ui/pages/modplatform/import_ftb/ImportFTBPage.h
    ui/pages/modplatform/import_ftb/ListModel.h
    ui/pages/modplatform/import_ftb/ListModel.cpp

    ui/pages/modplatform/import_launchers/ImportLaunchersPage.cpp
    ui/pages/modplatform/import_launchers/ImportLaunchersPage.h
    ui/pages/modplatform/import_launchers/ImportLaunchersModel.h
    ui/pages/modplatform/import_launchers/ImportLaunchersModel.cpp

    ui/pages/modplatform/flame/FlameModel.cpp
    ui/pages/modplatform/flame/FlameModel.h
    ui/pages/modplatform/flame/FlamePage.cpp
    ui/pages/modplatform/flame/FlamePage.h
    ui/pages/modplatform/flame/FlameResourceModels.cpp
    ui/pages/modplatform/flame/FlameResourceModels.h
    ui/pages/modplatform/flame/FlameResourcePages.cpp
    ui/pages/modplatform/flame/FlameResourcePages.h

    ui/pages/modplatform/modrinth/ModrinthPage.cpp
    ui/pages/modplatform/modrinth/ModrinthPage.h
    ui/pages/modplatform/modrinth/ModrinthModel.cpp
    ui/pages/modplatform/modrinth/ModrinthModel.h

    ui/pages/modplatform/technic/TechnicModel.cpp
    ui/pages/modplatform/technic/TechnicModel.h
    ui/pages/modplatform/technic/TechnicPage.cpp
    ui/pages/modplatform/technic/TechnicPage.h

    ui/pages/modplatform/ImportPage.cpp
    ui/pages/modplatform/ImportPage.h

    ui/pages/modplatform/OptionalModDialog.cpp
    ui/pages/modplatform/OptionalModDialog.h

    ui/pages/modplatform/modrinth/ModrinthResourcePages.cpp
    ui/pages/modplatform/modrinth/ModrinthResourcePages.h

    # GUI - dialogs
    ui/dialogs/AboutDialog.cpp
    ui/dialogs/AboutDialog.h
    ui/dialogs/ProfileSelectDialog.cpp
    ui/dialogs/ProfileSelectDialog.h
    ui/dialogs/ProfileSetupDialog.cpp
    ui/dialogs/ProfileSetupDialog.h
    ui/dialogs/CopyInstanceDialog.cpp
    ui/dialogs/CopyInstanceDialog.h
    ui/dialogs/CreateShortcutDialog.cpp
    ui/dialogs/CreateShortcutDialog.h
    ui/dialogs/CustomMessageBox.cpp
    ui/dialogs/CustomMessageBox.h
    ui/dialogs/ExportInstanceDialog.cpp
    ui/dialogs/ExportInstanceDialog.h
    ui/dialogs/ExportSiftDialog.cpp
    ui/dialogs/ExportSiftDialog.h
    ui/dialogs/ExportPackDialog.cpp
    ui/dialogs/ExportPackDialog.h
    ui/dialogs/ExportToModListDialog.cpp
    ui/dialogs/ExportToModListDialog.h
    ui/dialogs/IconPickerDialog.cpp
    ui/dialogs/IconPickerDialog.h
    ui/dialogs/ImageViewerDialog.cpp
    ui/dialogs/ImageViewerDialog.h
    ui/dialogs/ImportResourceDialog.cpp
    ui/dialogs/ImportResourceDialog.h
    ui/dialogs/MSALoginDialog.cpp
    ui/dialogs/MSALoginDialog.h
    ui/dialogs/NetworkJobFailedDialog.cpp
    ui/dialogs/NetworkJobFailedDialog.h
    ui/dialogs/NewComponentDialog.cpp
    ui/dialogs/NewComponentDialog.h
    ui/dialogs/NewInstanceDialog.cpp
    ui/dialogs/NewInstanceDialog.h
    ui/dialogs/NewsDialog.cpp
    ui/dialogs/NewsDialog.h
    ui/dialogs/ModrinthJoinDialog.cpp
    ui/dialogs/ModrinthJoinDialog.h
    ui/dialogs/ModrinthInviteFriendDialog.cpp
    ui/dialogs/ModrinthInviteFriendDialog.h
    ui/pages/instance/ModrinthSharingPage.cpp
    ui/pages/instance/ModrinthSharingPage.h
    ui/widgets/Badge.cpp
    ui/widgets/Badge.h
    ui/widgets/FriendsPanel.cpp
    ui/widgets/FriendsPanel.h
    ui/widgets/MessageBar.cpp
    ui/widgets/MessageBar.h
    ui/widgets/NoticeList.cpp
    ui/widgets/NoticeList.h
    ui/classic/ClassicPages.cpp
    ui/classic/ClassicPages.h
    ui/classic/ClassicWords.h
    ui/classic/JoinDialogs.cpp
    ui/classic/JoinDialogs.h
    ui/classic/MessagesDialog.cpp
    ui/classic/MessagesDialog.h
    ui/classic/ModSettingsPage.cpp
    ui/classic/ModSettingsPage.h
    ui/classic/PortalPage.cpp
    ui/classic/PortalPage.h
    ui/classic/ProfileDialog.cpp
    ui/classic/ProfileDialog.h
    ui/classic/SharedWorldsDialog.cpp
    ui/classic/SharedWorldsDialog.h
    ui/classic/SkinHistoryDialog.cpp
    ui/classic/SkinHistoryDialog.h
    ui/classic/StatsView.cpp
    ui/classic/StatsView.h
    ui/classic/StoragePage.cpp
    ui/classic/StoragePage.h
    ui/shell/ContentImageProvider.cpp
    ui/shell/ContentImageProvider.h
    ui/shell/IconImageProvider.cpp
    ui/shell/IconImageProvider.h
    ui/shell/InstanceContent.cpp
    ui/shell/InstanceContent.h
    ui/shell/InstanceDetail.cpp
    ui/shell/InstanceDetail.h
    ui/shell/InstanceHealth.cpp
    ui/shell/InstanceHealth.h
    ui/shell/InstanceItem.cpp
    ui/shell/InstanceItem.h
    ui/shell/FreezeWatch.cpp
    ui/shell/FreezeWatch.h
    ui/shell/InstanceLog.cpp
    ui/shell/InstanceLog.h
    ui/shell/InstanceScreenshots.cpp
    ui/shell/InstanceScreenshots.h
    ui/shell/InstanceServers.cpp
    ui/shell/InstanceServers.h
    ui/shell/InstanceSettings.cpp
    ui/shell/InstanceSettings.h
    ui/shell/InstanceSharing.cpp
    ui/shell/InstanceSharing.h
    ui/shell/InstanceWorlds.cpp
    ui/shell/InstanceWorlds.h
    ui/shell/ShellNotice.h
    ui/shell/ShellNull.h
    ui/shell/LibraryView.cpp
    ui/shell/LibraryView.h
    ui/shell/ShellCovers.cpp
    ui/shell/ShellCovers.h
    ui/shell/ShellListed.h
    ui/shell/ShellAccounts.cpp
    ui/shell/ShellAccounts.h
    ui/shell/ShellApp.cpp
    ui/shell/ShellApp.h
    ui/shell/ShellCatalog.cpp
    ui/shell/ShellCatalog.h
    ui/shell/ShellLibrary.cpp
    ui/shell/ShellLibrary.h
    ui/shell/Stake.cpp
    ui/shell/Stake.h
    ui/shell/ShellSetup.cpp
    ui/shell/ShellSetup.h
    ui/shell/ShellSleep.cpp
    ui/shell/ShellSleep.h
    ui/shell/ShellStore.cpp
    ui/shell/ShellStore.h
    ui/shell/ShellWindow.cpp
    ui/shell/ShellWindow.h
    ui/shell/ShutdownWait.cpp
    ui/shell/ShutdownWait.h
    ui/shell/WindowFrame.cpp
    ui/shell/WindowFrame.h
    ui/shell/Gamepad.cpp
    ui/shell/Gamepad.h
    $<$<PLATFORM_ID:Linux>:ui/shell/LinuxJoysticks.cpp>
    ui/shell/LinuxJoysticks.h
    ui/shell/ShellBin.cpp
    ui/shell/ShellBin.h
    ui/shell/ActivityLedger.cpp
    ui/shell/ActivityLedger.h
    ui/pagedialog/PageDialog.cpp
    ui/pagedialog/PageDialog.h
    ui/dialogs/ProgressDialog.cpp
    ui/dialogs/ProgressDialog.h
    ui/dialogs/ReviewMessageBox.cpp
    ui/dialogs/ReviewMessageBox.h
    ui/dialogs/VersionSelectDialog.cpp
    ui/dialogs/VersionSelectDialog.h
    ui/dialogs/ResourceDownloadDialog.cpp
    ui/dialogs/ResourceDownloadDialog.h
    ui/dialogs/ScrollMessageBox.cpp
    ui/dialogs/ScrollMessageBox.h
    ui/dialogs/BlockedModsDialog.cpp
    ui/dialogs/BlockedModsDialog.h
    ui/dialogs/ChooseProviderDialog.h
    ui/dialogs/ChooseProviderDialog.cpp
    ui/dialogs/ResourceUpdateDialog.cpp
    ui/dialogs/ResourceUpdateDialog.h
    ui/dialogs/ModCleanupDialog.cpp
    ui/dialogs/ModCleanupDialog.h
    ui/dialogs/ModrinthOptionalModsDialog.cpp
    ui/dialogs/ModrinthOptionalModsDialog.h
    ui/dialogs/InstallLoaderDialog.cpp
    ui/dialogs/InstallLoaderDialog.h
    ui/dialogs/ChooseOfflineNameDialog.cpp
    ui/dialogs/ChooseOfflineNameDialog.h
    ui/dialogs/UntrustedModsDialog.cpp
    ui/dialogs/UntrustedModsDialog.h

    ui/dialogs/skins/SkinManageDialog.cpp
    ui/dialogs/skins/SkinManageDialog.h

    ui/dialogs/skins/draw/SkinOpenGLWindow.h
    ui/dialogs/skins/draw/SkinOpenGLWindow.cpp
    ui/dialogs/skins/draw/Scene.h
    ui/dialogs/skins/draw/Scene.cpp
    ui/dialogs/skins/draw/BoxGeometry.h
    ui/dialogs/skins/draw/BoxGeometry.cpp

    # GUI - widgets
    ui/widgets/CheckComboBox.cpp
    ui/widgets/CheckComboBox.h
    ui/widgets/Common.cpp
    ui/widgets/Common.h
    ui/widgets/CustomCommands.cpp
    ui/widgets/CustomCommands.h
    ui/widgets/EnvironmentVariables.cpp
    ui/widgets/EnvironmentVariables.h
    ui/widgets/IconLabel.cpp
    ui/widgets/IconLabel.h
    ui/widgets/JavaWizardWidget.cpp
    ui/widgets/JavaWizardWidget.h
    ui/widgets/LanguageSelectionWidget.cpp
    ui/widgets/LanguageSelectionWidget.h
    ui/widgets/LogView.cpp
    ui/widgets/LogView.h
    ui/widgets/InfoFrame.cpp
    ui/widgets/InfoFrame.h
    ui/widgets/ModFilterWidget.cpp
    ui/widgets/ModFilterWidget.h
    ui/widgets/PageContainer.cpp
    ui/widgets/PageContainer.h
    ui/widgets/PageContainer_p.h
    ui/widgets/PageTextView.h
    ui/widgets/PageTextView.cpp
    ui/widgets/ProjectDescriptionPage.h
    ui/widgets/ProjectDescriptionPage.cpp
    ui/widgets/VariableSizedImageObject.h
    ui/widgets/VariableSizedImageObject.cpp
    ui/widgets/ProjectItem.h
    ui/widgets/ProjectItem.cpp
    ui/widgets/ProjectDetailPanel.h
    ui/widgets/ProjectDetailPanel.cpp
    ui/widgets/CrashHintBar.h
    ui/widgets/CrashHintBar.cpp
    ui/widgets/SubTaskProgressBar.h
    ui/widgets/SubTaskProgressBar.cpp
    ui/widgets/VersionListView.cpp
    ui/widgets/VersionListView.h
    ui/widgets/VersionSelectWidget.cpp
    ui/widgets/VersionSelectWidget.h
    ui/widgets/ProgressWidget.h
    ui/widgets/ProgressWidget.cpp
    ui/widgets/WideBar.h
    ui/widgets/WideBar.cpp
    ui/widgets/AppearanceWidget.h
    ui/widgets/AppearanceWidget.cpp
    ui/widgets/MinecraftSettingsWidget.h
    ui/widgets/MinecraftSettingsWidget.cpp
    ui/widgets/JavaSettingsWidget.h
    ui/widgets/JavaSettingsWidget.cpp
    ui/widgets/EditableLabel.h
    ui/widgets/EditableLabel.cpp

    # GUI - instance group view
    ui/instanceview/InstanceProxyModel.cpp
    ui/instanceview/InstanceProxyModel.h
    ui/instanceview/AccessibleInstanceView.cpp
    ui/instanceview/AccessibleInstanceView.h
    ui/instanceview/AccessibleInstanceView_p.h
    ui/instanceview/InstanceView.cpp
    ui/instanceview/InstanceView.h
    ui/instanceview/InstanceDelegate.cpp
    ui/instanceview/InstanceDelegate.h
    ui/instanceview/VisualGroup.cpp
    ui/instanceview/VisualGroup.h

    # Home page backend
    home/HomeRecorder.cpp
    home/HomeRecorder.h
    home/HomeScan.cpp
    home/HomeScan.h
    home/HomeShade.cpp
    home/HomeShade.h
    home/HomeSessions.cpp
    home/HomeSessions.h
    ui/shell/HomeFeed.cpp
    ui/shell/HomeFeed.h
    # Statistics: what Minecraft counted in each world and server, the play history over time, and the views' backend
    stats/GameStats.cpp
    stats/GameStats.h
    stats/HiddenStats.cpp
    stats/HiddenStats.h
    stats/PlayHistory.cpp
    stats/PlayHistory.h
    evenings/Evening.cpp
    evenings/Evening.h
    evenings/EveningKeeper.cpp
    evenings/EveningKeeper.h
    evenings/YearBook.cpp
    evenings/YearBook.h
    # Everything ever played, once: the ledger, what the worlds add to it, hands on and off, and what keeps it
    lifetime/Hands.cpp
    lifetime/Hands.h
    lifetime/Ledger.cpp
    lifetime/Ledger.h
    lifetime/LifeKeeper.cpp
    lifetime/LifeKeeper.h
    lifetime/Traits.cpp
    lifetime/Traits.h
    # People: what players show of themselves
    ui/shell/PeopleBackend.cpp
    ui/shell/PeopleBackend.h
    ui/shell/SnowField.cpp
    ui/shell/SnowField.h
    ui/shell/MovingPicture.cpp
    ui/shell/MovingPicture.h
    ui/shell/EveningsBackend.cpp
    ui/shell/EveningsBackend.h
    ui/shell/YearBackend.cpp
    ui/shell/YearBackend.h
    ui/shell/StatsBackend.cpp
    ui/shell/StatsBackend.h
    # Wardrobe: the 3D skin viewer and editor document, then the backend and the code under it
    ui/shell/skin/SkinCanvas.cpp
    ui/shell/skin/SkinCanvas.h
    ui/shell/skin/SkinDocument.cpp
    ui/shell/skin/SkinDocument.h
    ui/shell/skin/SkinFrame.cpp
    ui/shell/skin/SkinFrame.h
    ui/shell/skin/SkinGeometry.cpp
    ui/shell/skin/SkinGeometry.h
    ui/shell/skin/SkinGpu.cpp
    ui/shell/skin/SkinGpu.h
    ui/shell/skin/SkinImage.cpp
    ui/shell/skin/SkinImage.h
    ui/shell/skin/SkinPose.cpp
    ui/shell/skin/SkinPose.h
    ui/shell/skin/SkinRenderer.cpp
    ui/shell/skin/SkinRenderer.h
    ui/shell/skin/SkinStills.cpp
    ui/shell/skin/SkinStills.h
    ui/shell/skin/SkinTypes.cpp
    ui/shell/skin/SkinTypes.h
    ui/shell/skin/SkinView.cpp
    ui/shell/skin/SkinView.h
    ui/shell/WardrobeBackend.cpp
    ui/shell/WardrobeBackend.h
    wardrobe/WardrobeFile.cpp
    wardrobe/WardrobeFile.h
    wardrobe/SkinFiles.cpp
    wardrobe/SkinFiles.h
    wardrobe/WearPlan.cpp
    wardrobe/WearPlan.h
    wardrobe/WearTransport.cpp
    wardrobe/WearTransport.h
    wardrobe/CapeTray.cpp
    wardrobe/CapeTray.h
    wardrobe/SkinImports.cpp
    wardrobe/SkinImports.h
    wardrobe/SkinNotes.cpp
    wardrobe/SkinNotes.h
    wardrobe/WardrobeKept.cpp
    wardrobe/WardrobeKept.h
    wardrobe/SkinDrafts.cpp
    wardrobe/SkinDrafts.h
    ui/shell/skin/SkinBrush.cpp
    ui/shell/skin/SkinBrush.h
    ui/shell/skin/SkinCape.cpp
    ui/shell/skin/SkinCape.h
    ui/shell/skin/SkinPhoto.cpp
    ui/shell/skin/SkinPhoto.h
    ui/shell/skin/SkinShell.cpp
    ui/shell/skin/SkinShell.h
    # Settings page backend: the logic first, then the objects the page talks to
    portalsettings/ThemeFile.cpp
    portalsettings/ThemeFile.h
    portalsettings/AppearanceValues.cpp
    portalsettings/AppearanceValues.h
    portalsettings/CreditsParser.cpp
    portalsettings/CreditsParser.h
    portalsettings/DiskScan.cpp
    portalsettings/DiskScan.h
    portalsettings/HelpIndex.cpp
    portalsettings/HelpIndex.h
    portalsettings/HelpPages.cpp
    portalsettings/HelpPages.h
    portalsettings/ArchiveSources.cpp
    portalsettings/ArchiveSources.h
    portalsettings/InstanceArchive.cpp
    portalsettings/InstanceArchive.h
    portalsettings/MemoryAdvice.cpp
    portalsettings/MemoryAdvice.h
    portalsettings/StorageMath.cpp
    portalsettings/StorageMath.h
    portalsettings/WorldBackups.cpp
    portalsettings/WorldBackups.h
    diskpress/Press.cpp
    diskpress/Press.h
    diskpress/Smaller.cpp
    diskpress/Smaller.h
    worldshrink/BackupVault.cpp
    worldshrink/BackupVault.h
    portalsettings/UpdateProbe.cpp
    portalsettings/UpdateProbe.h
    ui/shell/SettingsBackend.cpp
    ui/shell/SettingsBackend.h
    ui/shell/SettingsRuntime.h
    ui/shell/SettingsArchives.cpp
    ui/shell/SettingsStorage.cpp
    ui/shell/SettingsStorage.h
    # Discover: the queries, parsing and installs under the page, then its backend
    discover/DiscoverByHand.cpp
    discover/DiscoverByHand.h
    discover/DiscoverContent.cpp
    discover/DiscoverContent.h
    discover/DiscoverFetch.cpp
    discover/DiscoverFetch.h
    discover/DiscoverInstall.cpp
    discover/DiscoverInstall.h
    discover/WorldModsFind.cpp
    discover/WorldModsFind.h
    discover/DiscoverMatch.cpp
    discover/DiscoverMatch.h
    discover/FittingBuild.cpp
    discover/FittingBuild.h
    discover/DiscoverParse.cpp
    discover/DiscoverDescription.cpp
    discover/DiscoverParse.h
    discover/DiscoverProjectCache.cpp
    discover/DiscoverProjectCache.h
    discover/DiscoverPrompts.cpp
    discover/DiscoverPrompts.h
    discover/DiscoverQuery.cpp
    discover/DiscoverQuery.h
    discover/DiscoverStages.cpp
    discover/DiscoverStages.h
    ui/shell/DiscoverBackend.cpp
    ui/shell/DiscoverBackend.h
    ui/shell/DiscoverImageProvider.cpp
    ui/shell/DiscoverImageProvider.h
    ui/shell/DiscoverJob.h
    ui/shell/DiscoverList.cpp
    ui/shell/DiscoverList.h
    ui/shell/DiscoverProjects.cpp
    ui/shell/DiscoverMissing.cpp
    ui/shell/DiscoverWorlds.cpp
    ui/shell/DiscoverQueue.cpp
    onboarding/FirstRun.cpp
    onboarding/FirstRun.h
    onboarding/FirstRunDefaults.cpp
    onboarding/FirstRunDefaults.h
    onboarding/ImportCopy.cpp
    onboarding/ImportCopy.h
    onboarding/ImportSources.cpp
    onboarding/ImportSources.h
    onboarding/MemoryAdvice.cpp
    onboarding/MemoryAdvice.h
    onboarding/Hardware.cpp
    onboarding/Hardware.h
    ui/shell/OnboardingImport.cpp
    ui/shell/OnboardingImport.h
    # Instance page: pins, the sets saved at clean exits, version changes, duplicate and export
    ui/shell/InstancePins.cpp
    ui/shell/InstancePins.h
    ui/shell/InstanceGoodSets.cpp
    ui/shell/InstanceGoodSets.h
    ui/shell/InstanceGame.cpp
    ui/shell/InstanceGame.h
    ui/shell/ServerCopies.cpp
    ui/shell/ServerCopies.h
    ui/shell/ExportSecrets.cpp
    ui/shell/ExportSecrets.h
    ui/shell/InstanceExportFiles.cpp
    ui/shell/InstanceExportFiles.h
    ui/shell/InstanceTransfer.cpp
    ui/shell/InstanceTransfer.h
    ui/shell/InstancePerformance.cpp
    ui/shell/InstancePerformance.h
    portalperf/FolderTally.cpp
    portalperf/FolderTally.h
    ui/shell/ShellGraphicsWarm.cpp
    ui/shell/ShellGraphicsWarm.h
    ui/shell/ShellRest.cpp
    # The shared mod store: every mod and pack kept once, whatever number of instances have it
    store/CloudFolders.cpp
    store/CloudFolders.h
    store/ContentSwap.cpp
    store/ContentSwap.h
    store/FolderMove.cpp
    store/FolderMove.h
    store/StoreFiles.cpp
    store/StoreFiles.h
    care/GameLedger.cpp
    care/GameLedger.h
    care/Housekeeper.cpp
    care/Housekeeper.h
    care/TidyFiles.cpp
    care/TidyFiles.h
    store/StoreGuard.cpp
    store/StoreGuard.h
    store/StoreTakeIn.cpp
    store/StoreTakeIn.h
    store/StoreKeeper.cpp
    store/StoreKeeper.h
    # The skins an account has worn
    wardrobe/SkinHistory.cpp
    wardrobe/SkinHistory.h
    ui/shell/WardrobeHistory.cpp
    ui/shell/DateText.h
    ui/shell/WardrobeHistory.h
)

if (APPLE)
    set(LAUNCHER_SOURCES
        ${LAUNCHER_SOURCES}
        ui/themes/ThemeManager.mm
    )
endif()

if (Launcher_UI_DRIVER)
    set(LAUNCHER_SOURCES
        ${LAUNCHER_SOURCES}
        ui/shell/UiDriver.cpp
        ui/shell/UiDriver.h
        ui/shell/UiHeap.cpp
        ui/shell/UiHeap.h
    )
endif()

# Friends and sharing for the new window: what Modrinth's replies mean, the links the launcher is
# started with, and the page's backend on top of the shared-instance code.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    portalsocial/ManifestScan.cpp
    portalsocial/ManifestScan.h
    portalsocial/HelpReport.cpp
    portalsocial/HelpReport.h
    portalsocial/PackChanges.cpp
    portalsocial/PackChanges.h
    portalsocial/PackLive.cpp
    portalsocial/PackLive.h
    portalsocial/HelpNotes.cpp
    portalsocial/HelpNotes.h
    portalsocial/RunNotes.cpp
    portalsocial/RunNotes.h
    portalsocial/StallNotes.cpp
    portalsocial/StallNotes.h
    portalsocial/PackState.cpp
    portalsocial/PackState.h
    portalsocial/ShareNotes.cpp
    portalsocial/ShareNotes.h
    portalsocial/SocialApi.h
    portalsocial/SocialApiLive.cpp
    portalsocial/SocialJson.cpp
    portalsocial/SocialJson.h
    portalsocial/SocialLink.cpp
    portalsocial/SocialLink.h
    ui/shell/FriendsBackend.cpp
    ui/shell/FriendsBackend.h
    ui/shell/TogetherBackend.cpp
    ui/shell/TogetherBackend.h
    ui/shell/ChatBackend.cpp
    ui/shell/ChatBackend.h
    ui/shell/ChatLines.cpp
    ui/shell/ChatLines.h
    ui/shell/HelpDesk.cpp
    ui/shell/HelpDesk.h
    ui/shell/PackCrew.cpp
    ui/shell/PackCrew.h
    ui/shell/SharedWorlds.cpp
    ui/shell/SharedWorlds.h
    ui/shell/FriendsJoin.cpp
    ui/shell/FriendsJoin.h
    ui/shell/FriendsLinks.cpp
    ui/shell/FriendsLinks.h
    ui/shell/FriendsManifest.cpp
    ui/shell/FriendsManifest.h
    ui/shell/FriendNotes.cpp
    ui/shell/FriendNotes.h
    ui/shell/FriendsPackInvite.h
    ui/shell/FriendsSharing.cpp
    ui/shell/FriendsSharing.h
    ui/shell/FriendsView.cpp
    ui/shell/FriendsView.h
    portalsocial/PlaySessions.cpp
    portalsocial/PlaySessions.h
    ui/shell/FriendsBusts.cpp
    ui/shell/FriendsBusts.h
    onboarding/ImportMarks.cpp
    onboarding/ImportMarks.h
)
# The stand-in for Modrinth that answers from replies that were written down. Scripted runs only.
if (Launcher_UI_DRIVER)
    set(LAUNCHER_SOURCES
        ${LAUNCHER_SOURCES}
        portalsocial/SocialApiRecorded.cpp
        portalsocial/SocialApiRecorded.h
    )
endif()

# The shell's leftovers: what the command palette finds inside instances, and exporting from the library.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    palette/ExportRules.cpp
    palette/ExportRules.h
    palette/PaletteIndex.cpp
    palette/PaletteIndex.h
    ui/shell/LibraryJobs.cpp
    ui/shell/LibraryJobs.h
    ui/shell/GuidesBackend.cpp
    ui/shell/GuidesBackend.h
    ui/shell/ShellPalette.cpp
    ui/shell/ShellPalette.h
)

# Play from the new window without the older dialogs, and the one way in for files, links and codes.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    playflow/LaunchCheck.cpp
    playflow/LaunchCheck.h
    playflow/PastedThing.cpp
    playflow/PastedThing.h
    playflow/GameWindow.cpp
    playflow/GameWindow.h
    playflow/SetAside.cpp
    playflow/SetAside.h
    playflow/PlayRun.cpp
    playflow/PlayRun.h
    playflow/ProvedMods.cpp
    playflow/ProvedMods.h
    playflow/ProtocolKey.cpp
    playflow/ProtocolKey.h
    ui/shell/PlayWayIn.cpp
    ui/shell/PlayWayIn.h
    ui/shell/JoinMods.cpp
    ui/shell/JoinMods.h
    ui/shell/PlayMods.cpp
    ui/shell/PlayMods.h
    ui/shell/ShellPlay.cpp
    ui/shell/ShellRestart.cpp
    ui/shell/ShellAside.cpp
)

if (NOT Apple)
    set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}

    ui/dialogs/UpdateAvailableDialog.h
    ui/dialogs/UpdateAvailableDialog.cpp
)
endif()

if (APPLE)
    set(LAUNCHER_SOURCES
        ${LAUNCHER_SOURCES}

        macsandbox/SecurityBookmarkFileAccess.h
        macsandbox/SecurityBookmarkFileAccess.mm
    )
endif()

# Settings polish: one table for the plain settings, how an instance stands next to the launcher's
# defaults, and the component list of an instance.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    portalsettings/SettingsCatalog.cpp
    portalsettings/SettingsCatalog.h
    portalsettings/SettingsInherit.h
    ui/shell/SettingsMore.cpp
    ui/shell/SettingsMore.h
    ui/shell/SettingsDiscord.cpp
    ui/shell/SettingsDiscord.h
    ui/shell/InstanceComponents.cpp
    ui/shell/InstanceComponents.h
    ui/shell/SettingsJavaGet.cpp
    ui/shell/SettingsJavaGet.h
    ui/shell/SettingsSourceUpdate.cpp
    ui/shell/SettingsSourceUpdate.h
    ui/shell/PortalUpdate.cpp
    ui/shell/PortalUpdate.h
)

# Library and instance page polish: the cover composed from an instance's own icon, and the
# pictures of the packs instances were made from.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    ui/shell/InstancePoster.cpp
    ui/shell/InstancePoster.h
    ui/shell/InstancePackArt.cpp
    ui/shell/InstancePackArt.h
    ui/shell/InstanceContentFacts.cpp
    ui/shell/InstanceContentFacts.h
    ui/shell/InstancePackNotes.cpp
    ui/shell/InstancePackNotes.h
)

# Settings, round 4: what a search can find in panes that are not built yet.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    portalsettings/PaneIndex.cpp
    portalsettings/PaneIndex.h
)

# Settings, round 7: one search for the page and the palette, and the checks a row says out loud.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    portalsettings/SettingsSearch.cpp
    portalsettings/SettingsSearch.h
    portalsettings/SettingsChecks.cpp
    portalsettings/SettingsChecks.h
)

# Settings, round 8: results in order of how well they answer.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    portalsettings/SettingsRank.cpp
    portalsettings/SettingsRank.h
)

# Mod updates: looking without being asked, what an update would bring, and runs that put files
# in place a whole mod at a time and can be taken back.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    updates/UpdateFacts.cpp
    updates/UpdateFacts.h
    updates/UpdateScan.cpp
    updates/UpdateScan.h
    updates/KnownFiles.cpp
    updates/KnownFiles.h
    updates/TakeSteps.cpp
    updates/TakeSteps.h
    updates/TargetLook.cpp
    updates/TargetLook.h
    moveversion/MoveCounts.cpp
    moveversion/MoveCounts.h
    moveversion/MoveLook.cpp
    moveversion/MoveLook.h
    moveversion/MoveNote.cpp
    moveversion/MoveNote.h
    moveversion/MovePlan.cpp
    moveversion/MovePlan.h
    moveversion/MoveWork.cpp
    moveversion/MoveWork.h
    sandbox/BoxKeeper.cpp
    sandbox/BoxKeeper.h
    sandbox/BoxPlan.cpp
    sandbox/BoxPlan.h
    sandbox/BoxSession.cpp
    sandbox/BoxSession.h
    sandbox/BoxStart.h
    sandbox/BoxWay.cpp
    sandbox/BoxWay.h
    sandbox/GameBox.cpp
    sandbox/GameBox.h
    sandbox/WayPipe.cpp
    sandbox/WayPipe.h
    ui/shell/ShellSandbox.cpp
    ui/shell/ShellSandbox.h
    minecraft/launch/SandboxPrepare.cpp
    minecraft/launch/SandboxPrepare.h
    minecraft/ModSides.cpp
    minecraft/ModSides.h
    updates/UpdateSwap.cpp
    updates/UpdateSwap.h
    updates/PackChange.cpp
    updates/PackChange.h
    updates/PackChangeTask.cpp
    updates/PackChangeTask.h
    ui/shell/ThemeShare.cpp
    ui/shell/ThemeShare.h
    ui/shell/UpdatesBackend.cpp
    ui/shell/UpdatesBackend.h
    notices/NoticeBook.cpp
    notices/NoticeBook.h
    notices/OnceAWhile.h
    ui/shell/DesktopNote.cpp
    ui/shell/DesktopNote.h
    ui/shell/NoticesBackend.cpp
    ui/shell/NoticesBackend.h
    # A world that friends carry on for each other
    worldkeep/HostPlayer.cpp
    worldkeep/HostPlayer.h
    worldkeep/KeepTalk.cpp
    worldkeep/KeepTalk.h
    worldkeep/KeptWorld.cpp
    worldkeep/KeptWorld.h
    worldkeep/Vault.cpp
    worldkeep/Vault.h
    worldkeep/WorldSave.cpp
    worldkeep/WorldSave.h
    # What takes up space in a world, and its map
    linkcheck/ClassFile.cpp
    linkcheck/ClassFile.h
    linkcheck/ModLinks.cpp
    linkcheck/ModLinks.h
    linkcheck/PlayedGaps.cpp
    linkcheck/PlayedGaps.h
    linkcheck/NewReach.cpp
    linkcheck/NewReach.h
    linkcheck/UpdateFit.cpp
    linkcheck/UpdateFit.h
    linkcheck/ZipWalk.cpp
    linkcheck/ZipWalk.h
    recipes/ItemPictures.cpp
    recipes/ItemPictures.h
    recipes/JarPick.cpp
    recipes/JarPick.h
    recipes/JarReader.cpp
    recipes/JarReader.h
    recipes/RecipeBook.cpp
    recipes/RecipeBook.h
    recipes/RecipeFile.cpp
    recipes/RecipeFile.h
    modkeep/ChunkKeep.cpp
    modkeep/ChunkKeep.h
    modkeep/NbtTree.cpp
    modkeep/NbtTree.h
    modkeep/RegionEdit.cpp
    modkeep/RegionEdit.h
    modkeep/ModKeep.cpp
    modkeep/ModKeep.h
    worldspace/BlockTextures.cpp
    worldspace/BlockTextures.h
    worldspace/Blocks.cpp
    worldspace/Blocks.h
    worldspace/ChunkLook.cpp
    worldspace/ChunkLook.h
    worldspace/MapBook.cpp
    worldspace/MapBook.h
    worldspace/Nbt.cpp
    worldspace/Nbt.h
    worldspace/WhereLeft.cpp
    worldspace/WhereLeft.h
    worldspace/HeavyPlaces.cpp
    worldspace/HeavyPlaces.h
    worldspace/PackTighter.cpp
    worldspace/PackTighter.h
    worldspace/Region.cpp
    worldspace/Region.h
    worldspace/WorldFiles.cpp
    worldspace/WorldFiles.h
    worldspace/WorldIds.cpp
    worldspace/WorldIds.h
    worldspace/WorldScan.cpp
    worldspace/WorldScan.h
    worldspace/SeedMap.cpp
    worldspace/SeedMap.h
    worldspace/SeedCheck.cpp
    worldspace/SeedCheck.h
    worldtest/TrialFiles.cpp
    worldtest/TrialFiles.h
    worldtest/TrialLog.cpp
    worldtest/TrialLog.h
    worldtest/TrialMods.cpp
    worldtest/TrialMods.h
    worldtest/TrialVerdict.cpp
    worldtest/TrialVerdict.h
    worldtest/WorldTrial.cpp
    worldtest/WorldTrial.h
    ui/shell/WorldMove.cpp
    ui/shell/WorldMove.h
    ui/shell/WorldMapImages.cpp
    ui/shell/WorldMapImages.h
    ui/shell/RecipeLookup.cpp
    ui/shell/RecipeLookup.h
    ui/shell/WorldSpaceBackend.cpp
    ui/shell/WorldSpaceBackend.h
    ui/shell/SeedView.cpp
    ui/shell/SeedView.h
    ui/shell/WorldTrialBackend.cpp
    ui/shell/WorldTrialBackend.h
    ui/shell/UpdatesRun.cpp
    ui/shell/UpdatesRun.h
    discover/DiscoverHide.cpp
    discover/DiscoverHide.h
)

# Crash repair: the ways out of a crash in order, the search that finds the mod by switching halves
# off, and logs that can leave the PC without the person in them.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    crashfix/CrashBook.cpp
    crashfix/CrashBook.h
    crashfix/CrashCase.cpp
    crashfix/CrashCase.h
    crashfix/CrashHunt.cpp
    crashfix/CrashHunt.h
    crashfix/CrashLadder.cpp
    crashfix/CrashLadder.h
    crashfix/CrashPost.cpp
    crashfix/CrashPost.h
    crashfix/CrashTrace.cpp
    crashfix/CrashTrace.h
    crashfix/SecretShapes.cpp
    crashfix/SecretShapes.h
    crashfix/LogRuns.cpp
    crashfix/LogRuns.h
    crashfix/LogScrub.cpp
    crashfix/LogScrub.h
    crashfix/ModHold.cpp
    crashfix/ModHold.h
    crashfix/PlaySetup.cpp
    crashfix/PlaySetup.h
    crashfix/RunStage.cpp
    crashfix/Standstill.cpp
    crashfix/Standstill.h
    crashfix/RunStage.h
    # Portal's own crashes: the handler that writes a report as Portal goes down, reading it in plain
    # words on the next start, and the page's way to pass logs and reports on.
    diag/CrashGuard.cpp
    diag/CrashGuard.h
    diag/CrashReport.cpp
    diag/CrashReport.h
    ui/shell/ConnectionBackend.cpp
    ui/shell/ConnectionBackend.h
    ui/shell/DiagnosticsBackend.cpp
    ui/shell/DiagnosticsBackend.h
    ui/shell/CrashWatch.cpp
    ui/shell/CrashWatch.h
    ui/shell/HuntWorlds.cpp
    ui/shell/HuntWorlds.h
    ui/shell/InstanceHunt.cpp
    ui/shell/InstanceHunt.h
    ui/shell/InstanceLogText.cpp
    ui/shell/InstanceLogText.h
    ui/shell/InstanceLogUpload.cpp
    ui/shell/InstanceLogUpload.h
)

# Game options: Minecraft's own settings file as rows a person can edit, and the choice between OpenGL and Vulkan.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    minecraft/GameKeys.cpp
    minecraft/GameKeys.h
    minecraft/GameOptions.cpp
    minecraft/GameOptions.h
    ui/shell/InstanceModSettings.cpp
    ui/shell/InstanceModSettings.h
    ui/shell/MoveBackend.cpp
    ui/shell/MoveBackend.h
    ui/shell/InstanceOptions.cpp
    ui/shell/InstanceOptions.h
)

# Favorites: projects starred for the whole launcher, their lists, and adding them to an instance in one go.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    favorites/FavoritePlan.cpp
    favorites/FavoritePlan.h
    favorites/FavoriteStore.cpp
    favorites/FavoriteStore.h
    ui/shell/FavoritesBackend.cpp
    ui/shell/FavoritesBackend.h
    ui/shell/FavoritesDiscover.cpp
)

# Discover's front page: what is on it, and what was picked by hand.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    discover/FrontPicks.cpp
    discover/FrontPicks.h
    discover/FrontPlan.cpp
    discover/FrontPlan.h
    discover/ReviewWords.cpp
    discover/ReviewWords.h
    discover/PlayedRecord.cpp
    discover/PlayedRecord.h
    discover/InstallsLeft.cpp
    discover/InstallsLeft.h
    ui/shell/CreatorsBackend.cpp
    ui/shell/CreatorsBackend.h
    ui/shell/PlayedWith.cpp
    ui/shell/PlayedWith.h
    ui/shell/QueueLeft.cpp
    ui/shell/QueueLeft.h
    ui/shell/ReviewsBackend.cpp
    ui/shell/PackLinks.cpp
    ui/shell/PackLinks.h
    ui/shell/ReviewsPlayed.cpp
    ui/shell/ReviewsBackend.h
    ui/shell/StorefrontBackend.cpp
    ui/shell/StorefrontBackend.h
)

# The tail of round nine: the Java a crash asks for, fetched from the crash row, and the project a file with no record is, found by its bytes.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    ui/shell/CrashJava.cpp
    ui/shell/CrashJava.h
    ui/shell/SyncedFolders.cpp
    ui/shell/SyncedFolders.h
    ui/shell/InstanceContentLookup.cpp
)

# A friend's profile: the names, skins and capes Portal has seen other players wear, and the queue that asks Mojang.
set(LAUNCHER_SOURCES
    ${LAUNCHER_SOURCES}
    portalsocial/PlayerLog.cpp
    portalsocial/PlayerLog.h
    ui/shell/FriendsPlayers.cpp
    ui/shell/FriendsPlayers.h
    ui/shell/FriendsProfile.cpp
    ui/shell/FriendsProfile.h
)

if(WIN32)
    set(LAUNCHER_SOURCES
        sandbox/BoxRights.cpp
        sandbox/BoxRights.h
        sandbox/BoxStart.cpp
        console/WindowsConsole.h
        console/WindowsConsole.cpp
        ${LAUNCHER_SOURCES}
    )
endif()

######## The new interface (QML) ########
# Everything under qml/Portal goes into one resource, next to a generated
# qmldir so that `import Portal` works from qrc:/portal/qml. Both generated
# files are only rewritten when their content changes, otherwise every
# configure would rebuild the resource.
set(PORTAL_QML_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/qml/Portal")
set(PORTAL_QML_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/portal-qml")

function(portal_write_if_changed path content)
    set(existing "")
    if(EXISTS "${path}")
        file(READ "${path}" existing)
    endif()
    if(NOT existing STREQUAL content)
        file(WRITE "${path}" "${content}")
    endif()
endfunction()

file(GLOB_RECURSE PORTAL_QML_FILES CONFIGURE_DEPENDS RELATIVE "${PORTAL_QML_SOURCE_DIR}"
    "${PORTAL_QML_SOURCE_DIR}/*.qml"
    "${PORTAL_QML_SOURCE_DIR}/*.js"
    "${PORTAL_QML_SOURCE_DIR}/*.ttf"
    "${PORTAL_QML_SOURCE_DIR}/*.png"
    "${PORTAL_QML_SOURCE_DIR}/*.webp"
    "${PORTAL_QML_SOURCE_DIR}/*.jpg"
    "${PORTAL_QML_SOURCE_DIR}/*.qsb"
)
list(SORT PORTAL_QML_FILES)

set(PORTAL_QMLDIR "module Portal\n")
set(PORTAL_QRC "<!DOCTYPE RCC>\n<RCC version=\"1.0\">\n    <qresource prefix=\"/portal/qml/Portal\">\n")
foreach(portal_file IN LISTS PORTAL_QML_FILES)
    string(APPEND PORTAL_QRC "        <file alias=\"${portal_file}\">${PORTAL_QML_SOURCE_DIR}/${portal_file}</file>\n")
    if(portal_file MATCHES "\\.qml$")
        get_filename_component(portal_type "${portal_file}" NAME_WE)
        # A singleton says so in the first lines of its file.
        file(READ "${PORTAL_QML_SOURCE_DIR}/${portal_file}" portal_head LIMIT 512)
        string(REGEX MATCH "^([^\n]*\n)?([^\n]*\n)?([^\n]*\n)?" portal_head "${portal_head}")
        set(portal_prefix "")
        if(portal_head MATCHES "pragma Singleton")
            set(portal_prefix "singleton ")
        endif()
        string(APPEND PORTAL_QMLDIR "${portal_prefix}${portal_type} 1.0 ${portal_file}\n")
    endif()
endforeach()
string(APPEND PORTAL_QRC "        <file alias=\"qmldir\">${PORTAL_QML_GENERATED_DIR}/qmldir</file>\n    </qresource>\n</RCC>\n")

portal_write_if_changed("${PORTAL_QML_GENERATED_DIR}/qmldir" "${PORTAL_QMLDIR}")
portal_write_if_changed("${PORTAL_QML_GENERATED_DIR}/portal_qml.qrc" "${PORTAL_QRC}")

# The pages are read into Qt's own form here, once, and go into the program like that. Left to the launcher it reads them
# as text at the first start of every new build, and keeps the result in a folder that has to be read, checked and looked
# after from then on. The text stays in the program beside it, for a Qt that is not the one it was built with. The
# results go in by the dozen, or the compiler would start five hundred times.
set(PORTAL_QML_READ_SOURCES "")
if(TARGET Qt${QT_VERSION_MAJOR}::qmlcachegen)
    set(portal_read_dir "${PORTAL_QML_GENERATED_DIR}/read")
    set(portal_read_paths "")
    set(portal_batch "")
    set(portal_batch_files "")
    set(portal_batch_count 0)
    set(portal_batch_number 0)
    macro(portal_close_batch)
        if(portal_batch_count GREATER 0)
            set(portal_batch_source "${PORTAL_QML_GENERATED_DIR}/read_${portal_batch_number}.cpp")
            portal_write_if_changed("${portal_batch_source}" "${portal_batch}")
            set_source_files_properties("${portal_batch_source}" PROPERTIES OBJECT_DEPENDS "${portal_batch_files}" SKIP_PRECOMPILE_HEADERS ON)
            list(APPEND PORTAL_QML_READ_SOURCES "${portal_batch_source}")
            math(EXPR portal_batch_number "${portal_batch_number} + 1")
            set(portal_batch "")
            set(portal_batch_files "")
            set(portal_batch_count 0)
        endif()
    endmacro()
    foreach(portal_file IN LISTS PORTAL_QML_FILES)
        if(NOT portal_file MATCHES "\\.(qml|js)$")
            continue()
        endif()
        string(REPLACE "/" "_" portal_read "${portal_file}")
        set(portal_read "${portal_read_dir}/${portal_read}.cpp")
        add_custom_command(
            OUTPUT "${portal_read}"
            COMMAND Qt${QT_VERSION_MAJOR}::qmlcachegen --bare --only-bytecode --resource-path "/portal/qml/Portal/${portal_file}"
                    --resource "${PORTAL_QML_GENERATED_DIR}/portal_qml.qrc" -o "${portal_read}" "${PORTAL_QML_SOURCE_DIR}/${portal_file}"
            DEPENDS "${PORTAL_QML_SOURCE_DIR}/${portal_file}"
            COMMENT "Reading ${portal_file}"
            VERBATIM
        )
        list(APPEND portal_read_paths "/portal/qml/Portal/${portal_file}")
        string(APPEND portal_batch "#include \"${portal_read}\"\n")
        list(APPEND portal_batch_files "${portal_read}")
        math(EXPR portal_batch_count "${portal_batch_count} + 1")
        if(portal_batch_count EQUAL 24)
            portal_close_batch()
        endif()
    endforeach()
    portal_close_batch()
    file(MAKE_DIRECTORY "${portal_read_dir}")
    list(JOIN portal_read_paths "\n" portal_read_list)
    portal_write_if_changed("${PORTAL_QML_GENERATED_DIR}/read.rsp" "${portal_read_list}\n")
    # The end of this name is what asks the tool for the list.
    set(portal_read_index "${PORTAL_QML_GENERATED_DIR}/portal_qmlcache_loader.cpp")
    add_custom_command(
        OUTPUT "${portal_read_index}"
        COMMAND Qt${QT_VERSION_MAJOR}::qmlcachegen --resource-name portal_read -o "${portal_read_index}" "@${PORTAL_QML_GENERATED_DIR}/read.rsp"
        DEPENDS "${PORTAL_QML_GENERATED_DIR}/read.rsp"
        COMMENT "Listing the pages"
        VERBATIM
    )
    set_source_files_properties("${portal_read_index}" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    list(APPEND PORTAL_QML_READ_SOURCES "${portal_read_index}")
    set_property(SOURCE ui/shell/ShellWindow.cpp APPEND PROPERTY COMPILE_DEFINITIONS PORTAL_QML_READ)
endif()

qt_add_resources(LAUNCHER_RESOURCES
    resources/backgrounds/backgrounds.qrc
    resources/multimc/multimc.qrc
    resources/pe_dark/pe_dark.qrc
    resources/pe_light/pe_light.qrc
    resources/pe_colored/pe_colored.qrc
    resources/pe_blue/pe_blue.qrc
    resources/breeze_dark/breeze_dark.qrc
    resources/breeze_light/breeze_light.qrc
    resources/flat/flat.qrc
    resources/flat_white/flat_white.qrc
    resources/documents/documents.qrc
    resources/shaders/shaders.qrc
    resources/portal/portal.qrc
    minecraft/runtime/resources/portal_runtime.qrc
    "${PORTAL_QML_GENERATED_DIR}/portal_qml.qrc"
    "${CMAKE_CURRENT_BINARY_DIR}/../${Launcher_Branding_LogoQRC}"
    ui/shell/skin/skin.qrc
)

######## Windows resource files ########
if(WIN32)
    set(LAUNCHER_RCS ${CMAKE_CURRENT_BINARY_DIR}/../${Launcher_Branding_WindowsRC})
endif()

######## Precompiled Headers ###########

if(${Launcher_USE_PCH})
    message(STATUS "Using precompiled headers for applicable launcher targets")
    set(PRECOMPILED_HEADERS
        include/base.pch.hpp
        include/qtcore.pch.hpp
        include/qtgui.pch.hpp
    )
endif()

######## Translations ########
# Every language Portal keeps its own file for (i18n/launcher/<code>.ts, see i18n/README.md) is compiled with lrelease
# and built into the launcher, so the language that fits the PC is there from the very first window, with nothing to
# download and nothing to choose at install. Only the one in use is ever read: a .qm is opened when its language is
# picked. A language that is not finished is not offered (translations/TranslationsModel.cpp). It goes in the same way as the other resources (a .qrc
# compiled into Launcher_logic and named in main.cpp), so it needs no target of its own.
set(PORTAL_I18N_DIR "${CMAKE_SOURCE_DIR}/i18n")
set(PORTAL_QM_DIR "${CMAKE_CURRENT_BINARY_DIR}/i18n")
file(GLOB PORTAL_TS_FILES CONFIGURE_DEPENDS "${PORTAL_I18N_DIR}/launcher/*.ts")
set(PORTAL_I18N_QRC "<RCC>\n    <qresource prefix=\"/i18n\">\n")
foreach(ts ${PORTAL_TS_FILES})
    get_filename_component(code "${ts}" NAME_WE)
    set(qm "${PORTAL_QM_DIR}/launcher/${code}.qm")
    add_custom_command(OUTPUT "${qm}"
        COMMAND Qt6::lrelease -silent -nounfinished "${ts}" -qm "${qm}"
        DEPENDS "${ts}" Qt6::lrelease
        COMMENT "Compiling the ${code} translation"
        VERBATIM)
    string(APPEND PORTAL_I18N_QRC "        <file alias=\"launcher/${code}.qm\">${qm}</file>\n")
endforeach()

# Qt's own words for each of those languages (the buttons of a message box, a file dialog's labels, the browser's menu
# on a project page), from the Qt this build uses. Portal ships no translations folder, so they are built in too.
file(READ "${PORTAL_I18N_DIR}/languages.json" PORTAL_LANGUAGES_JSON)
string(JSON PORTAL_LANGUAGE_COUNT LENGTH "${PORTAL_LANGUAGES_JSON}" languages)
math(EXPR PORTAL_LANGUAGE_LAST "${PORTAL_LANGUAGE_COUNT} - 1")
set(PORTAL_QT_QM_COUNT 0)
set(PORTAL_QT_TRANSLATIONS "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}")
foreach(index RANGE ${PORTAL_LANGUAGE_LAST})
    string(JSON code GET "${PORTAL_LANGUAGES_JSON}" languages ${index} code)
    string(JSON kind ERROR_VARIABLE no_kind GET "${PORTAL_LANGUAGES_JSON}" languages ${index} launcher)
    if(NOT kind STREQUAL "bundled" OR code STREQUAL "en_US")
        continue()
    endif()
    foreach(module qtbase qtdeclarative qtwebengine)
        if(EXISTS "${PORTAL_QT_TRANSLATIONS}/${module}_${code}.qm")
            string(APPEND PORTAL_I18N_QRC "        <file alias=\"qt/${module}_${code}.qm\">${PORTAL_QT_TRANSLATIONS}/${module}_${code}.qm</file>\n")
            math(EXPR PORTAL_QT_QM_COUNT "${PORTAL_QT_QM_COUNT} + 1")
        elseif(EXISTS "${PORTAL_I18N_DIR}/qt/${module}_${code}.ts")
            # Qt does not speak this language: the words of it players meet come from i18n/qt instead.
            set(qm "${PORTAL_QM_DIR}/qt/${module}_${code}.qm")
            add_custom_command(OUTPUT "${qm}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${PORTAL_QM_DIR}/qt"
                COMMAND Qt6::lrelease -silent "${PORTAL_I18N_DIR}/qt/${module}_${code}.ts" -qm "${qm}"
                DEPENDS "${PORTAL_I18N_DIR}/qt/${module}_${code}.ts" Qt6::lrelease
                COMMENT "Compiling Qt's own words in ${code}"
                VERBATIM)
            string(APPEND PORTAL_I18N_QRC "        <file alias=\"qt/${module}_${code}.qm\">${qm}</file>\n")
        endif()
    endforeach()
endforeach()
message(STATUS "Translations: ${PORTAL_LANGUAGE_COUNT} languages known, ${PORTAL_QT_QM_COUNT} of Qt's own files built in")

string(APPEND PORTAL_I18N_QRC "        <file alias=\"languages.json\">${PORTAL_I18N_DIR}/languages.json</file>\n")
string(APPEND PORTAL_I18N_QRC "        <file alias=\"status.json\">${PORTAL_I18N_DIR}/launcher/status.json</file>\n")
string(APPEND PORTAL_I18N_QRC "    </qresource>\n</RCC>\n")
portal_write_if_changed("${PORTAL_QM_DIR}/portal_i18n.qrc" "${PORTAL_I18N_QRC}")
qt_add_resources(LAUNCHER_RESOURCES "${PORTAL_QM_DIR}/portal_i18n.qrc")

####### Targets ########

# Add executable
add_library(Launcher_logic STATIC ${LOGIC_SOURCES} ${LAUNCHER_SOURCES} ${LAUNCHER_RESOURCES} ${PORTAL_QML_READ_SOURCES})
target_include_directories(Launcher_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(Launcher_logic PUBLIC LAUNCHER_APPLICATION)

# PortalStatsAgentHash.h: the SHA-256 of the stats agent this build ships (libraries/portal-stats-agent)
target_include_directories(Launcher_logic PRIVATE "${PORTAL_STATS_AGENT_HASH_DIR}")
add_dependencies(Launcher_logic portal-stats-agent-hash)
# PortalAgentHash.h: the same for the agent (libraries/portal-agent)
target_include_directories(Launcher_logic PRIVATE "${PORTAL_AGENT_HASH_DIR}")
add_dependencies(Launcher_logic portal-agent-hash)

if(${Launcher_USE_PCH})
    target_precompile_headers(Launcher_logic PRIVATE ${PRECOMPILED_HEADERS})
endif()

# Only this one sees the headers of cubiomes, whose names are everybody's.
set_source_files_properties(worldspace/SeedMap.cpp PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/libraries")

if(WIN32)
    # which UDP ports the game has open, for voice chat in a friend's world
    target_link_libraries(Launcher_logic iphlpapi ws2_32)
endif()
target_link_libraries(Launcher_logic
    Launcher_murmur2
    Launcher_cubiomes
    exact-deflate
    ${ZSTD_TARGET}
    nbt++
    ${ZLIB_LIBRARIES}
    qdcss
    BuildConfig
    Qt${QT_VERSION_MAJOR}::Widgets
    # Required for WinRT
    $<$<STREQUAL:${CMAKE_SYSTEM_NAME},Windows>:WindowsApp>
)

# The update engine (libraries/portal-update), on Windows with MSVC. Elsewhere Portal updates through the
# system's own packages, and the port says so (updater/SelfUpdatePort.cpp finds the header or not).
if(TARGET portal_update)
    target_link_libraries(Launcher_logic portal_update)
endif()

# Qt Sql is only used to read the Modrinth App's instance database when
# importing from it; builds without it just skip that launcher.
if(TARGET Qt${QT_VERSION_MAJOR}::Sql)
    target_link_libraries(Launcher_logic Qt${QT_VERSION_MAJOR}::Sql)
    target_compile_definitions(Launcher_logic PUBLIC LAUNCHER_HAS_QTSQL)
endif()

# MinGW has three main methods of getting WinRT headers:
# - Finding and using a pre-installed Windows SDK
# - MSYS2
# - VCPKG
# Actually finding the Windows SDK on a given system is annoying. It's also annoying to install, as it'd be separate from a standalone MinGW toolchain. Thus, we don't exactly support it outside of MSVC
# MSYS2 will put the headers in the standard system directory when installed, so we don't need special handling and obviously support it
# VCPKG uses a custom CMake config file. That's what we're handling here
if(MINGW)
    include(CMakePushCheckState)
    include(CheckIncludeFileCXX)

    # Why doesn't CMake have an arg for this...............
    cmake_push_check_state()
    set(CMAKE_REQUIRED_QUIET TRUE)
    check_include_file_cxx("winrt/base.h" HAVE_WINRT)
    cmake_pop_check_state()

    # The core assumption is that if the include already exists, we're probably on MSYS2
    if(NOT HAVE_WINRT)
        # Otherwise a generic env with VCPKG (or poorly configured MSYS2 :< )
        find_package(cppwinrt CONFIG REQUIRED)
        set(USE_VCPKG_WINRT TRUE)
        target_link_libraries(Launcher_logic Microsoft::CppWinRT)
    endif()
endif()

if(TARGET PkgConfig::libqrencode)
    target_link_libraries(Launcher_logic PkgConfig::libqrencode)
else()
    target_include_directories(Launcher_logic PRIVATE ${LIBQRENCODE_INCLUDE_DIR})
    target_link_libraries(Launcher_logic ${LIBQRENCODE_LIBRARY})
endif()

if(TARGET PkgConfig::tomlplusplus)
    target_link_libraries(Launcher_logic PkgConfig::tomlplusplus)
else()
    target_link_libraries(Launcher_logic tomlplusplus::tomlplusplus)
endif()
if(TARGET PkgConfig::libarchive)
    target_link_libraries(Launcher_logic PkgConfig::libarchive)
else()
    target_link_libraries(Launcher_logic LibArchive::LibArchive)
endif()

if (Launcher_ENABLE_GAMEMODE)
    target_link_libraries(Launcher_logic PkgConfig::gamemode)
    # Must be public
    target_compile_definitions(Launcher_logic PUBLIC ENABLE_GAMEMODE)
endif()

target_link_libraries(Launcher_logic
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Xml
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Concurrent
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::NetworkAuth
    Qt${QT_VERSION_MAJOR}::OpenGL
    Qt${QT_VERSION_MAJOR}::WebSockets
    Qt${QT_VERSION_MAJOR}::Qml
    Qt${QT_VERSION_MAJOR}::Quick
    Qt${QT_VERSION_MAJOR}::QuickControls2
    ${Launcher_QT_DBUS}
    ${Launcher_QT_LIBS}
    # The skin renderer draws through Qt's rendering hardware interface, whose headers are private.
    Qt${QT_VERSION_MAJOR}::GuiPrivate
)
target_link_libraries(Launcher_logic
    cmark::cmark
    LocalPeer
    Launcher_rainbow
)
if(OPENSSL_FOUND)
    target_link_libraries(Launcher_logic OpenSSL::Crypto)
    # Public like the one below: the launcher itself is built with the same precompiled header.
    target_compile_definitions(Launcher_logic PUBLIC PORTAL_SIGN_IN)
endif()
if(TARGET LibDataChannel::LibDataChannel)
    target_link_libraries(Launcher_logic LibDataChannel::LibDataChannel)
    # Public: the class in PeerLink.h has more in it with the library.
    target_compile_definitions(Launcher_logic PUBLIC PORTAL_PEER_LINK)
endif()
if(Launcher_SOURCE_UPDATES)
    target_compile_definitions(Launcher_logic PUBLIC PORTAL_SOURCE_UPDATES)
endif()
if(TARGET Qt6::WebEngineQuick)
    target_link_libraries(Launcher_logic Qt6::WebEngineQuick)
endif()
if(WIN32)
    # window frame of the main window, and the adapter list and registry of the runtime
    target_link_libraries(Launcher_logic dwmapi dxgi pdh advapi32 crypt32 userenv)
endif()
if(Launcher_UI_DRIVER)
    # The driver feeds events in through Qt's platform interface.
    # It also reads where a QML object was declared, to say which code made the objects of a step,
    # and which items asked to be drawn again, to say what keeps a window drawing.
    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS GuiPrivate QmlPrivate QuickPrivate)
    target_compile_definitions(Launcher_logic PUBLIC LAUNCHER_UI_DRIVER)
    target_link_libraries(Launcher_logic Qt${QT_VERSION_MAJOR}::Test Qt${QT_VERSION_MAJOR}::GuiPrivate Qt${QT_VERSION_MAJOR}::QmlPrivate
                          Qt${QT_VERSION_MAJOR}::QuickPrivate)
endif()
if (TARGET ${Launcher_QT_DBUS})
    target_compile_definitions(Launcher_logic PUBLIC WITH_QTDBUS)
endif()

if(APPLE)
    set(CMAKE_MACOSX_RPATH 1)
    set(CMAKE_INSTALL_RPATH "@loader_path/../Frameworks/")

    if(Launcher_ENABLE_UPDATER)
        file(DOWNLOAD ${MACOSX_SPARKLE_DOWNLOAD_URL} ${CMAKE_BINARY_DIR}/Sparkle.tar.xz EXPECTED_HASH SHA256=${MACOSX_SPARKLE_SHA256})
        file(ARCHIVE_EXTRACT INPUT ${CMAKE_BINARY_DIR}/Sparkle.tar.xz DESTINATION ${CMAKE_BINARY_DIR}/frameworks/Sparkle)

        find_library(SPARKLE_FRAMEWORK Sparkle "${CMAKE_BINARY_DIR}/frameworks/Sparkle")
        add_compile_definitions(SPARKLE_ENABLED)
    endif()

    target_link_libraries(Launcher_logic
        "-framework AppKit"
        "-framework Carbon"
        "-framework Foundation"
        "-framework ApplicationServices"
        "-framework IOKit"
    )
    if(Launcher_ENABLE_UPDATER)
        target_link_libraries(Launcher_logic ${SPARKLE_FRAMEWORK})
    endif()
endif()

add_executable(${Launcher_Name} MACOSX_BUNDLE WIN32 main.cpp ${LAUNCHER_RCS})
if(TARGET Qt6::WebEngineQuick)
    target_compile_definitions(${Launcher_Name} PRIVATE PORTAL_WEB_DESCRIPTIONS)
endif()
target_link_options(${Launcher_Name} PRIVATE
    # /MANIFEST:NO disables generating a manifest file, we instead provide our own
    $<$<STREQUAL:${CMAKE_CXX_COMPILER_FRONTEND_VARIANT},MSVC>:/MANIFEST:NO>
)

if(${Launcher_USE_PCH})
    target_precompile_headers(${Launcher_Name} REUSE_FROM Launcher_logic)
endif()

target_link_libraries(${Launcher_Name} Launcher_logic)

if(DEFINED Launcher_APP_BINARY_NAME)
    set_target_properties(${Launcher_Name} PROPERTIES OUTPUT_NAME "${Launcher_APP_BINARY_NAME}")
endif()
portal_version_info(${Launcher_Name} "${Launcher_DisplayName}")
if(DEFINED Launcher_BINARY_RPATH)
    SET_TARGET_PROPERTIES(${Launcher_Name} PROPERTIES INSTALL_RPATH "${Launcher_BINARY_RPATH}")
endif()

if(DEFINED Launcher_APP_BINARY_DEFS)
    target_compile_definitions(${Launcher_Name} PRIVATE ${Launcher_APP_BINARY_DEFS})
    target_compile_definitions(Launcher_logic PRIVATE ${Launcher_APP_BINARY_DEFS})
endif()

install(TARGETS ${Launcher_Name}
    RUNTIME_DEPENDENCY_SET LAUNCHER_DEPENDENCY_SET
    BUNDLE DESTINATION "." COMPONENT Runtime
    LIBRARY DESTINATION ${LIBRARY_DEST_DIR} COMPONENT Runtime
    RUNTIME DESTINATION ${BINARY_DEST_DIR} COMPONENT Runtime
    FRAMEWORK DESTINATION ${FRAMEWORK_DEST_DIR} COMPONENT Runtime
)

# Symbol files. A Release build writes one for each program but never ships it: it goes into the "symbols"
# component, which a plain install leaves out, and CI attaches it to the GitHub release on its own, where
# tools/read-crash.ps1 finds it to turn a crash report's addresses into functions and lines.
# /DEBUG turns off /OPT:REF and /OPT:ICF, so they are asked for again: the program is the same without it.
function(portal_release_symbols target)
    if(NOT CMAKE_CXX_LINKER_SUPPORTS_PDB)
        return()
    endif()
    if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:/DEBUG:FULL;/OPT:REF;/OPT:ICF>")
    endif()
    # Debug builds keep theirs beside the program, as before.
    install(FILES $<TARGET_PDB_FILE:${target}> DESTINATION ${BINARY_DEST_DIR} CONFIGURATIONS Debug RelWithDebInfo OPTIONAL)
    install(FILES $<TARGET_PDB_FILE:${target}> DESTINATION . COMPONENT symbols EXCLUDE_FROM_ALL OPTIONAL)
endfunction()
portal_release_symbols(${Launcher_Name})

if(Launcher_BUILD_UPDATER)
    # Updater
    add_library(prism_updater_logic STATIC ${PRISMUPDATER_SOURCES} ${TASKS_SOURCES})
    target_include_directories(prism_updater_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    # The updater never writes into an instance, so it does without the store and its file rights.
    target_compile_definitions(prism_updater_logic PUBLIC LAUNCHER_NO_STORE)

    if(${Launcher_USE_PCH})
        target_precompile_headers(prism_updater_logic PRIVATE ${PRECOMPILED_HEADERS})
    endif()

    target_link_libraries(prism_updater_logic
        ${ZLIB_LIBRARIES}
        BuildConfig
        Qt${QT_VERSION_MAJOR}::Widgets
        Qt${QT_VERSION_MAJOR}::Core
        Qt${QT_VERSION_MAJOR}::Network
        ${Launcher_QT_LIBS}
        cmark::cmark
        # Required for WinRT
        $<$<STREQUAL:${CMAKE_SYSTEM_NAME},Windows>:WindowsApp>
        $<$<BOOL:${USE_VCPKG_WINRT}>:Microsoft::CppWinRT>
    )
    if(TARGET PkgConfig::libarchive)
        target_link_libraries(prism_updater_logic PkgConfig::libarchive)
    else()
        target_link_libraries(prism_updater_logic LibArchive::LibArchive)
    endif()
    # What says that a download is Portal's
    if(TARGET portal_update)
        target_link_libraries(prism_updater_logic portal_update)
    endif()

    add_executable("${Launcher_Name}_updater" WIN32 updater/prismupdater/updater_main.cpp)
    target_sources("${Launcher_Name}_updater" PRIVATE updater/prismupdater/updater.exe.manifest)
    target_link_libraries("${Launcher_Name}_updater" prism_updater_logic)

    if(${Launcher_USE_PCH})
        target_precompile_headers("${Launcher_Name}_updater" REUSE_FROM prism_updater_logic)
    endif()

    if(DEFINED Launcher_APP_BINARY_NAME)
        set_target_properties("${Launcher_Name}_updater" PROPERTIES OUTPUT_NAME "${Launcher_APP_BINARY_NAME}_updater")
    endif()
    portal_version_info("${Launcher_Name}_updater" "${Launcher_DisplayName} Updater")
    if(DEFINED Launcher_BINARY_RPATH)
        SET_TARGET_PROPERTIES("${Launcher_Name}_updater" PROPERTIES INSTALL_RPATH "${Launcher_BINARY_RPATH}")
    endif()

    install(TARGETS "${Launcher_Name}_updater"
        BUNDLE DESTINATION "." COMPONENT Runtime
        LIBRARY DESTINATION ${LIBRARY_DEST_DIR} COMPONENT Runtime
        RUNTIME DESTINATION ${BINARY_DEST_DIR} COMPONENT Runtime
        FRAMEWORK DESTINATION ${FRAMEWORK_DEST_DIR} COMPONENT Runtime
    )

    portal_release_symbols(${Launcher_Name}_updater)
endif()

if(WIN32 OR (DEFINED Launcher_BUILD_FILELINKER AND Launcher_BUILD_FILELINKER))
    # File link
    add_library(filelink_logic STATIC ${LINKEXE_SOURCES})

    target_include_directories(filelink_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

    if(${Launcher_USE_PCH})
        target_precompile_headers(filelink_logic PRIVATE ${PRECOMPILED_HEADERS})
    endif()

    target_link_libraries(filelink_logic
        BuildConfig
        Qt${QT_VERSION_MAJOR}::Widgets
        Qt${QT_VERSION_MAJOR}::Core
        Qt${QT_VERSION_MAJOR}::Network
        # Qt${QT_VERSION_MAJOR}::Concurrent
        ${Launcher_QT_LIBS}
        # Required for WinRT
        $<$<STREQUAL:${CMAKE_SYSTEM_NAME},Windows>:WindowsApp>
        $<$<BOOL:${USE_VCPKG_WINRT}>:Microsoft::CppWinRT>
    )

    add_executable("${Launcher_Name}_filelink" WIN32 filelink/filelink_main.cpp)
    target_sources("${Launcher_Name}_filelink" PRIVATE filelink/filelink.exe.manifest)

    if(${Launcher_USE_PCH})
        target_precompile_headers("${Launcher_Name}_filelink" REUSE_FROM filelink_logic)
    endif()

    # HACK: Fix manifest issues with Ninja in release mode (and only release mode) and MSVC
    # I have no idea why this works or why it's needed. UPDATE THIS IF YOU EDIT THE MANIFEST!!! -@getchoo
    # Thank you 2018 CMake mailing list thread https://cmake.cmake.narkive.com/LnotZXus/conflicting-msvc-manifests
    if(MSVC)
        set_property(TARGET "${Launcher_Name}_filelink" PROPERTY LINK_FLAGS "/MANIFESTUAC:level='requireAdministrator'")
    endif()

    target_link_libraries("${Launcher_Name}_filelink" filelink_logic)

    if(DEFINED Launcher_APP_BINARY_NAME)
        set_target_properties("${Launcher_Name}_filelink" PROPERTIES OUTPUT_NAME "${Launcher_APP_BINARY_NAME}_filelink")
    endif()
    portal_version_info("${Launcher_Name}_filelink" "${Launcher_DisplayName} File Links")
    if(DEFINED Launcher_BINARY_RPATH)
        SET_TARGET_PROPERTIES("${Launcher_Name}_filelink" PROPERTIES INSTALL_RPATH "${Launcher_BINARY_RPATH}")
    endif()

    install(TARGETS "${Launcher_Name}_filelink"
        BUNDLE DESTINATION "." COMPONENT Runtime
        LIBRARY DESTINATION ${LIBRARY_DEST_DIR} COMPONENT Runtime
        RUNTIME DESTINATION ${BINARY_DEST_DIR} COMPONENT Runtime
        FRAMEWORK DESTINATION ${FRAMEWORK_DEST_DIR} COMPONENT Runtime
    )

    portal_release_symbols(${Launcher_Name}_filelink)
endif()

if (UNIX AND APPLE AND Launcher_ENABLE_UPDATER)
    # Add Sparkle updater
    # It has to be copied here instead of just allowing fixup_bundle to install it, otherwise essential parts of
    # the framework aren't installed
    install(DIRECTORY ${MACOSX_SPARKLE_DIR}/Sparkle.framework DESTINATION ${FRAMEWORK_DEST_DIR} USE_SOURCE_PERMISSIONS)
endif()

# Set basic compiler warning/error flags for all targets
get_directory_property(Launcher_TARGETS BUILDSYSTEM_TARGETS)
foreach(target ${Launcher_TARGETS})
    # TODO: Fix unused parameter warnings (/wd4100, -Wno-unused-parameter, etc)
    if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        target_compile_options(${target} PRIVATE
            /W4 /permissive- /wd4100
            $<$<STREQUAL:${CMAKE_CXX_COMPILER_ID},Clang>:-Wno-missing-field-initializers -Wno-missing-designated-field-initializers>
        )
        # /STACK sets the stack reserve size, ATL's pack list needs 3-4 MiB as of November 2022, provide 8 MiB
        target_link_options(${target} PRIVATE /STACK:8388608)
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wno-missing-field-initializers
        )
    endif()

    # Wrangle in windows.h and its nastiness
    # https://learn.microsoft.com/en-us/windows/win32/winprog/using-the-windows-headers
    target_compile_definitions(${target} PRIVATE
        $<$<STREQUAL:${CMAKE_SYSTEM_NAME},Windows>:WIN32_LEAN_AND_MEAN NOGDI NOMINMAX WINRT_LEAN_AND_MEAN>
    )
endforeach()

set_target_properties(${Launcher_TARGETS} PROPERTIES COMPILE_WARNING_AS_ERROR ${Launcher_WARNING_AS_ERROR})

# NOTE: Universal macOS builds (i.e., `CMAKE_OSX_ARCHITECTURES="x86_64;arm64") emit benign warnings for duplicate libraries
# lld-link on Windows fails warns with `found both wWinMain and WinMain; using latter`
# TODO: Maybe fix this...?
if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR (MSVC AND (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_LINKER_TYPE STREQUAL "LLD"))))
    set_target_properties(${Launcher_TARGETS} PROPERTIES LINK_WARNING_AS_ERROR ${Launcher_WARNING_AS_ERROR})
endif()


#### The bundle mess! ####
# Bundle utilities are used to complete packages for different platforms - they add all the libraries that would otherwise be missing on the target system.
# NOTE: it seems that this absolutely has to be here, and nowhere else.
if(WIN32 OR (UNIX AND APPLE))
    if(WIN32)
        # Qt Sql pulls in every database driver plugin; only SQLite is used (Modrinth App import).
        # --qmldir makes windeployqt read the interface's QML and ship only the QML modules it imports.
        set(QT_DEPLOY_TOOL_OPTIONS "--no-opengl-sw --qmldir \"${CMAKE_CURRENT_SOURCE_DIR}/qml\" --no-system-d3d-compiler --no-system-dxc-compiler --skip-plugin-types generic --exclude-plugins qsqlodbc,qsqlpsql,qsqlibase,qsqlmimer,qsqloci,qsqlmysql")
    else()
        # The same for macdeployqt: the interface is compiled in, so the QML modules it imports
        # are only found by reading its source. They land in Contents/Resources/qml.
        set(QT_DEPLOY_TOOL_OPTIONS "\"-qmldir=${CMAKE_CURRENT_SOURCE_DIR}/qml\"")
    endif()

    qt_generate_deploy_script(
        TARGET ${Launcher_Name}
        OUTPUT_SCRIPT QT_DEPLOY_SCRIPT
        CONTENT "
        qt_deploy_runtime_dependencies(
            EXECUTABLE ${BINARY_DEST_DIR}/$<TARGET_FILE_NAME:${Launcher_Name}>
            BIN_DIR ${BINARY_DEST_DIR}
            LIBEXEC_DIR ${LIBRARY_DEST_DIR}
            LIB_DIR ${LIBRARY_DEST_DIR}
            PLUGINS_DIR ${PLUGIN_DEST_DIR}
            NO_OVERWRITE
            NO_TRANSLATIONS
            NO_COMPILER_RUNTIME
            DEPLOY_TOOL_OPTIONS ${QT_DEPLOY_TOOL_OPTIONS}
        )"
    )

    # Bundle our linked dependencies
    install(
        RUNTIME_DEPENDENCY_SET LAUNCHER_DEPENDENCY_SET
        COMPONENT bundle
        DIRECTORIES
            $ENV{PATH}
            ${CMAKE_SYSTEM_LIBRARY_PATH}
            ${QT_LIBS_DIR}
            ${QT_LIBEXECS_DIR}
        PRE_EXCLUDE_REGEXES
            "^(api-ms-win|ext-ms)-.*\\.dll$"
            # FIXME: Why aren't these caught by the below regex???
            "^azure.*\\.dll$"
            "^vcruntime.*\\.dll$"
        POST_EXCLUDE_REGEXES
            "system32"
        LIBRARY DESTINATION ${LIBRARY_DEST_DIR}
        RUNTIME DESTINATION ${BINARY_DEST_DIR}
        FRAMEWORK DESTINATION ${FRAMEWORK_DEST_DIR}
    )
    # Deploy Qt plugins
    install(
        SCRIPT ${QT_DEPLOY_SCRIPT}
        COMPONENT bundle
    )

    # Add qt.conf - this makes Qt stop looking for things outside the bundle
    if(APPLE)
        # macdeployqt wrote one already; this replaces it with the same paths. Left empty, Qt would
        # look for plugins in Contents/plugins (found only because most Mac disks ignore case) and
        # for QML modules in Contents/qml, where nothing is.
        install(
            CODE "file(WRITE \"\${CMAKE_INSTALL_PREFIX}/${RESOURCES_DEST_DIR}/qt.conf\" \"[Paths]\\nPlugins = PlugIns\\nImports = Resources/qml\\nQmlImports = Resources/qml\\n\")"
            COMPONENT bundle
        )
    else()
        install(
            CODE "file(WRITE \"\${CMAKE_INSTALL_PREFIX}/${RESOURCES_DEST_DIR}/qt.conf\" \" \")"
            COMPONENT bundle
        )
    endif()
    # Add qtlogging.ini as a config file
    install(
        FILES "qtlogging.ini"
        DESTINATION ${RESOURCES_DEST_DIR}
        COMPONENT bundle
    )
endif()

find_program(CLANG_FORMAT clang-format OPTIONAL)
if(CLANG_FORMAT)
    message(STATUS "Creating clang-format target")
    add_custom_target(
        clang-format
        COMMAND ${CLANG_FORMAT} -i --style=file:${CMAKE_SOURCE_DIR}/.clang-format ${LOGIC_SOURCES} ${LAUNCHER_SOURCES} ${PRISMUPDATER_SOURCES} ${LINKEXE_SOURCES} ${PRECOMPILED_HEADERS}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )
else()
    message(WARNING "Unable to find `clang-format`. Not creating custom target")
endif()
