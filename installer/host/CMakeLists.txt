# SPDX-License-Identifier: GPL-3.0-only
# PortalLauncherInstaller.exe. See README.md.

# The WebView2 SDK: headers and the static loader, so no WebView2Loader.dll ships beside the program.
set(WEBVIEW2_VERSION "1.0.4402.50")
set(WEBVIEW2_SHA256 "CE932A5FC2E49A050839434EEC3D31F8FF0B7CB8E2FFCC79CB541B256F4B1F2B")
set(WEBVIEW2_SDK_DIR "" CACHE PATH "An unpacked Microsoft.Web.WebView2 NuGet package (downloaded when empty)")
if(NOT WEBVIEW2_SDK_DIR)
    set(nupkg "${CMAKE_BINARY_DIR}/_deps/microsoft.web.webview2.${WEBVIEW2_VERSION}.nupkg")
    set(WEBVIEW2_SDK_DIR "${CMAKE_BINARY_DIR}/_deps/webview2-${WEBVIEW2_VERSION}")
    if(NOT EXISTS "${WEBVIEW2_SDK_DIR}/build/native/include/WebView2.h")
        file(DOWNLOAD "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${WEBVIEW2_VERSION}/microsoft.web.webview2.${WEBVIEW2_VERSION}.nupkg"
             "${nupkg}" EXPECTED_HASH SHA256=${WEBVIEW2_SHA256} TLS_VERIFY ON STATUS got)
        list(GET got 0 code)
        if(NOT code EQUAL 0)
            message(FATAL_ERROR "The WebView2 SDK could not be downloaded: ${got}")
        endif()
        file(ARCHIVE_EXTRACT INPUT "${nupkg}" DESTINATION "${WEBVIEW2_SDK_DIR}" PATTERNS "build/native/include/*" "build/native/x64/*")
    endif()
endif()
add_library(webview2 INTERFACE)
target_include_directories(webview2 SYSTEM INTERFACE "${WEBVIEW2_SDK_DIR}/build/native/include")
target_link_libraries(webview2 INTERFACE "${WEBVIEW2_SDK_DIR}/build/native/x64/WebView2LoaderStatic.lib")

# The page, packed at build time (tools/pack.cpp) and carried as one resource.
add_executable(portal-pack tools/pack.cpp)
target_compile_options(portal-pack PRIVATE ${INSTALLER_WARNINGS})
target_link_libraries(portal-pack PRIVATE cabinet)
file(GLOB_RECURSE ui_files CONFIGURE_DEPENDS "${PORTAL_INSTALLER_UI_DIR}/*")
set(ui_pack "${CMAKE_CURRENT_BINARY_DIR}/ui.pack")
add_custom_command(OUTPUT "${ui_pack}"
                   COMMAND portal-pack "${ui_pack}" "${PORTAL_INSTALLER_UI_DIR}"
                   DEPENDS portal-pack ${ui_files}
                   COMMENT "Packing the page from ${PORTAL_INSTALLER_UI_DIR}"
                   VERBATIM)

