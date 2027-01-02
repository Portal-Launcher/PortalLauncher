cmake_minimum_required(VERSION 3.25) # Required for features like `CMAKE_MSVC_DEBUG_INFORMATION_FORMAT`

project(Launcher LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

string(COMPARE EQUAL "${CMAKE_SOURCE_DIR}" "${CMAKE_BUILD_DIR}" IS_IN_SOURCE_BUILD)
if(IS_IN_SOURCE_BUILD)
    message(FATAL_ERROR "You are building the Launcher in-source. Please separate the build tree from the source tree.")
endif()

##################################### Set CMake options #####################################
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOGEN_ORIGIN_DEPENDS OFF)
set(CMAKE_GLOBAL_AUTOGEN_TARGET ON)
set(CMAKE_GLOBAL_AUTORCC_TARGET ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake/")

# Output all executables and shared libs in the main build folder, not in subfolders.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
if(UNIX)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
endif()
set(CMAKE_JAVA_TARGET_OUTPUT_DIR ${PROJECT_BINARY_DIR}/jars)

######## Set compiler flags ########
set(CMAKE_CXX_STANDARD_REQUIRED true)
set(CMAKE_C_STANDARD_REQUIRED true)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_C_STANDARD 11)
include(GenerateExportHeader)

add_compile_definitions($<$<NOT:$<CONFIG:Debug>>:QT_NO_DEBUG>)
add_compile_definitions(QT_WARN_DEPRECATED_UP_TO=0x060800)
add_compile_definitions(QT_DISABLE_DEPRECATED_UP_TO=0x060800)
add_compile_definitions(QT_NO_CONTEXTLESS_CONNECT)

# Whole-program optimization for the release downloads. CI's test job turns it
# off: with it on, every one of the ~60 test programs re-optimizes the whole
# launcher while linking, which took over 80 minutes of a release build.
option(ENABLE_LTO "Enable Link Time Optimization" off)

if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    add_compile_options(
        # /GS Adds buffer security checks, default on but included anyway to mirror gcc's fstack-protector flag
        "$<$<COMPILE_LANGUAGE:C,CXX>:/GS>"

        # /Gw helps reduce binary size
        # /Gy allows the compiler to package individual functions
        # /guard:cf enables control flow guard
        "$<$<AND:$<CONFIG:Release,RelWithDebInfo>,$<COMPILE_LANGUAGE:C,CXX>>:/Gw;/Gy;/guard:cf>"
    )

    if(ENABLE_LTO)
        add_link_options(
            # /LTCG allows for linking wholy optimizated programs
            $<$<AND:$<CONFIG:Release,RelWithDebInfo>,$<COMPILE_LANGUAGE:C,CXX>>:/LTCG>
        )

        # /GL enables whole program optimizations
        # NOTE: With Clang, this is implemented as regular LTO and only used during linking
        if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
            add_compile_options("$<$<AND:$<CONFIG:Release,RelWithDebInfo>,$<COMPILE_LANGUAGE:C,CXX>>:/GL>")
        endif()
    endif()

    # See https://github.com/ccache/ccache/issues/1040
    # TODO(@getchoo): Is sccache affected by this? Would be nice to use `ProgramDatabase`....
    # Release too: the objects carry debug information so the programs' symbol files can be written when
    # they are linked (see portal_release_symbols in launcher/CMakeLists.txt). The code made is the same.
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo,Release>:Embedded>")

    # Ensure our runtime library matches our vcpkg dependencies
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")

    # TODO(@getchoo): Do we actually need this???
    if(CMAKE_MSVC_RUNTIME_LIBRARY STREQUAL "MultiThreadedDLL")
        set(CMAKE_MAP_IMPORTED_CONFIG_DEBUG Release "")
        set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release "")
    endif()
else()
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-protector-strong;--param=ssp-buffer-size=4>")

    # Avoid re-defining _FORTIFY_SOURCE, as it can cause redefinition errors in setups that use it by default (i.e., package builds)
    if(NOT (CMAKE_C_FLAGS MATCHES "-D_FORTIFY_SOURCE" OR CMAKE_CXX_FLAGS MATCHES "-D_FORTIFY_SOURCE"))
        # NOTE: _FORTIFY_SOURCE requires optimizations in most newer versions of glibc
        add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release,RelWithDebInfo>>:-D_FORTIFY_SOURCE=2>")
    endif()

    # ATL's pack list needs more than the default 1 Mib stack on windows
    if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
        add_link_options("$<$<COMPILE_LANGUAGE:C,CXX>:-Wl,--stack,8388608>")

        # -ffunction-sections and -fdata-sections help reduce binary size
        # -mguard=cf enables Control Flow Guard
        # TODO: Look into -gc-sections to further reduce binary size
        add_compile_options("$<$<AND:$<CONFIG:Release,RelWithDebInfo>,$<COMPILE_LANGUAGE:C,CXX>>:-ffunction-sections;-fdata-sections;-mguard=cf>")
    endif()
