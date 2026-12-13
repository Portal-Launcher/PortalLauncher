project(tests)

ecm_add_test(ResourceMetadata_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ResourceMetadata)

ecm_add_test(MediaUtils_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME MediaUtils)

ecm_add_test(ModrinthShared_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModrinthShared)

ecm_add_test(ContentCache_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ContentCache)

ecm_add_test(UpdateTagFilter_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME UpdateTagFilter)

ecm_add_test(UpdateManifest_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME UpdateManifest)

ecm_add_test(ReleaseChecksum_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ReleaseChecksum)

ecm_add_test(LauncherScanner_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME LauncherScanner)

ecm_add_test(CrashAnalyzer_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashAnalyzer)

ecm_add_test(FileSystem_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME FileSystem)

ecm_add_test(GZip_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME GZip)

ecm_add_test(GradleSpecifier_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME GradleSpecifier)

ecm_add_test(MojangVersionFormat_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME MojangVersionFormat)

ecm_add_test(Library_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Library)

ecm_add_test(ResourceFolderModel_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ResourceFolderModel)

ecm_add_test(ResourcePackParse_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ResourcePackParse)

ecm_add_test(TexturePackParse_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME TexturePackParse)

ecm_add_test(DataPackParse_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME DataPackParse)

ecm_add_test(ShaderPackParse_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShaderPackParse)

ecm_add_test(WorldSaveParse_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME WorldSaveParse)

ecm_add_test(ParseUtils_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ParseUtils)

ecm_add_test(Task_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Task)

ecm_add_test(INIFile_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME INIFile)

ecm_add_test(JavaVersion_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME JavaVersion)

ecm_add_test(Packwiz_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Packwiz)

ecm_add_test(Index_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Index)

ecm_add_test(Version_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Version)

ecm_add_test(ModrinthUrl_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ModrinthUrl)

ecm_add_test(MetaComponentParse_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME MetaComponentParse)

ecm_add_test(CatPack_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CatPack)


ecm_add_test(XmlLogs_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME XmlLogs)

ecm_add_test(Commandline_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Commandline)

ecm_add_test(ShellStore_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShellStore)

ecm_add_test(ShellCovers_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShellCovers)

ecm_add_test(ShellLibraryView_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME ShellLibraryView)

ecm_add_test(InstanceBackend_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME InstanceBackend)

ecm_add_test(HomeSessions_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME HomeSessions)

ecm_add_test(HomeScan_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME HomeScan)

ecm_add_test(Wardrobe_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Wardrobe)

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
                    -Exe $<TARGET_FILE:PrismLauncher> -Repo ${CMAKE_SOURCE_DIR} -Fail ${case})
            set_tests_properties(${test_name} PROPERTIES TIMEOUT 240 LABELS "shell")
        endforeach()
        # Closing while a job runs, close then reopen, remove and undo, a refusing recycle bin, pack
        # exports and a world backup that cannot be written, each in a hidden run of its own.
        add_test(NAME ShellReliability
            COMMAND ${POWERSHELL_EXECUTABLE} -NoProfile -ExecutionPolicy Bypass
                -File ${CMAKE_CURRENT_SOURCE_DIR}/shell_reliability.ps1
                -Exe $<TARGET_FILE:PrismLauncher> -Repo ${CMAKE_SOURCE_DIR})
        set_tests_properties(ShellReliability PROPERTIES TIMEOUT 420 LABELS "shell")
    endif()
endif()

ecm_add_test(Reliability_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Reliability)

ecm_add_test(SocialLink_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SocialLink)

ecm_add_test(SocialJson_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME SocialJson)

ecm_add_test(PackState_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME PackState)

ecm_add_test(Discover_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Discover)

ecm_add_test(Onboarding_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Onboarding)

# Portal Runtime (launcher/minecraft/runtime). No test opens a window or touches anything but a
# temporary folder and a child process it started itself.
function(portal_runtime_test name)
    ecm_add_test(Runtime${name}_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
        TEST_NAME Runtime${name})
    target_compile_definitions(Runtime${name} PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/testdata/runtime")
endfunction()

portal_runtime_test(McVersion)
portal_runtime_test(JvmFlags)
portal_runtime_test(JvmPolicy)
portal_runtime_test(ModTable)
portal_runtime_test(ModResolver)
portal_runtime_test(LoaderInjection)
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

ecm_add_test(Updates_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Updates)

ecm_add_test(StoreCause_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME StoreCause)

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

ecm_add_test(Favorites_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME Favorites)

ecm_add_test(CrashJava_test.cpp LINK_LIBRARIES Launcher_logic Qt${QT_VERSION_MAJOR}::Test
    TEST_NAME CrashJava)