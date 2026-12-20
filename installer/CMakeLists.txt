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
add_compile_options(/W4 /WX /permissive- /utf-8 /Zc:__cplusplus /Zc:inline /EHsc /guard:cf /Gy /Gw
                    $<$<NOT:$<CONFIG:Debug>>:/O2> $<$<NOT:$<CONFIG:Debug>>:/GL>)
add_link_options(/guard:cf /CETCOMPAT /DYNAMICBASE /NXCOMPAT
                 $<$<NOT:$<CONFIG:Debug>>:/LTCG> $<$<NOT:$<CONFIG:Debug>>:/OPT:REF> $<$<NOT:$<CONFIG:Debug>>:/OPT:ICF>)

# The update engine (libraries/portal-update). Until it is in the tree, a stand-in with the same API.
set(PORTAL_UPDATE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../libraries/portal-update")
option(PORTAL_INSTALLER_STANDIN_ENGINE "Build against the stand-in engine (host/standin) even when the real one is there" OFF)
if(NOT PORTAL_INSTALLER_STANDIN_ENGINE AND EXISTS "${PORTAL_UPDATE_DIR}/CMakeLists.txt")
    add_subdirectory("${PORTAL_UPDATE_DIR}" portal-update)
    if(NOT DEFINED PORTAL_UPDATE_TARGET)
        set(PORTAL_UPDATE_TARGET portal_update)
    endif()
    message(STATUS "Installer: the update engine from ${PORTAL_UPDATE_DIR}")
else()
    add_subdirectory(host/standin)
    set(PORTAL_UPDATE_TARGET portal_update_standin)
    message(STATUS "Installer: the stand-in update engine")
endif()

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