endif()

# Export compile commands for debug builds if we can (useful in LSPs like clangd)
# https://cmake.org/cmake/help/v3.31/variable/CMAKE_EXPORT_COMPILE_COMMANDS.html
if(CMAKE_GENERATOR STREQUAL "Unix Makefiles" OR CMAKE_GENERATOR MATCHES "^Ninja")
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

option(USE_CLANG_TIDY "Enable the use of clang-tidy during compilation" OFF)

if(USE_CLANG_TIDY)
    find_program(CLANG_TIDY clang-tidy OPTIONAL)
    if(CLANG_TIDY)
        message(STATUS "Using clang-tidy during compilation")
        set(CLANG_TIDY_COMMAND "${CLANG_TIDY}" "--config-file=${CMAKE_SOURCE_DIR}/.clang-tidy")
        set(CMAKE_CXX_CLANG_TIDY ${CLANG_TIDY_COMMAND})
    else()
        message(WARNING "Unable to find `clang-tidy`. Not using during compilation")
    endif()
endif()

option(DEBUG_ADDRESS_SANITIZER "Enable Address Sanitizer in Debug builds" OFF)

# If this is a Debug build turn on address sanitiser
if (DEBUG_ADDRESS_SANITIZER)
    message(STATUS "Address Sanitizer enabled for Debug builds, Turn it off with -DDEBUG_ADDRESS_SANITIZER=off")

    set(USE_ASAN_COMPILE_OPTIONS $<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANGUAGE:C,CXX>>)
    if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        message(STATUS "Using Address Sanitizer compile options for MSVC frontend")
        add_compile_options(
                $<${USE_ASAN_COMPILE_OPTIONS}:/fsanitize=address>
                $<${USE_ASAN_COMPILE_OPTIONS}:/Oy->
        )
        # NOTE: /INCREMENTAL emits warnings when used on asan'd objects
        add_link_options($<${USE_ASAN_COMPILE_OPTIONS}:/INCREMENTAL:NO>)
    elseif ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU" OR "${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang")
        message(STATUS "Using Address Sanitizer compile options for GCC/Clang")
        add_compile_options(
                $<${USE_ASAN_COMPILE_OPTIONS}:-fsanitize=address,undefined>
                $<${USE_ASAN_COMPILE_OPTIONS}:-fno-omit-frame-pointer>
                $<${USE_ASAN_COMPILE_OPTIONS}:-fno-sanitize-recover=null>
        )
        add_link_options($<${USE_ASAN_COMPILE_OPTIONS}:-fsanitize=address,undefined>)
    else()
        message(STATUS "Address Sanitizer not available on compiler ${CMAKE_CXX_COMPILER_ID}")
    endif()
endif()


if(ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)

    if(ipo_supported)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL TRUE)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO TRUE)
        if(CMAKE_BUILD_TYPE)
            if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
                message(STATUS "IPO / LTO enabled")
            else()
                message(STATUS "Not enabling IPO / LTO on debug builds")
            endif()
        else()
            message(STATUS "IPO / LTO will only be enabled for release builds")
        endif()
    else()
        message(STATUS "IPO / LTO not supported: <${ipo_error}>")
    endif()
endif()

option(BUILD_TESTING "Build the testing tree." ON)

find_package(ECM NO_MODULE REQUIRED)
set(CMAKE_MODULE_PATH "${ECM_MODULE_PATH};${CMAKE_MODULE_PATH}")

include(CTest)

##################################### Set Application options #####################################

######## Set URLs ########
# No news feed: an empty URL hides the news toolbar entirely (Portal has no
# blog, and showing upstream Prism's feed here was just confusing).
set(Launcher_NEWS_RSS_URL "" CACHE STRING "URL to fetch the launcher's news RSS feed from." FORCE)
set(Launcher_NEWS_OPEN_URL "https://github.com/Portal-Launcher/PortalLauncher/releases" CACHE STRING "URL that gets opened when the user clicks 'More News'" FORCE)
# Portal's own help, never Prism's wiki. Help buttons in the older windows ask by Prism's page
# names; launcher/portalsettings/HelpPages.cpp turns those into Portal's articles.
set(Launcher_WIKI_URL "https://portallauncher.com/help" CACHE STRING "URL that gets opened when the user clicks 'Launcher Help'" FORCE)
set(Launcher_HELP_URL "https://portallauncher.com/help/%1" CACHE STRING "URL (with arg %1 to be substituted with a Portal help article) that gets opened when the user requests help in a dialog window" FORCE)
# Empty: after Microsoft sign-in the browser tab shows a page of our own instead
# of upstream Prism's. Point this at a page on portallauncher.com once it has one.
set(Launcher_LOGIN_CALLBACK_URL "" CACHE STRING "URL that gets opened when the user successfully logins." FORCE)
set(Launcher_LEGACY_FMLLIBS_BASE_URL "https://files.prismlauncher.org/fmllibs/" CACHE STRING "URL for legacy (<=1.5.2) FML Libraries.")

