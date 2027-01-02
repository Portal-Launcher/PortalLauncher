project(tests)
include(ECMAddTests)
include(ECMMarkAsTest)
include(ECMMarkNonGuiExecutable)

set(TEST_SOURCES
    FileSystem_test.cpp
    GZip_test.cpp
    GradleSpecifier_test.cpp
    MojangVersionFormat_test.cpp
    Library_test.cpp
    ResourcePackParse_test.cpp
    TexturePackParse_test.cpp
    DataPackParse_test.cpp
    ShaderPackParse_test.cpp
    WorldSaveParse_test.cpp
    ParseUtils_test.cpp
    Task_test.cpp
    INIFile_test.cpp
    JavaVersion_test.cpp
    Packwiz_test.cpp
    Index_test.cpp
    Version_test.cpp
    ModrinthUrl_test.cpp
    MetaComponentParse_test.cpp
    CatPack_test.cpp
    XmlLogs_test.cpp
    Commandline_test.cpp
)

# NOTE(@getchoo): Very funny way of aliasing the Qt generated `main` test functions to respective filenames
# This is required for any test file passed to `create_test_sourcelist()`
foreach(src ${TEST_SOURCES})
    cmake_path(GET src STEM funcName)
    set_source_files_properties(${src} PROPERTIES COMPILE_DEFINITIONS main=${funcName})
    list(APPEND TEST_NAMES ${funcName})
endforeach()

create_test_sourcelist(DRIVER_SOURCES LauncherTests.cpp ${TEST_SOURCES})
add_executable(LauncherTests ${DRIVER_SOURCES})
target_link_libraries(LauncherTests PRIVATE Launcher_logic Qt${QT_VERSION_MAJOR}::Test)

# Add back some stuff ECMAddTests would (https://api.kde.org/ecm/module/ECMAddTests.html)
ecm_mark_as_test(LauncherTests)
# NOTE(@getchoo): This is only for parity with our previous configurations, which all had no GUI
# In the future this might change....and I don't know how to handle it right now. Have fun!
ecm_mark_nongui_executable(LauncherTests)
# "The tests will be build with -DQT_FORCE_ASSERTS to enable assertions in the test executable even for release builds"
target_compile_definitions(LauncherTests PRIVATE QT_FORCE_ASSERTS)

foreach(test ${TEST_NAMES})
    string(REPLACE "_test" "" display_name ${test})
    add_test(NAME ${display_name} COMMAND LauncherTests ${test})
endforeach()

# The fork's own tests, one executable each.
ecm_add_test(ResourceMetadata_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ResourceMetadata)

ecm_add_test(MediaUtils_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME MediaUtils)

ecm_add_test(ModrinthShared_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModrinthShared)

ecm_add_test(ContentCache_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ContentCache)

ecm_add_test(ContentSwap_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ContentSwap)

ecm_add_test(SameMods_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SameMods)

ecm_add_test(WorldMods_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WorldMods)

ecm_add_test(WorkerTask_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WorkerTask)

ecm_add_test(UpdateTagFilter_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME UpdateTagFilter)

ecm_add_test(DesktopIntegration_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME DesktopIntegration)
target_compile_definitions(DesktopIntegration PRIVATE
    PORTAL_DESKTOP_FILE="${CMAKE_SOURCE_DIR}/program_info/io.github.portal_launcher.PortalLauncher.desktop.in")

ecm_add_test(UpdateManifest_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME UpdateManifest)

ecm_add_test(ReleaseChecksum_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ReleaseChecksum)

ecm_add_test(SelfUpdate_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SelfUpdate)

# A Mac with the updater in it has another one for the classic window
if(NOT (APPLE AND Launcher_ENABLE_UPDATER))
    ecm_add_test(ClassicUpdater_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
        TEST_NAME ClassicUpdater)
endif()

ecm_add_test(LauncherScanner_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME LauncherScanner)

ecm_add_test(CrashAnalyzer_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashAnalyzer)

ecm_add_test(ShellStore_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShellStore)

ecm_add_test(SnowField_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SnowField)

ecm_add_test(FriendNotes_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME FriendNotes)

ecm_add_test(ShellCovers_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShellCovers)

ecm_add_test(ShellLibraryView_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShellLibraryView)

ecm_add_test(InstanceBackend_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME InstanceBackend)

ecm_add_test(HomeSessions_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME HomeSessions)

ecm_add_test(Evenings_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Evenings)

ecm_add_test(Lifetime_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Lifetime)

ecm_add_test(GameStats_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME GameStats)

ecm_add_test(Shots_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Shots)

ecm_add_test(ServersDat_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ServersDat)

ecm_add_test(HomeScan_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME HomeScan)

ecm_add_test(HomeShade_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME HomeShade)

