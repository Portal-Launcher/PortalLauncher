# SPDX-License-Identifier: GPL-3.0-only
# PortalUpdate.exe: the launcher's update helper (src/main.cpp). It ships in Portal's own files, so the launcher's
# build makes it too, from the root CMakeLists.txt:
#
#   add_subdirectory(installer/apply)      # after libraries/portal-update; installs it beside portallauncher.exe
#
# There it is built on its own, as the installer's build makes it (installer/CMakeLists.txt): the C++ runtime and
# zlib inside it, and the installer's flags. The launcher's flags would not do: they take the runtime and zlib from
# DLLs beside portallauncher.exe, and PortalUpdate.exe runs from a copy set aside (it loads DLLs from System32 only)
# while it replaces those very files.
if(NOT DEFINED INSTALLER_WARNINGS)
    include(ExternalProject)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/out")
    set(zlib "")
    if(DEFINED ZLIB_SOURCE_DIR AND ZLIB_SOURCE_DIR)
        set(zlib "-DZLIB_SOURCE_DIR=${ZLIB_SOURCE_DIR}")
    endif()
    ExternalProject_Add(PortalUpdate
        SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/.."
        BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/build"
        CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE=${out}"
                   "-DPORTAL_UPDATE_VERSION=${Launcher_VERSION_NAME4}" ${zlib}
        BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config Release --target PortalUpdate
        INSTALL_COMMAND ""
        BUILD_ALWAYS ON
        BUILD_BYPRODUCTS "${out}/PortalUpdate.exe"
        USES_TERMINAL_BUILD ON)
    install(PROGRAMS "${out}/PortalUpdate.exe" DESTINATION "${BINARY_DEST_DIR}" COMPONENT Runtime)
    return()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../host/core.cmake")

# It carries the version of the launcher it ships with (the launcher's build passes it); else the installer's.
if(NOT PORTAL_UPDATE_VERSION)
    set(PORTAL_UPDATE_VERSION "${PROJECT_VERSION}.0")
endif()
string(REPLACE "." "," PORTAL_UPDATE_VERSION_COMMA "${PORTAL_UPDATE_VERSION}")
set(PORTAL_UPDATE_ICON "${CMAKE_CURRENT_LIST_DIR}/../../program_info/portallauncher.ico")
set(PORTAL_UPDATE_MANIFEST "${CMAKE_CURRENT_BINARY_DIR}/PortalUpdate.manifest")
configure_file(res/PortalUpdate.manifest.in "${PORTAL_UPDATE_MANIFEST}" @ONLY)
configure_file(res/PortalUpdate.rc.in "${CMAKE_CURRENT_BINARY_DIR}/PortalUpdate.rc" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/PortalUpdate.rc" PROPERTIES OBJECT_DEPENDS "${PORTAL_UPDATE_MANIFEST};${PORTAL_UPDATE_ICON}")

# PortalUpdate.exe, and its test build beside the installer's (installer_core_tests: the tests' sandbox).
function(portal_update_program target core)
    add_executable(${target} WIN32
        src/main.cpp
        src/update_window.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/PortalUpdate.rc"
    )
    target_compile_options(${target} PRIVATE ${INSTALLER_WARNINGS} /permissive- /utf-8 /Zc:__cplusplus)
    target_link_libraries(${target} PRIVATE ${core} comctl32 d2d1 dwrite gdi32 uxtheme windowscodecs)
    target_link_options(${target} PRIVATE
        /MANIFEST:NO
        # Every DLL from System32, never from beside the program (it runs from the install folder and from temp).
        /DEPENDENTLOADFLAG:0x800)
endfunction()
portal_update_program(PortalUpdate installer_core)
if(TARGET installer_tests)
    portal_update_program(PortalUpdate_tests installer_core_tests)
    set_target_properties(PortalUpdate_tests PROPERTIES OUTPUT_NAME PortalUpdate EXCLUDE_FROM_ALL ON
                          RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/test")
    add_dependencies(installer_tests PortalUpdate_tests)
endif()