######## Set version numbers ########
# Portal Launcher has its own versioning, separate from upstream Prism.
# Release tags must match this exactly (e.g. "1.0.0") so the updater
# can compare the installed version against GitHub releases.
set(Launcher_VERSION_MAJOR 2)
set(Launcher_VERSION_MINOR 4)
set(Launcher_VERSION_PATCH 2)

set(Launcher_VERSION_NAME "${Launcher_VERSION_MAJOR}.${Launcher_VERSION_MINOR}.${Launcher_VERSION_PATCH}")
set(Launcher_VERSION_NAME4 "${Launcher_VERSION_MAJOR}.${Launcher_VERSION_MINOR}.${Launcher_VERSION_PATCH}.0")
set(Launcher_VERSION_NAME4_COMMA "${Launcher_VERSION_MAJOR},${Launcher_VERSION_MINOR},${Launcher_VERSION_PATCH},0")

# Build platform.
set(Launcher_BUILD_PLATFORM "unknown" CACHE STRING "A short string identifying the platform that this build was built for. Only used to display in the about dialog.")

# Github repo URL with releases for updater. FORCE so existing build caches
# pick up Portal's update channel instead of upstream's.
set(Launcher_UPDATER_GITHUB_REPO "https://github.com/Portal-Launcher/PortalLauncher" CACHE STRING "Base github URL for the updater." FORCE)

# Name to help updater identify valid artifacts. Release assets must contain
# this string (e.g. PortalLauncher-Windows-MSVC-1.0.0.zip).
# CI passes the platform in through ARTIFACT_NAME (see CMakePresets.json), and
# that value has to win so every platform identifies itself correctly. A build
# from this machine has no such value, so fall back to the Windows build we
# have always shipped by hand.
if(NOT Launcher_BUILD_ARTIFACT)
    set(Launcher_BUILD_ARTIFACT "Windows-MSVC" CACHE STRING "Artifact name to help the updater identify valid artifacts." FORCE)
endif()

# The metadata server
set(Launcher_META_URL "https://meta.prismlauncher.org/v1/" CACHE STRING "URL to fetch Launcher's meta files from.")

# Imgur API Client ID. CI passes the PORTAL_IMGUR_CLIENT_ID secret in its place when that is set (docs/api-keys.md).
# Empty hides "Upload to Imgur" on the Screenshots page.
set(Launcher_IMGUR_CLIENT_ID "5b97b0713fba4a3" CACHE STRING "Client ID you can get from Imgur when you register an application")

# Bug tracker URL: Portal issues go to the fork, not upstream
set(Launcher_BUG_TRACKER_URL "https://github.com/Portal-Launcher/PortalLauncher/issues" CACHE STRING "URL for the bug tracker." FORCE)

# Translations Platform URL
set(Launcher_TRANSLATIONS_URL "https://github.com/Portal-Launcher/PortalLauncher/tree/main/i18n" CACHE STRING "Where to read how Portal is translated and how to help.")

# Matrix and the subreddit are upstream Prism's communities; Portal users
# should not be sent there for support. Empty URLs hide the menu entries.
set(Launcher_MATRIX_URL "" CACHE STRING "URL to the Matrix Space" FORCE)
set(Launcher_SUBREDDIT_URL "" CACHE STRING "URL for the subreddit." FORCE)
# Portal's own Discord: the same invite as the README and the issue form. It shows in
# Settings > About, the command palette, the problem report and the old Help menu; empty hides them all.
set(Launcher_DISCORD_URL "https://discord.gg/rP5Zq6z3tA" CACHE STRING "URL for the Discord guild." FORCE)

# Builds
set(Launcher_QT_VERSION_MAJOR "6" CACHE STRING "Major Qt version to build against")

option(Launcher_USE_PCH "Use precompiled headers where possible" ON)