set(INSTALLER_ICON "${CMAKE_CURRENT_SOURCE_DIR}/../../program_info/portallauncher.ico")
set(INSTALLER_MANIFEST "${CMAKE_CURRENT_BINARY_DIR}/installer.manifest")
set(INSTALLER_UI_PACK "${ui_pack}")
configure_file(res/installer.manifest.in "${INSTALLER_MANIFEST}" @ONLY)
configure_file(res/installer.rc.in "${CMAKE_CURRENT_BINARY_DIR}/installer.rc" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/installer.rc" PROPERTIES OBJECT_DEPENDS "${ui_pack};${INSTALLER_MANIFEST};${INSTALLER_ICON}")

include(core.cmake)

# PortalLauncherInstaller.exe, and its test build in build/.../test/ under the same name (tests/run.ps1).
function(installer_program target core)
    add_executable(${target} WIN32
        src/host_bridge.cpp
        src/host_webview.cpp
        src/host_window.cpp
        src/main.cpp
        src/pack.cpp
        src/progress_window.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/installer.rc"
    )
    target_include_directories(${target} PRIVATE src)
    target_compile_options(${target} PRIVATE ${INSTALLER_WARNINGS})
    target_link_libraries(${target} PRIVATE
        ${core} webview2
        cabinet comctl32 d2d1 dwrite gdi32 windowscodecs delayimp)
    if(PORTAL_INSTALLER_DEVTOOLS)
        target_compile_definitions(${target} PRIVATE PORTAL_INSTALLER_DEVTOOLS)
    endif()
    target_link_options(${target} PRIVATE
        /MANIFEST:NO
        # Programs run from the Downloads folder: every DLL comes from System32, never from beside the program.
        /DEPENDENTLOADFLAG:0x800
        # Only what the small window needs, loaded when it is used.
        /DELAYLOAD:d2d1.dll /DELAYLOAD:dwrite.dll /DELAYLOAD:comctl32.dll /DELAYLOAD:windowscodecs.dll)
endfunction()
option(PORTAL_INSTALLER_DEVTOOLS "Allow the page's dev tools, context menu and browser keys (never for a release)" OFF)
installer_program(PortalLauncherInstaller installer_core)
installer_program(PortalLauncherInstaller_tests installer_core_tests)
set(INSTALLER_TEST_DIR "${CMAKE_BINARY_DIR}/test")
# A test build goes to build/test, never beside the program of the same name: every configuration's own output
# folder too, since one given for a configuration (the launcher's build gives CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE)
# beats the plain one.
# (Called from installer/apply too, where this folder's variables are not set: it names the folder itself.)
function(installer_test_target target)
    set(dir "${CMAKE_BINARY_DIR}/test")
    set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL ON RUNTIME_OUTPUT_DIRECTORY "${dir}")
    foreach(config Debug Release RelWithDebInfo MinSizeRel ${CMAKE_CONFIGURATION_TYPES})
        string(TOUPPER "${config}" config)
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${config} "${dir}")
    endforeach()
endfunction()
installer_test_target(PortalLauncherInstaller_tests)
set_target_properties(PortalLauncherInstaller_tests PROPERTIES OUTPUT_NAME PortalLauncherInstaller)

# Tools for tests/run.ps1, never shipped, beside the test builds (cmake --build ... --target installer_tests).
# The engine's own test server and fake releases, which play GitHub on 127.0.0.1.
add_library(installer_test_server STATIC "${PORTAL_UPDATE_DIR}/tests/server.cpp" "${PORTAL_UPDATE_DIR}/tests/fixtures.cpp")
target_include_directories(installer_test_server PUBLIC "${PORTAL_UPDATE_DIR}/tests")
target_compile_options(installer_test_server PRIVATE ${INSTALLER_WARNINGS})
target_link_libraries(installer_test_server PUBLIC portal_update_hooked PRIVATE ZLIB::ZLIB ws2_32 bcrypt)
# Serves the releases in a folder (tests/run.ps1 writes them) until it is told to stop.
add_executable(portal-fake-releases tests/fake_releases.cpp)
target_compile_options(portal-fake-releases PRIVATE ${INSTALLER_WARNINGS})
target_link_libraries(portal-fake-releases PRIVATE installer_test_server)
# The launcher's half of an update, for the tests of --apply.
add_executable(portal-stage tests/stage.cpp)
target_compile_options(portal-stage PRIVATE ${INSTALLER_WARNINGS})
target_link_libraries(portal-stage PRIVATE portal_update_hooked)
# Opens Portal and watches whether it came up, as the installer's Open Portal does.
add_executable(portal-open-watch tests/open_watch.cpp)
target_compile_options(portal-open-watch PRIVATE ${INSTALLER_WARNINGS})
target_link_libraries(portal-open-watch PRIVATE installer_core_tests)
# portallauncher.exe in the fake releases.
add_executable(portal-fake-launcher WIN32 tests/fake_launcher.cpp)
target_compile_options(portal-fake-launcher PRIVATE ${INSTALLER_WARNINGS})
target_link_libraries(portal-fake-launcher PRIVATE shell32)
foreach(t portal-fake-releases portal-stage portal-open-watch portal-fake-launcher)
    installer_test_target(${t})
endforeach()
add_custom_target(installer_tests DEPENDS PortalLauncherInstaller_tests portal-fake-releases portal-stage portal-open-watch
                                          portal-fake-launcher)
