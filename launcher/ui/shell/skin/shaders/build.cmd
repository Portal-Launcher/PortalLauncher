@echo off
rem Rebuilds the .qsb files next to their sources. Needs Qt's qsb tool (Qt Shader Tools),
rem and fxc on the PATH (a Visual Studio prompt has it): the HLSL is stored compiled, so no
rem view has to compile shaders the first time it draws.
setlocal
set "QSB=C:\Users\tinsl\Qt\6.10.2\msvc2022_64\bin\qsb.exe"
if not "%~1"=="" set "QSB=%~1"
cd /d "%~dp0"
for %%f in (*.frag *.vert) do (
  "%QSB%" --glsl "100 es,120,150" --hlsl 50 --msl 12 -c -o "%%f.qsb" "%%f" || exit /b 1
  echo %%f.qsb
)