# Lets scripts drive the new main window without showing it (PORTAL_UI_SCRIPT, PORTAL_UI_OUT). For testing only.
option(Launcher_UI_DRIVER "Build the scripted, invisible driver for the new interface" OFF)
# The driver lets a script steer the window and take any service address: a build with it is for a lab and nothing
# else. On GitHub only a run somebody starts by hand may have it; a push, a pull request or a release never does.
if(Launcher_UI_DRIVER AND DEFINED ENV{GITHUB_EVENT_NAME} AND NOT "$ENV{GITHUB_EVENT_NAME}" STREQUAL "workflow_dispatch")
    message(FATAL_ERROR "Launcher_UI_DRIVER is for lab builds started by hand, never for $ENV{GITHUB_EVENT_NAME} builds")
endif()
# For a launcher built from source on one's own PC: "Check for updates" can then run an upgrade script that person has
# pointed Settings at, which builds it again. Without it nothing in the launcher starts such a script.
option(Launcher_SOURCE_UPDATES "Let a build made from source update itself through an upgrade script" OFF)
if(Launcher_SOURCE_UPDATES AND DEFINED ENV{GITHUB_EVENT_NAME} AND NOT "$ENV{GITHUB_EVENT_NAME}" STREQUAL "workflow_dispatch")
    message(FATAL_ERROR "Launcher_SOURCE_UPDATES is for builds on one's own PC, never for $ENV{GITHUB_EVENT_NAME} builds")
endif()
# On by default here: every build of the fork treats warnings as errors, not only CI.
option(Launcher_WARNING_AS_ERROR "Treat compiler/linker warnings as errors (-Werror)" ON)

if(Launcher_WARNING_AS_ERROR)
    message(STATUS "Treating all warnings as errors for launcher targets")
endif()

# Java downloader
set(Launcher_ENABLE_JAVA_DOWNLOADER_DEFAULT ON)

# Although we recommend enabling this, we cannot guarantee binary compatibility on
# differing Linux/BSD/etc distributions. Downstream packagers should be explicitly opt-ing into this
# feature if they know it will work with their distribution.
if(UNIX AND NOT APPLE)
    set(Launcher_ENABLE_JAVA_DOWNLOADER_DEFAULT OFF)
endif()

# Java downloader
option(Launcher_ENABLE_JAVA_DOWNLOADER "Build the java downloader feature" ${Launcher_ENABLE_JAVA_DOWNLOADER_DEFAULT})

# Native libraries
if(UNIX AND APPLE)
    set(Launcher_GLFW_LIBRARY_NAME "libglfw.dylib" CACHE STRING "Name of native glfw library")
    set(Launcher_OPENAL_LIBRARY_NAME "libopenal.dylib" CACHE STRING "Name of native openal library")
    set(Launcher_SDL_LIBRARY_NAME "libSDL3.dylib" CACHE STRING "Name of native sdl library")
elseif(UNIX)
    set(Launcher_GLFW_LIBRARY_NAME "libglfw.so" CACHE STRING "Name of native glfw library")
    set(Launcher_OPENAL_LIBRARY_NAME "libopenal.so" CACHE STRING "Name of native openal library")
    set(Launcher_SDL_LIBRARY_NAME "libSDL3.so" CACHE STRING "Name of native sdl library")
elseif(WIN32)
    set(Launcher_GLFW_LIBRARY_NAME "glfw.dll" CACHE STRING "Name of native glfw library")
    set(Launcher_OPENAL_LIBRARY_NAME "OpenAL.dll" CACHE STRING "Name of native openal library")
    set(Launcher_SDL_LIBRARY_NAME "SDL3.dll" CACHE STRING "Name of native sdl library")
endif()

# API Keys
# Each key below can come from three places: -D on the CMake command line (CI passes the repository secrets
# PORTAL_MSA_CLIENT_ID, PORTAL_CURSEFORGE_API_KEY and PORTAL_IMGUR_CLIENT_ID this way, each one that is set), the
# launcher's Settings > Network on one machine, or the default written here, used when nothing else is passed in.
# If you fork Portal, get keys of your own and use them: docs/api-keys.md says how to get each one and where it goes.

# By using this key in your builds you accept the terms of use laid down in
# https://docs.microsoft.com/en-us/legal/microsoft-identity-platform/terms-of-use
set(Launcher_MSA_CLIENT_ID "c36a9fb6-4f2a-41ff-90bd-ae7cc92031eb" CACHE STRING "Client ID you can get from Microsoft Identity Platform when you register an application")

