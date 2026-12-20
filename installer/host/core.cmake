# SPDX-License-Identifier: GPL-3.0-only
# What both programs share: PortalLauncherInstaller.exe (installer/host) and PortalUpdate.exe (installer/apply).
# The places, the registration, Portal's processes, the operations over the engine and the log. Included by both,
# so the launcher's own build can make PortalUpdate.exe without the installer around it.
if(TARGET installer_core)
    return()
endif()
if(NOT DEFINED INSTALLER_WARNINGS)
    set(INSTALLER_WARNINGS /W4 /WX)
endif()
set(INSTALLER_CORE_SRC "${CMAKE_CURRENT_LIST_DIR}/src")
set(INSTALLER_CORE_SOURCES
    "${INSTALLER_CORE_SRC}/args.cpp"
    "${INSTALLER_CORE_SRC}/frame.cpp"
    "${INSTALLER_CORE_SRC}/holders.cpp"
    "${INSTALLER_CORE_SRC}/json.cpp"
    "${INSTALLER_CORE_SRC}/opened.cpp"
    "${INSTALLER_CORE_SRC}/operations.cpp"
    "${INSTALLER_CORE_SRC}/places.cpp"
    "${INSTALLER_CORE_SRC}/processes.cpp"
    "${INSTALLER_CORE_SRC}/registration.cpp"
    "${INSTALLER_CORE_SRC}/system_info.cpp"
    "${INSTALLER_CORE_SRC}/util.cpp"
    "${INSTALLER_CORE_SRC}/worker.cpp"
)
# installer_core: what ships. installer_core_tests: the same with PORTAL_INSTALLER_TEST_HOOKS, the tests' sandbox
# (PORTAL_INSTALLER_SANDBOX) and server (PORTAL_INSTALLER_RELEASES), for the test builds of both programs only. A
# program that ships never reads either variable: the code is not in it.
function(installer_core_library name engine)
    add_library(${name} STATIC ${INSTALLER_CORE_SOURCES})
    target_include_directories(${name} PUBLIC "${INSTALLER_CORE_SRC}")
    target_compile_features(${name} PUBLIC cxx_std_23)
    target_compile_definitions(${name} PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00 ${ARGN})
    target_compile_options(${name} PRIVATE ${INSTALLER_WARNINGS} /permissive- /utf-8 /Zc:__cplusplus)
    target_link_libraries(${name} PUBLIC ${engine} advapi32 dwmapi ole32 oleaut32 rstrtmgr shell32 shlwapi user32 userenv uuid version)
endfunction()
installer_core_library(installer_core portal_update)
installer_core_library(installer_core_tests portal_update_hooked PORTAL_INSTALLER_TEST_HOOKS)
set_target_properties(installer_core_tests PROPERTIES EXCLUDE_FROM_ALL ON)
