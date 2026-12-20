# SPDX-License-Identifier: GPL-3.0-only
# PortalUpdate.exe: the launcher's update helper (src/main.cpp). It ships in Portal's own files, so the launcher's
# build makes it, after libraries/portal-update:
#
#   add_subdirectory(installer/apply)      # then install PortalUpdate.exe beside portallauncher.exe
#
# The installer's build (installer/CMakeLists.txt) makes it too, for its tests and its size check.
include("${CMAKE_CURRENT_LIST_DIR}/../host/core.cmake")

# It carries the version of the launcher it ships with; in the installer's own build, the installer's.
if(DEFINED Launcher_VERSION_NAME4)
    set(PORTAL_UPDATE_VERSION "${Launcher_VERSION_NAME4}")
else()
    set(PORTAL_UPDATE_VERSION "${PROJECT_VERSION}.0")
endif()
string(REPLACE "." "," PORTAL_UPDATE_VERSION_COMMA "${PORTAL_UPDATE_VERSION}")
set(PORTAL_UPDATE_ICON "${CMAKE_CURRENT_LIST_DIR}/../../program_info/portallauncher.ico")
set(PORTAL_UPDATE_MANIFEST "${CMAKE_CURRENT_BINARY_DIR}/PortalUpdate.manifest")
configure_file(res/PortalUpdate.manifest.in "${PORTAL_UPDATE_MANIFEST}" @ONLY)
configure_file(res/PortalUpdate.rc.in "${CMAKE_CURRENT_BINARY_DIR}/PortalUpdate.rc" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/PortalUpdate.rc" PROPERTIES OBJECT_DEPENDS "${PORTAL_UPDATE_MANIFEST};${PORTAL_UPDATE_ICON}")

add_executable(PortalUpdate WIN32
    src/main.cpp
    src/update_window.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/PortalUpdate.rc"
)
target_compile_options(PortalUpdate PRIVATE ${INSTALLER_WARNINGS} /permissive- /utf-8 /Zc:__cplusplus)
target_link_libraries(PortalUpdate PRIVATE installer_core comctl32 d2d1 dwrite gdi32 windowscodecs)
target_link_options(PortalUpdate PRIVATE
    /MANIFEST:NO
    # Every DLL from System32, never from beside the program (it runs from the install folder and from temp).
    /DEPENDENTLOADFLAG:0x800)