ecm_add_test(Wardrobe_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Wardrobe)

# a program of its own, so that a failure on Windows says why
ecm_add_test(ResourceFolderModel_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ResourceFolderModel)

ecm_add_test(SettingsBackend_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SettingsBackend)

ecm_add_test(WindowPlace_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WindowPlace)

ecm_add_test(OptionsDocument_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME OptionsDocument)

ecm_add_test(SyncRules_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SyncRules)

ecm_add_test(SyncValues_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SyncValues)

ecm_add_test(SyncStore_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SyncStore)

ecm_add_test(SyncEngine_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SyncEngine)

ecm_add_test(SyncDisplay_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SyncDisplay)

ecm_add_test(SettingsSync_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SettingsSync)

ecm_add_test(SyncLaunch_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SyncLaunch)

# Starts the built launcher hidden against a data folder with damaged instances. Only where the
# scripted-run driver is built in, and only on Windows (the script is PowerShell).
if(Launcher_UI_DRIVER AND WIN32)
    find_program(POWERSHELL_EXECUTABLE NAMES powershell pwsh)
    if(POWERSHELL_EXECUTABLE)
        foreach(case IN ITEMS none scene load)
            set(test_name ShellSmoke)
            if(case STREQUAL "scene")
                set(test_name ShellFallbackScene)
            elseif(case STREQUAL "load")
                set(test_name ShellFallbackLoad)
            endif()
            add_test(NAME ${test_name}
                COMMAND ${POWERSHELL_EXECUTABLE} -NoProfile -ExecutionPolicy Bypass
                    -File ${CMAKE_CURRENT_SOURCE_DIR}/shell_smoke.ps1
                    -Exe $<TARGET_FILE:${Launcher_Name}> -Repo ${CMAKE_SOURCE_DIR} -Fail ${case})
            set_tests_properties(${test_name} PROPERTIES TIMEOUT 240 LABELS "shell")
        endforeach()
        # Closing while a job runs, close then reopen, remove and undo, a refusing recycle bin, pack
        # exports and a world backup that cannot be written, each in a hidden run of its own.
        add_test(NAME ShellReliability
            COMMAND ${POWERSHELL_EXECUTABLE} -NoProfile -ExecutionPolicy Bypass
                -File ${CMAKE_CURRENT_SOURCE_DIR}/shell_reliability.ps1
                -Exe $<TARGET_FILE:${Launcher_Name}> -Repo ${CMAKE_SOURCE_DIR})
        set_tests_properties(ShellReliability PROPERTIES TIMEOUT 420 LABELS "shell")
    endif()
endif()

ecm_add_test(ArchiveSources_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ArchiveSources)

ecm_add_test(Reliability_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Reliability)

ecm_add_test(SocialLink_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SocialLink)

ecm_add_test(SocialJson_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SocialJson)

ecm_add_test(ProfileLink_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ProfileLink)

ecm_add_test(PackState_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PackState)

ecm_add_test(Discover_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Discover)

ecm_add_test(DiscoverInstall_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME DiscoverInstall)

ecm_add_test(Onboarding_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Onboarding)

