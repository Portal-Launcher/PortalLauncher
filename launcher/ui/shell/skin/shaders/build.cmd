@echo off
rem Rebuilds the .qsb files next to their sources. Needs Qt's qsb tool (Qt Shader Tools),
rem and fxc on the PATH (a Visual Studio prompt has it): the HLSL is stored compiled, so no
rem view has to compile shaders the first time it draws.
rem   build.cmd [path\to\qsb.exe]
rem Without an argument it uses the QSB_PATH environment variable, then qsb.exe on
rem the PATH, then the bin folder of the Qt that QTDIR or QT_ROOT_DIR points at.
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
cd /d "%~dp0"
for %%f in (*.frag *.vert) do (
  "%QSB%" --glsl "100 es,120,150" --hlsl 50 --msl 12 -c -o "%%f.qsb" "%%f" || exit /b 1
  echo %%f.qsb
)
