# SPDX-License-Identifier: GPL-3.0-only
# The Portal Launcher Installer (tools/dev/INSTALLER.md): one small Windows program, built on its own, with
# no Qt and no runtime to ship.
#
#   cmake -S installer -B build/installer -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/installer
#
# installer/host/tools/build.ps1 does both from a plain PowerShell, finding Visual Studio by itself.

cmake_minimum_required(VERSION 3.25)

# The installer's own version. It is not the launcher's: the same installer installs every release, and a
# new build is a new fingerprint that SmartScreen judges from nothing, so it changes only on purpose.
project(PortalLauncherInstaller VERSION 2.0.0 DESCRIPTION "Portal Launcher Installer" LANGUAGES C CXX RC)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The installer is built with MSVC for x64.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# The C++ runtime goes inside the program: nothing to install first.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
# /Brepro: no time stamps, so the same source makes the same file, byte for byte (installer/PUBLISHED.txt).
add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/Brepro> $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8> $<$<COMPILE_LANGUAGE:C,CXX>:/guard:cf> $<$<COMPILE_LANGUAGE:C,CXX>:/Gy>
                    $<$<COMPILE_LANGUAGE:C,CXX>:/Gw> $<$<COMPILE_LANGUAGE:CXX>:/permissive-> $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>
                    $<$<COMPILE_LANGUAGE:CXX>:/Zc:inline> $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
                    $<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<NOT:$<CONFIG:Debug>>>:/O2> $<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<NOT:$<CONFIG:Debug>>>:/GL>)
add_link_options(/Brepro /guard:cf /CETCOMPAT /DYNAMICBASE /NXCOMPAT
                 $<$<NOT:$<CONFIG:Debug>>:/LTCG> $<$<NOT:$<CONFIG:Debug>>:/OPT:REF> $<$<NOT:$<CONFIG:Debug>>:/OPT:ICF>)
# Warnings are errors in the installer's own code; zlib is built as it comes.
set(INSTALLER_WARNINGS /W4 /WX)

# zlib, for the engine's zip reading: built from its release here and linked in, so nothing is needed on the
# build machine and nothing ships beside the program.
set(ZLIB_VERSION "1.3.1")
set(ZLIB_SHA256 "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23")
set(ZLIB_SOURCE_DIR "" CACHE PATH "An unpacked zlib ${ZLIB_VERSION} (downloaded when empty)")
if(NOT ZLIB_SOURCE_DIR)
    set(tarball "${CMAKE_BINARY_DIR}/_deps/zlib-${ZLIB_VERSION}.tar.gz")
    set(ZLIB_SOURCE_DIR "${CMAKE_BINARY_DIR}/_deps/zlib-${ZLIB_VERSION}")
    if(NOT EXISTS "${ZLIB_SOURCE_DIR}/zlib.h")
        file(DOWNLOAD "https://github.com/madler/zlib/releases/download/v${ZLIB_VERSION}/zlib-${ZLIB_VERSION}.tar.gz" "${tarball}"
             EXPECTED_HASH SHA256=${ZLIB_SHA256} TLS_VERIFY ON STATUS got)
        list(GET got 0 code)
        if(NOT code EQUAL 0)
            message(FATAL_ERROR "zlib could not be downloaded: ${got}")
        endif()
        file(ARCHIVE_EXTRACT INPUT "${tarball}" DESTINATION "${CMAKE_BINARY_DIR}/_deps")
    endif()
endif()
add_library(installer_zlib STATIC
    "${ZLIB_SOURCE_DIR}/adler32.c" "${ZLIB_SOURCE_DIR}/compress.c" "${ZLIB_SOURCE_DIR}/crc32.c" "${ZLIB_SOURCE_DIR}/deflate.c"
    "${ZLIB_SOURCE_DIR}/infback.c" "${ZLIB_SOURCE_DIR}/inffast.c" "${ZLIB_SOURCE_DIR}/inflate.c" "${ZLIB_SOURCE_DIR}/inftrees.c"
    "${ZLIB_SOURCE_DIR}/trees.c" "${ZLIB_SOURCE_DIR}/uncompr.c" "${ZLIB_SOURCE_DIR}/zutil.c")
target_include_directories(installer_zlib SYSTEM PUBLIC "${ZLIB_SOURCE_DIR}")
target_compile_definitions(installer_zlib PRIVATE _CRT_SECURE_NO_DEPRECATE _CRT_NONSTDC_NO_DEPRECATE)
target_compile_options(installer_zlib PRIVATE /W0)
add_library(ZLIB::ZLIB ALIAS installer_zlib)

# The update engine (libraries/portal-update): portal_update, as the launcher links it, for what ships; and
# portal_update_hooked, which takes the tests' manifest keys and any unsigned release, for the test builds alone
# (their fake releases are signed by tests/keys, or by nothing). Excluded from all: only what a target links is built.
set(PORTAL_UPDATE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../libraries/portal-update")
set(BUILD_TESTING ON)
add_subdirectory("${PORTAL_UPDATE_DIR}" portal-update EXCLUDE_FROM_ALL)

# The page. Its build output when there is one, else its sources, else the host's own placeholder.
set(PORTAL_INSTALLER_UI_DIR "" CACHE PATH "Folder with the page's index.html, embedded in the program")
if(NOT PORTAL_INSTALLER_UI_DIR)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ui/dist/index.html")
        set(PORTAL_INSTALLER_UI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ui/dist")
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ui/index.html")
        set(PORTAL_INSTALLER_UI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ui")
    else()
        set(PORTAL_INSTALLER_UI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/host/placeholder")
    endif()
endif()
message(STATUS "Installer: the page from ${PORTAL_INSTALLER_UI_DIR}")

add_subdirectory(host)
# PortalUpdate.exe, the launcher's update helper. Built here for its tests and size; the launcher's own build makes
# the one that ships in Portal's files (add_subdirectory(installer/apply) after libraries/portal-update).
add_subdirectory(apply)
