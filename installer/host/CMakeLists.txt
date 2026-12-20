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

add_executable(PortalLauncherInstaller WIN32
    src/args.cpp
    src/frame.cpp
    src/host_bridge.cpp
    src/host_webview.cpp
    src/host_window.cpp
    src/json.cpp
    src/main.cpp
    src/operations.cpp
    src/pack.cpp
    src/places.cpp
    src/processes.cpp
    src/progress_window.cpp
    src/registration.cpp
    src/system_info.cpp
    src/util.cpp
    src/worker.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/installer.rc"
)
target_include_directories(PortalLauncherInstaller PRIVATE src)
target_link_libraries(PortalLauncherInstaller PRIVATE
    ${PORTAL_UPDATE_TARGET} webview2
    advapi32 cabinet comctl32 d2d1 dwmapi dwrite gdi32 ole32 oleaut32 shell32 shlwapi user32 uuid version windowscodecs delayimp)
option(PORTAL_INSTALLER_DEVTOOLS "Allow the page's dev tools, context menu and browser keys (never for a release)" OFF)
if(PORTAL_INSTALLER_DEVTOOLS)
    target_compile_definitions(PortalLauncherInstaller PRIVATE PORTAL_INSTALLER_DEVTOOLS)
endif()
target_link_options(PortalLauncherInstaller PRIVATE
    /MANIFEST:NO
    # Programs run from the Downloads folder: every DLL comes from System32, never from beside the program.
    /DEPENDENTLOADFLAG:0x800
    # Only what the small window needs, loaded when it is used.
    /DELAYLOAD:d2d1.dll /DELAYLOAD:dwrite.dll /DELAYLOAD:comctl32.dll /DELAYLOAD:windowscodecs.dll)

# The launcher's half of an update, for the tests of --apply (tests/run.ps1).
add_executable(portal-stage tests/stage.cpp)
target_link_libraries(portal-stage PRIVATE ${PORTAL_UPDATE_TARGET})
# portallauncher.exe in the tests' fake releases.
add_executable(portal-fake-launcher WIN32 tests/fake_launcher.cpp)
