; Portal Launcher's web installer: the small download the website offers.
;
; It stays the same file from release to release. Windows (SmartScreen) judges a
; download by its fingerprint and by how many people have run it without trouble,
; so a file that never changes keeps the trust it has earned, where a new
; installer every release would start from nothing each time.
;
; What it does: reads the newest release's portal-latest.txt from GitHub over
; HTTPS (written by release.yml: the tag, the installer's file name and its
; SHA-256), downloads that installer from the same release, checks the SHA-256,
; and runs it. A file that does not match is deleted, never run. What it fetches
; does not carry the mark of the web, so only this file is ever judged.
;
; Build and publish it only on purpose (.github/workflows/web-installer.yml):
; every rebuild is a new fingerprint and starts over. Nothing in here may depend
; on a version.
;
; makensis /DNSCURL=<folder NScurl.zip was unpacked to> win_web_install.nsi
; /DTEST builds a copy that reads portal-latest.txt from its own folder and, in
; place of running the installer, writes what it decided to result.txt there.

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user
ManifestDPIAware true

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "TextFunc.nsh"
!include "WordFunc.nsh"

!ifndef NSCURL
  !error "Pass /DNSCURL=<folder NScurl.zip was unpacked to>"
!endif
!AddPluginDir /x86-unicode "${NSCURL}\Plugins\x86-unicode"

!define REPO "https://github.com/Portal-Launcher/PortalLauncher"
!define MANIFEST "${REPO}/releases/latest/download/portal-latest.txt"

Name "Portal Launcher"
Caption "Portal Launcher"
BrandingText " "
!ifdef TEST
  OutFile "PortalLauncherInstaller-test.exe"
!else
  OutFile "PortalLauncherInstaller.exe"
!endif
AutoCloseWindow true
ShowInstDetails nevershow

VIProductVersion "1.0.0.0"
VIAddVersionKey "ProductName" "Portal Launcher"
VIAddVersionKey "FileDescription" "Portal Launcher Installer"
VIAddVersionKey "CompanyName" "Tinsley Devers"
VIAddVersionKey "LegalCopyright" "© 2026 Tinsley Devers"
VIAddVersionKey "FileVersion" "1.0"
VIAddVersionKey "ProductVersion" "1.0"

!define MUI_ICON "portallauncher.ico"
!define MUI_PAGE_HEADER_TEXT "Getting Portal Launcher"
!define MUI_PAGE_HEADER_SUBTEXT "Downloading the newest version. Setup starts by itself when it is here."
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var Tag
Var File
Var Sum

; Ends the run. The test copy writes why in place of telling anyone.
!macro Stop why text
  !ifdef TEST
    FileOpen $9 "$EXEDIR\result.txt" w
    FileWrite $9 "${why}"
    FileClose $9
  !else
    MessageBox MB_OK|MB_ICONEXCLAMATION "${text}" /SD IDOK
  !endif
  SetErrorLevel 1
  Quit
!macroend

; Asks to try again; goes to `again` on Retry, ends the run on Cancel.
!macro TryAgain why text again
  !ifdef TEST
    !insertmacro Stop "${why}" ""
  !else
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "${text}" /SD IDCANCEL IDRETRY ${again}
    SetErrorLevel 1
    Quit
  !endif
!macroend

; $0 = "OK" when $R0 is made only of letters, digits and the characters in $R1 (and is not empty).
Function OnlyThese
  StrCpy $0 "no"
  ${If} $R0 == ""
    Return
  ${EndIf}
  ${StrFilter} $R0 "12" $R1 "" $R2
  ${If} $R2 S== $R0
    StrCpy $0 "OK"
  ${EndIf}
FunctionEnd

