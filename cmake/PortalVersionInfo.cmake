# SPDX-License-Identifier: GPL-3.0-only
# portal_version_info(<target> <description>): gives a Windows program the version information every Portal program
# carries (program_info/version.rc.in): product name "Portal Launcher" and the version from CMakeLists.txt, the same
# for every file of a build. SignPath Foundation's terms, which Portal's code signing depends on, ask for exactly
# that, and tools/check-exe-metadata.ps1 holds the build to it before anything is signed.
#
# PortalUpdate.exe and PortalLauncherInstaller.exe are built by installer/'s own project and keep their own .rc
# files; the launcher's build passes PortalUpdate.exe this same version (installer/apply/CMakeLists.txt).
function(portal_version_info target description)
    if(NOT WIN32)
        return()
    endif()
    get_target_property(output ${target} OUTPUT_NAME)
    if(NOT output)
        set(output ${target})
    endif()
    set(PORTAL_VI_COMPANY "Tinsley Devers")
    set(PORTAL_VI_DESCRIPTION "${description}")
    set(PORTAL_VI_INTERNAL "${output}")
    set(PORTAL_VI_FILENAME "${output}.exe")
    # One line, with the copyright sign written the way the resource compiler reads it in every code page.
    string(REPLACE "©" "\\251" PORTAL_VI_COPYRIGHT "${Launcher_Copyright_Mac}")
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/${target}_version.rc")
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../program_info/version.rc.in" "${rc}" @ONLY)
    target_sources(${target} PRIVATE "${rc}")
endfunction()
