@echo off
rem Rebuilds the .qsb files next to their sources. Needs Qt's qsb tool (Qt Shader Tools).
rem   build.cmd [path\to\qsb.exe]
rem Without an argument it uses the QSB environment variable, then qsb.exe on
rem the PATH, then the bin folder of the Qt that QTDIR or QT_ROOT_DIR points at.
rem With the Windows SDK's fxc.exe on hand the Direct3D shader is kept compiled
rem (DXBC) instead of as HLSL source, so the launcher does not compile it at every
rem start; without it the source is kept as before.
setlocal
set "QSB=%~1"
if "%QSB%"=="" set "QSB=%QSB_PATH%"
if "%QSB%"=="" for /f "delims=" %%q in ('where qsb.exe 2^>nul') do if "%QSB%"=="" set "QSB=%%q"
if "%QSB%"=="" if exist "%QTDIR%\bin\qsb.exe" set "QSB=%QTDIR%\bin\qsb.exe"
if "%QSB%"=="" if exist "%QT_ROOT_DIR%\bin\qsb.exe" set "QSB=%QT_ROOT_DIR%\bin\qsb.exe"
if "%QSB%"=="" (
  echo qsb.exe not found. Pass its path as the first argument, or set QSB_PATH.
  exit /b 1
)
set "FXC="
for /f "delims=" %%q in ('where fxc.exe 2^>nul') do if "%FXC%"=="" set "FXC=%%q"
set "KITS=%ProgramFiles(x86)%\Windows Kits\10\bin"
if "%FXC%"=="" for /f "delims=" %%d in ('dir /b /ad /o-n "%KITS%\10.*" 2^>nul') do if "%FXC%"=="" if exist "%KITS%\%%d\x64\fxc.exe" set "FXC=%KITS%\%%d\x64\fxc.exe"
set "COMPILED="
if not "%FXC%"=="" set "COMPILED=-c"
if not "%FXC%"=="" for %%f in ("%FXC%") do set "PATH=%%~dpf;%PATH%"
cd /d "%~dp0"
for %%f in (*.frag *.vert) do (
  "%QSB%" --glsl "100 es,120,150" --hlsl 50 %COMPILED% --msl 12 -o "%%f.qsb" "%%f" || exit /b 1
  echo %%f.qsb
)