; Reads and checks the three lines of portal-latest.txt into $Tag, $File and $Sum. $0 = "OK" when they hold up.
Function ReadList
  StrCpy $0 "no"
  ClearErrors
  FileOpen $8 "$PLUGINSDIR\portal-latest.txt" r
  IfErrors done
  FileRead $8 $Tag
  FileRead $8 $File
  FileRead $8 $Sum
  FileClose $8
  ${TrimNewLines} $Tag $Tag
  ${TrimNewLines} $File $File
  ${TrimNewLines} $Sum $Sum

  ; a plain version, as the updater takes them: 2.1.0
  StrLen $1 $Tag
  ${If} $1 > 32
    Return
  ${EndIf}
  StrCpy $R0 $Tag
  StrCpy $R1 "."
  Call OnlyThese
  ${If} $0 != "OK"
    Return
  ${EndIf}
  ${StrFilter} $Tag "1" "." "" $1
  ${If} $1 S!= $Tag
    StrCpy $0 "no"
    Return
  ${EndIf}

  ; PortalLauncher-Setup-<tag>.exe: nothing that could reach outside the release
  StrCpy $R0 $File
  StrCpy $R1 ".-_"
  Call OnlyThese
  ${If} $0 != "OK"
    Return
  ${EndIf}
  StrCpy $0 "no"
  StrCpy $1 $File 15
  StrCpy $2 $File "" -4
  ${If} $1 S!= "PortalLauncher-"
  ${OrIf} $2 != ".exe"
  ${OrIf} $File == ""
    Return
  ${EndIf}

  ; 64 hex digits
  StrLen $1 $Sum
  ${If} $1 != 64
    Return
  ${EndIf}
  ${StrFilter} $Sum "1" "abcdefABCDEF" "" $1
  ${If} $1 S== $Sum
    StrCpy $0 "OK"
  ${EndIf}
  done:
FunctionEnd

Function .onInit
  InitPluginsDir
FunctionEnd

Section
  list:
  DetailPrint "Finding the newest version"
  Delete "$PLUGINSDIR\portal-latest.txt"
  !ifdef TEST
    CopyFiles /SILENT "$EXEDIR\portal-latest.txt" "$PLUGINSDIR\portal-latest.txt"
    StrCpy $0 "OK"
  !else
    NScurl::http GET "${MANIFEST}" "$PLUGINSDIR\portal-latest.txt" /INSIST /CANCEL /END
    Pop $0
  !endif
  ${If} $0 != "OK"
    !insertmacro TryAgain "no list: $0" "Portal Launcher could not be downloaded.$\r$\n$\r$\nCheck your internet connection and try again." list
  ${EndIf}
  Call ReadList
  ${If} $0 != "OK"
    !insertmacro TryAgain "bad list" "The newest Portal Launcher could not be found. Try again in a few minutes." list
  ${EndIf}

  DetailPrint "Downloading Portal Launcher $Tag"
  Delete "$PLUGINSDIR\$File"
  NScurl::http GET "${REPO}/releases/download/$Tag/$File" "$PLUGINSDIR\$File" /INSIST /CANCEL /END
  Pop $0
  ${If} $0 != "OK"
    !insertmacro TryAgain "no installer: $0" "Portal Launcher could not be downloaded.$\r$\n$\r$\nCheck your internet connection and try again." list
  ${EndIf}

  DetailPrint "Checking the download"
  NScurl::sha256 -file "$PLUGINSDIR\$File"
  Pop $1
  ${If} $1 != $Sum
    Delete "$PLUGINSDIR\$File"
    !insertmacro TryAgain "mismatch: $1" "The download did not match the fingerprint its release published, so it was deleted and not run. Nothing was installed.$\r$\n$\r$\nTry again. If this keeps happening, tell us at github.com/Portal-Launcher/PortalLauncher/issues." list
  ${EndIf}

  !ifdef TEST
    !insertmacro Stop "verified $Tag $File" ""
  !else
    HideWindow
    ${If} ${Silent}
      ExecWait '"$PLUGINSDIR\$File" /S' $0
    ${Else}
      ExecWait '"$PLUGINSDIR\$File"' $0
    ${EndIf}
    SetErrorLevel $0
  !endif
SectionEnd