# Portal's own account service (friends, joining worlds, sync), live since 2026-12-19. Empty leaves all of it out of the build.
set(Launcher_PORTAL_API_URL "https://api.portallauncher.com/v1" CACHE STRING "Address of the Portal account service, with its version, like https://api.portallauncher.com/v1")
set(Launcher_PORTAL_API_AUDIENCE "api.portallauncher.com" CACHE STRING "The name the account service goes by in sign-ins")

# By using this key in your builds you accept the terms and conditions laid down in
# https://support.curseforge.com/en/support/solutions/articles/9000207405-curse-forge-3rd-party-api-terms-and-conditions
# CurseForge issues each project its own key (docs/api-keys.md). CI passes PORTAL_CURSEFORGE_API_KEY in its place when set.
set(Launcher_CURSEFORGE_API_KEY "$2a$10$wuAJuNZuted3NORVmpgUC.m8sI.pv1tOPKZyBgLFGjxFp/br0lZCC" CACHE STRING "API key for the CurseForge platform")

# Your own application from https://discord.com/developers/applications, with the pictures "portal" and "idle"
# uploaded under Rich Presence, Art Assets. It is public, not a secret. Its name is what friends see over the status.
# Left empty, people who want a Discord status have to fill in the ID of an application of their own.
set(Launcher_DISCORD_APPLICATION_ID "" CACHE STRING "ID of the Discord application the Discord status appears under")

# Portal's project at Google (docs/api-keys.md), so players can keep worlds they share with friends in their own Google
# Drive. None of the three is a secret for a program on a PC. Left empty, Google Drive isn't offered.
set(Launcher_GOOGLE_DRIVE_CLIENT_ID "" CACHE STRING "Client ID of a desktop app from Google Cloud")
set(Launcher_GOOGLE_DRIVE_CLIENT_SECRET "" CACHE STRING "The client secret that belongs to it")
set(Launcher_GOOGLE_DRIVE_API_KEY "" CACHE STRING "API key from the same project, limited to the Google Drive API")

set(Launcher_COMPILER_NAME ${CMAKE_CXX_COMPILER_ID})
set(Launcher_COMPILER_VERSION ${CMAKE_CXX_COMPILER_VERSION})
set(Launcher_COMPILER_TARGET_SYSTEM ${CMAKE_SYSTEM_NAME})
set(Launcher_COMPILER_TARGET_SYSTEM_VERSION ${CMAKE_SYSTEM_VERSION})
set(Launcher_COMPILER_TARGET_PROCESSOR ${CMAKE_SYSTEM_PROCESSOR})

#### Check the current Git commit and branch
include(GetGitRevisionDescription)
include(PortalVersionInfo)
git_get_exact_tag(Launcher_GIT_TAG)
get_git_head_revision(Launcher_GIT_REFSPEC Launcher_GIT_COMMIT)

message(STATUS "Git commit: ${Launcher_GIT_COMMIT}")
message(STATUS "Git tag: ${Launcher_GIT_TAG}")
message(STATUS "Git refspec: ${Launcher_GIT_REFSPEC}")

string(TIMESTAMP TODAY "%Y-%m-%d")
set(Launcher_BUILD_TIMESTAMP "${TODAY}")

################################ 3rd Party Libs ################################

# Find the required Qt parts
if(Launcher_QT_VERSION_MAJOR EQUAL 6)
    set(QT_VERSION_MAJOR 6)
    find_package(
        Qt6 6.8
        REQUIRED
        COMPONENTS
            Concurrent
            Core
            CoreTools
            Network
            NetworkAuth
            OpenGL
            Qml
            Quick
            QuickControls2
            Test
            WebSockets
            Widgets
            Xml
            GuiPrivate
        HINTS
            $ENV{MINGW_PREFIX}/opt/qt/*/*/lib/cmake
            C:/Qt/*/*/lib/cmake
    )
    find_package(Qt6 COMPONENTS DBus HINTS /opt/qt/*/*/lib/cmake)
    # lrelease: Portal's translations (i18n/launcher/*.ts) are compiled into the launcher at build time.
    find_package(Qt6 REQUIRED COMPONENTS LinguistTools HINTS $ENV{MINGW_PREFIX}/opt/qt/*/*/lib/cmake C:/Qt/*/*/lib/cmake)
    # Qt WebEngine is not built for MinGW. Keep its existing text renderer on
    # that toolchain; packaged MSVC, Linux and macOS builds include the browser.
    if(NOT MINGW)
        find_package(Qt6 REQUIRED COMPONENTS WebEngineQuick)
    endif()
    list(APPEND Launcher_QT_DBUS Qt6::DBus)
    # Optional: reading the Modrinth App's instance database on the
    # "Other Launchers" import page. Everything else works without it.
    find_package(Qt6 COMPONENTS Sql)