# Portal Runtime (launcher/minecraft/runtime). No test opens a window or touches anything but a
# temporary folder and a child process it started itself.
function(portal_runtime_test name)
    ecm_add_test(Runtime${name}_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
        TEST_NAME Runtime${name})
    target_compile_definitions(Runtime${name} PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/testdata/runtime")
endfunction()

ecm_add_test(ModLinks_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModLinks)
ecm_add_test(ModKeep_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModKeep)

portal_runtime_test(McVersion)
portal_runtime_test(JvmFlags)
portal_runtime_test(JvmPolicy)
portal_runtime_test(ModTable)
portal_runtime_test(ModResolver)
portal_runtime_test(LoaderInjection)
portal_runtime_test(LoaderNeeds)
portal_runtime_test(ModCheck)
portal_runtime_test(ModrinthClient)
portal_runtime_test(GpuPreference)
portal_runtime_test(ProcessTuning)
portal_runtime_test(LaunchTimeline)
portal_runtime_test(Benchmark)
portal_runtime_test(Bisect)
portal_runtime_test(Launch)

ecm_add_test(ShellPalette_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShellPalette)

ecm_add_test(InstanceLeftovers_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME InstanceLeftovers)

ecm_add_test(SkinKit_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SkinKit)

ecm_add_test(SettingsPolish_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SettingsPolish)

ecm_add_test(PolishFront_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PolishFront)

ecm_add_test(InstancePolish_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME InstancePolish)

ecm_add_test(InstanceContentPolish_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME InstanceContentPolish)

ecm_add_test(PortalPerf_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PortalPerf)

ecm_add_test(FriendsSessions_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME FriendsSessions)

ecm_add_test(SettingsIndex_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SettingsIndex)

ecm_add_test(PlayFlow_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PlayFlow)

ecm_add_test(SettingsFind_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SettingsFind)
# It reads the settings panes as they are in the tree.
target_compile_definitions(SettingsFind PRIVATE SETTINGS_QML_DIR="${CMAKE_SOURCE_DIR}/launcher/qml/Portal/settings")

ecm_add_test(HelpPages_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME HelpPages)
# It reads the launcher's sources for the help page names they ask for.
target_compile_definitions(HelpPages PRIVATE LAUNCHER_SOURCE_DIR="${CMAKE_SOURCE_DIR}/launcher" SOURCE_ROOT="${CMAKE_SOURCE_DIR}")

ecm_add_test(Updates_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Updates)

ecm_add_test(StoreCause_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME StoreCause)

ecm_add_test(NoticeBook_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME NoticeBook)

ecm_add_test(DesktopNote_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME DesktopNote)

ecm_add_test(Housekeeping_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Housekeeping)

ecm_add_test(SeedMap_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SeedMap)

ecm_add_test(WorldSpace_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WorldSpace)

ecm_add_test(WorldKeep_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WorldKeep)

ecm_add_test(PackChanges_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PackChanges)

ecm_add_test(PackLive_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PackLive)

ecm_add_test(RunNotes_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME RunNotes)

ecm_add_test(HelpNotes_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME HelpNotes)

ecm_add_test(HelpReport_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME HelpReport)

ecm_add_test(Keeper_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Keeper)

ecm_add_test(Shelf_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Shelf)

ecm_add_test(ShutdownWait_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShutdownWait)

ecm_add_test(MakeWay_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME MakeWay)

ecm_add_test(Connection_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Connection)

ecm_add_test(WorldTrial_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WorldTrial)

ecm_add_test(ZipAgain_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ZipAgain)

ecm_add_test(WorldBackups_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WorldBackups)

ecm_add_test(SmallerFiles_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SmallerFiles)

ecm_add_test(BackupVault_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME BackupVault)

ecm_add_test(StoreShare_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME StoreShare)

ecm_add_test(SkinHistory_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SkinHistory)

ecm_add_test(SettingsRank_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SettingsRank)
# The table of questions is held against the panes as they are in the tree.
target_compile_definitions(SettingsRank PRIVATE SETTINGS_QML_DIR="${CMAKE_SOURCE_DIR}/launcher/qml/Portal/settings")

ecm_add_test(CrashRepair_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashRepair)

ecm_add_test(Standstill_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Standstill)

ecm_add_test(CrashPost_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashPost)

ecm_add_test(LogRuns_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME LogRuns)

ecm_add_test(CrashBook_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashBook)

ecm_add_test(CrashTrace_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashTrace)

ecm_add_test(DiscoverFront_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME DiscoverFront)

ecm_add_test(WholeOrNot_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WholeOrNot)

ecm_add_test(Killed_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Killed)

ecm_add_test(FolderSwap_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME FolderSwap)

ecm_add_test(PackChange_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PackChange)

ecm_add_test(PlayersFiles_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PlayersFiles)

ecm_add_test(InstanceUpdate_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME InstanceUpdate)

ecm_add_test(KeptFile_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME KeptFile)

ecm_add_test(Leaving_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Leaving)

ecm_add_test(ServerPinger_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ServerPinger)

ecm_add_test(ModHold_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModHold)

ecm_add_test(LaunchEnding_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME LaunchEnding)

ecm_add_test(Favorites_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Favorites)

ecm_add_test(CrashJava_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashJava)

ecm_add_test(Hardware_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Hardware)

ecm_add_test(Restart_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Restart)

ecm_add_test(SetAside_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SetAside)

ecm_add_test(ModrinthSharedJoin_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModrinthSharedJoin)

ecm_add_test(PlayerLog_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PlayerLog)

ecm_add_test(DiscordPresence_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME DiscordPresence)

ecm_add_test(NextPc_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME NextPc)

ecm_add_test(PortalAccount_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PortalAccount)
# The statistics agent's hook adds only the jar this build made.
target_compile_definitions(PortalAccount PRIVATE PORTAL_STATS_AGENT_JAR="${PORTAL_STATS_AGENT_JAR}")
ecm_add_test(Chat_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Chat)
ecm_add_test(PeerStranger_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PeerStranger)
# Looking after the game and its Java: whole files, resumed downloads, Java builds to avoid, synced folders.
ecm_add_test(GameFiles_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME GameFiles)
ecm_add_test(ResumableSink_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Network Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ResumableSink)
# With the updater's copy of the requests, which run without the whole launcher around them.
if(Launcher_BUILD_UPDATER)
    set(REDIRECTS_LOGIC prism_updater_logic)
else()
    set(REDIRECTS_LOGIC Launcher_logic)
endif()
ecm_add_test(Redirects_test.cpp LINK_LIBRARIES ${REDIRECTS_LOGIC} Qt${QT_VERSION_MAJOR}::Network Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Redirects)
ecm_add_test(SealedStore_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SealedStore)
ecm_add_test(JavaCare_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME JavaCare)
ecm_add_test(CloudFolders_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CloudFolders)
ecm_add_test(FolderMove_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME FolderMove)
ecm_add_test(LogScrub_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME LogScrub)
ecm_add_test(AnonymizeLog_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME AnonymizeLog)
ecm_add_test(CrashReport_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashReport)

ecm_add_test(ModrinthSignIn_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModrinthSignIn)
ecm_add_test(SignIn_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SignIn)
ecm_add_test(CleanHtml_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CleanHtml)
# It reads the pages' sources for texts that could be taken for HTML.
target_compile_definitions(CleanHtml PRIVATE QML_SOURCE_DIR="${CMAKE_SOURCE_DIR}/launcher/qml")

ecm_add_test(InstanceCfgRules_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME InstanceCfgRules)

ecm_add_test(LogConsole_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME LogConsole)

ecm_add_test(GameOptions_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME GameOptions)

ecm_add_test(ExportFiles_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ExportFiles)

ecm_add_test(SecretScan_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SecretScan)

ecm_add_test(PrivateServers_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PrivateServers)

ecm_add_test(ExportSift_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ExportSift)

ecm_add_test(Cli_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Cli)

ecm_add_test(ThemeFile_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ThemeFile)

ecm_add_test(StatsAgent_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME StatsAgent)
# It checks the jar this build made against the SHA-256 the launcher was built with.
target_compile_definitions(StatsAgent PRIVATE PORTAL_STATS_AGENT_JAR="${PORTAL_STATS_AGENT_JAR}")
ecm_add_test(AgentJar_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME AgentJar)
target_compile_definitions(AgentJar PRIVATE PORTAL_AGENT_JAR="${PORTAL_AGENT_SHIPPED_JAR}")

ecm_add_test(LanguageFonts_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Gui Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME LanguageFonts)

if (UNIX)
    ecm_add_test(UnixLaunch_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
        TEST_NAME UnixLaunch)
endif()

if (UNIX AND Launcher_BUILD_UPDATER)
    ecm_add_test(AppImageFile_test.cpp LINK_LIBRARIES prism_updater_logic Qt${QT_VERSION_MAJOR}::Test
        TEST_NAME AppImageFile)
endif()

if (LINUX)
    ecm_add_test(LinuxJoysticks_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
        TEST_NAME LinuxJoysticks)
endif()

ecm_add_test(ArchiveRules_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ArchiveRules)
ecm_add_test(Unpack_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Unpack)

#[[
# TODO(@getchoo): Use this when we can use CMake 4.4 as our minimum version....one day
discover_tests(
    COMMAND LauncherTests
    DISCOVERY_ARGS -N
    DISCOVERY_MATCH "^(.+)$"
    TEST_NAME "\\1"
    TEST_ARGS "\\1"
)
]]#