else()
    message(FATAL_ERROR "Qt version ${Launcher_QT_VERSION_MAJOR} is not supported")
endif()

if(Launcher_QT_VERSION_MAJOR EQUAL 6)
    set(QT_PLUGINS_DIR  ${QT${QT_VERSION_MAJOR}_INSTALL_PREFIX}/${QT${QT_VERSION_MAJOR}_INSTALL_PLUGINS})
    set(QT_LIBS_DIR     ${QT${QT_VERSION_MAJOR}_INSTALL_PREFIX}/${QT${QT_VERSION_MAJOR}_INSTALL_LIBS})
    set(QT_LIBEXECS_DIR ${QT${QT_VERSION_MAJOR}_INSTALL_PREFIX}/${QT${QT_VERSION_MAJOR}_INSTALL_LIBEXECS})
endif()

find_package(cmark REQUIRED)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(gamemode IMPORTED_TARGET gamemode)

    option(Launcher_ENABLE_GAMEMODE "Enable Feral GameMode support" ${gamemode_FOUND})

    if(Launcher_ENABLE_GAMEMODE AND NOT gamemode_FOUND)
        message(FATAL_ERROR "Launcher_ENABLE_GAMEMODE is enabled, but Feral GameMode was not found")
    endif()

    if(Launcher_ENABLE_GAMEMODE)
        message(STATUS "Feral GameMode support enabled")
    else()
        message(STATUS "Feral GameMode support disabled")
    endif()
endif()

# Find libqrencode
## NOTE(@getchoo): Never use pkg-config with MSVC since the vcpkg port makes our install bundle fail to find the dll
if(MSVC)
    find_path(LIBQRENCODE_INCLUDE_DIR qrencode.h REQUIRED)
    find_library(LIBQRENCODE_LIBRARY qrencode REQUIRED)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(libqrencode REQUIRED IMPORTED_TARGET libqrencode)
endif()

# Find libarchive through CMake packages, mainly for vcpkg
find_package(LibArchive)
# CMake packages aren't available in most distributions of libarchive, so fallback to pkg-config
if(NOT LibArchive_FOUND)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(libarchive REQUIRED IMPORTED_TARGET libarchive)
endif()

find_package(tomlplusplus 3.2.0)
# fallback to pkgconfig, important especially as many distros package toml++ built with meson
if(NOT tomlplusplus_FOUND)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(tomlplusplus REQUIRED IMPORTED_TARGET tomlplusplus>=3.2.0)
endif()

find_package(ZLIB REQUIRED)

# Shrunk world backups. Distributions name its target in different ways, or have no CMake package of it.
find_package(zstd CONFIG)
foreach(name zstd::libzstd zstd::libzstd_shared zstd::libzstd_static)
    if(TARGET ${name} AND NOT ZSTD_TARGET)
        set(ZSTD_TARGET ${name})
    endif()
endforeach()
if(NOT ZSTD_TARGET)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(libzstd REQUIRED IMPORTED_TARGET libzstd)
    set(ZSTD_TARGET PkgConfig::libzstd)
endif()

# Friends in your world: sign-ins to the account service are signed with OpenSSL, and two launchers reach
# each other through libdatachannel. Without them the launcher builds, and simply has no Portal accounts.
find_package(OpenSSL)
find_package(LibDataChannel CONFIG)


include(ECMQtDeclareLoggingCategory)

####################################### Program Info #######################################

set(Launcher_APP_BINARY_NAME "portallauncher" CACHE STRING "Name of the Launcher binary" FORCE)
add_subdirectory(program_info)

####################################### Install layout #######################################

set(Launcher_ENABLE_UPDATER NO)
set(Launcher_BUILD_UPDATER NO)

if (NOT APPLE AND (NOT Launcher_UPDATER_GITHUB_REPO STREQUAL "" AND NOT Launcher_BUILD_ARTIFACT STREQUAL ""))
    set(Launcher_BUILD_UPDATER YES)
endif()

if(NOT (UNIX AND APPLE))
    # Install "portable.txt" if selected component is "portable"
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/${Launcher_Portable_File}" DESTINATION "." COMPONENT portable EXCLUDE_FROM_ALL)
endif()

# PackSquash ships next to the launcher and shrinks resource packs before they
# are uploaded to a shared instance. Fetched by tools/fetch-packsquash.ps1, so
# it is optional here: builds without it simply skip pack optimization.
if(WIN32)
    install(PROGRAMS "${CMAKE_CURRENT_SOURCE_DIR}/tools/packsquash/packsquash.exe" DESTINATION "." OPTIONAL)
endif()

if(UNIX AND APPLE)
    set(BINARY_DEST_DIR "${Launcher_Name}.app/Contents/MacOS")
    set(LIBRARY_DEST_DIR "${Launcher_Name}.app/Contents/MacOS")
    set(PLUGIN_DEST_DIR "${Launcher_Name}.app/Contents/MacOS")
    set(FRAMEWORK_DEST_DIR "${Launcher_Name}.app/Contents/Frameworks")
    set(RESOURCES_DEST_DIR "${Launcher_Name}.app/Contents/Resources")
    set(JARS_DEST_DIR "${Launcher_Name}.app/Contents/MacOS/jars")

    # Mac bundle settings
    set(MACOSX_BUNDLE_BUNDLE_NAME "${Launcher_DisplayName}")
    set(MACOSX_BUNDLE_INFO_STRING "${Launcher_DisplayName}: A custom launcher for Minecraft that allows you to easily manage multiple installations of Minecraft at once.")
    set(MACOSX_BUNDLE_GUI_IDENTIFIER "${Launcher_AppID}")
    set(MACOSX_BUNDLE_BUNDLE_VERSION "${Launcher_VERSION_NAME}")
    set(MACOSX_BUNDLE_SHORT_VERSION_STRING "${Launcher_VERSION_NAME}")
    set(MACOSX_BUNDLE_LONG_VERSION_STRING "${Launcher_VERSION_NAME}")
    set(MACOSX_BUNDLE_ICON_FILE ${Launcher_Name}.icns)
    set(MACOSX_BUNDLE_COPYRIGHT "${Launcher_Copyright_Mac}")
    # Left empty on purpose. These used to carry upstream Prism's appcast and
    # signing key, which would have pointed macOS builds of Portal at Prism's
    # update feed and offered our users an "update" that installs Prism
    # Launcher. Portal has no appcast of its own yet, so macOS simply has no
    # auto-updater; fill both of these in to turn it back on.
    set(MACOSX_SPARKLE_UPDATE_PUBLIC_KEY "" CACHE STRING "Public key for Sparkle update feed" FORCE)
    set(MACOSX_SPARKLE_UPDATE_FEED_URL "" CACHE STRING "URL for Sparkle update feed" FORCE)

    set(MACOSX_SPARKLE_DOWNLOAD_URL "https://github.com/sparkle-project/Sparkle/releases/download/2.9.6/Sparkle-2.9.6.tar.xz" CACHE STRING "URL to Sparkle release archive")
    set(MACOSX_SPARKLE_SHA256 "52bf9e88cdd972fc0c81501377a880e90d47031bd8ca5462488f843e2609e192" CACHE STRING "SHA256 checksum for Sparkle release archive")
    set(MACOSX_SPARKLE_DIR "${CMAKE_BINARY_DIR}/frameworks/Sparkle")

    if(NOT MACOSX_SPARKLE_UPDATE_PUBLIC_KEY STREQUAL "" AND NOT MACOSX_SPARKLE_UPDATE_FEED_URL STREQUAL "")
        set(Launcher_ENABLE_UPDATER YES)
    endif()

    # Add the icon
    install(FILES ${Launcher_Branding_ICNS} DESTINATION ${RESOURCES_DEST_DIR} RENAME ${Launcher_Name}.icns)

    find_program(ACTOOL_EXE actool DOC "Path to the apple asset catalog compiler")
    if(ACTOOL_EXE)
        execute_process(
            COMMAND xcodebuild -version
            OUTPUT_VARIABLE XCODE_VERSION_OUTPUT
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )

        string(REGEX MATCH "Xcode ([0-9]+\.[0-9]+)" XCODE_VERSION_MATCH "${XCODE_VERSION_OUTPUT}")
        if(XCODE_VERSION_MATCH)
            set(XCODE_VERSION ${CMAKE_MATCH_1})
        else()
            set(XCODE_VERSION 0.0)
        endif()

        if(XCODE_VERSION VERSION_GREATER_EQUAL 26.0)
            set(ASSETS_OUT_DIR "${CMAKE_BINARY_DIR}/program_info")
            set(GENERATED_ASSETS_CAR "${ASSETS_OUT_DIR}/Assets.car")
            set(ICON_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/${Launcher_Branding_MAC_ICON}")

            add_custom_command(
                OUTPUT "${GENERATED_ASSETS_CAR}"
                COMMAND ${ACTOOL_EXE} "${ICON_SOURCE}"
                        --compile "${ASSETS_OUT_DIR}"
                        --output-partial-info-plist /dev/null
                        --app-icon ${Launcher_Name}
                        --enable-on-demand-resources NO
                        --target-device mac
                        --minimum-deployment-target ${CMAKE_OSX_DEPLOYMENT_TARGET}
                        --platform macosx
                DEPENDS "${ICON_SOURCE}"
                COMMENT "Compiling asset catalog (${ICON_SOURCE})"
                VERBATIM
            )
            add_custom_target(compile_assets ALL DEPENDS "${GENERATED_ASSETS_CAR}")
            install(FILES "${GENERATED_ASSETS_CAR}" DESTINATION "${RESOURCES_DEST_DIR}")
        else()
            message(WARNING "Xcode ${XCODE_VERSION} is too old. Minimum required version is 26.0. Not compiling liquid glass icons.")
        endif()

    else()
        message(WARNING "actool not found. Cannot compile macOS app icons.\n"
                "Install Xcode command line tools: 'xcode-select --install'")
    endif()


elseif(UNIX)
    include(KDEInstallDirs)

    set(BINARY_DEST_DIR "bin")
    set(LIBRARY_DEST_DIR "lib${LIB_SUFFIX}")
    set(JARS_DEST_DIR "share/${Launcher_Name}")

    # Set RPATH
    SET(Launcher_BINARY_RPATH "$ORIGIN/")

    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${Launcher_Desktop} DESTINATION ${KDE_INSTALL_APPDIR})
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${Launcher_MetaInfo} DESTINATION ${KDE_INSTALL_METAINFODIR})
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/${Launcher_SVG} DESTINATION "${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps")
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/${Launcher_PNG_256} DESTINATION "${KDE_INSTALL_ICONDIR}/hicolor/256x256/apps" RENAME "${Launcher_AppID}.png")
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${Launcher_MIMEInfo} DESTINATION ${KDE_INSTALL_MIMEDIR})

    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/launcher/qtlogging.ini" DESTINATION "share/${Launcher_Name}")

    set(PLUGIN_DEST_DIR "plugins")
    set(BUNDLE_DEST_DIR ".")
    set(RESOURCES_DEST_DIR ".")

    if(Launcher_ManPage)
        install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${Launcher_ManPage} DESTINATION "${KDE_INSTALL_MANDIR}/man6")
    endif()

    # Install basic runner script if component "portable" is selected
    configure_file(launcher/Launcher.in "${CMAKE_CURRENT_BINARY_DIR}/LauncherScript" @ONLY)
    install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/LauncherScript" DESTINATION "." RENAME ${Launcher_Name} COMPONENT portable EXCLUDE_FROM_ALL)