ecm_add_test(FittingBuild_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME FittingBuild)

ecm_add_test(ModConfig_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModConfig)

ecm_add_test(Translations_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Translations)

ecm_add_test(GitHubPacks_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME GitHubPacks)

ecm_add_test(PackPieces_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test ${ZLIB_LIBRARIES}
    TEST_NAME PackPieces)

ecm_add_test(Recipes_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Gui Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Recipes)

ecm_add_test(MoveVersion_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME MoveVersion)

# The sandbox is made by Windows, and its rules are about the paths there.
if(WIN32)
    ecm_add_test(GameBox_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
        TEST_NAME GameBox)
    # A program that tries what a bad mod would, in the sandbox and out of it.
    find_package(Java 11 REQUIRED COMPONENTS Development)
    include(UseJava)
    set(CMAKE_JAVA_COMPILE_FLAGS --release 8 -Xlint:-options -encoding UTF-8)
    add_jar(portal_sandbox_probe testdata/GameBox/Probe.java)
    get_target_property(PORTAL_SANDBOX_PROBE portal_sandbox_probe JAR_FILE)
    add_dependencies(GameBox portal_sandbox_probe)
    if(TARGET portal-agent)
        add_dependencies(GameBox portal-agent)
    endif()
    target_compile_definitions(GameBox PRIVATE
        PORTAL_TEST_JAVA="${Java_JAVA_EXECUTABLE}"
        PORTAL_TEST_PROBE="${PORTAL_SANDBOX_PROBE}"
        PORTAL_TEST_AGENT="${PORTAL_AGENT_SHIPPED_JAR}")
endif()