elseif(WIN32)
    set(BINARY_DEST_DIR ".")
    set(LIBRARY_DEST_DIR ".")
    set(PLUGIN_DEST_DIR ".")
    set(RESOURCES_DEST_DIR ".")
    set(JARS_DEST_DIR "jars")
else()
    message(FATAL_ERROR "Platform not supported")
endif()



################################ Included Libs ################################

include(ExternalProject)
set_directory_properties(PROPERTIES EP_BASE External)

option(NBT_BUILD_SHARED "Build NBT shared library" OFF)
option(NBT_USE_ZLIB "Build NBT library with zlib support" OFF)
option(NBT_BUILD_TESTS "Build NBT library tests" OFF) #FIXME: fix unit tests.
add_subdirectory(libraries/libnbtplusplus)

add_subdirectory(libraries/launcher) # java based launcher part for Minecraft
add_subdirectory(libraries/portal-agent) # java agent for the launch timeline, frame meter and held start
add_subdirectory(libraries/portal-stats-agent) # java agent that keeps a player's statistics on servers
if(WIN32 AND MSVC)
    add_subdirectory(libraries/portal-update) # installs, updates by changed files, repairs and removes Portal
    add_subdirectory(installer/apply) # PortalUpdate.exe, beside portallauncher.exe: puts the launcher's own update in place
endif()
add_subdirectory(libraries/javacheck) # java compatibility checker

add_subdirectory(libraries/rainbow) # Qt extension for colors
add_subdirectory(libraries/LocalPeer) # fork of a library from Qt solutions
add_subdirectory(libraries/murmur2) # Hash for usage with the CurseForge API
add_subdirectory(libraries/qdcss) # css parser
add_subdirectory(libraries/cubiomes) # what Minecraft makes from a seed, for the map of a world
add_subdirectory(libraries/exact-deflate) # packs exactly like zlib 1.3.1, for shrunk world backups

############################### Built Artifacts ###############################

add_subdirectory(buildconfig)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
# NOTE: this must always be last to appease the CMake deity of quirky install command evaluation order.
add_subdirectory(launcher)
