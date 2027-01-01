rem SPDX-License-Identifier: GPL-3.0-only
@echo off
rem Builds build\portal-agent.jar with plain javac and jar, then runs every test headlessly.
rem The last line is TESTS OK when everything passed. Needs a JDK 17 or newer to compile (the
rem code itself is compiled for Java 8), PORTAL_BUILD_JDK overrides the one that is used.
setlocal enableextensions enabledelayedexpansion

set "HERE=%~dp0"
if "%HERE:~-1%"=="\" set "HERE=%HERE:~0,-1%"
set "SRC=%HERE%\src"
set "LIB=%HERE%\lib"
set "OUT=%HERE%\build"
set "ASM_VERSION=9.10.1"
set "ASM=%LIB%\asm-%ASM_VERSION%.jar"
set "ASM_COMMONS=%LIB%\asm-commons-%ASM_VERSION%.jar"
set "REPRODUCIBLE=2024-01-01T00:00:00Z"

if not defined PORTAL_BUILD_JDK set "PORTAL_BUILD_JDK=%APPDATA%\PortalLauncher\java\java-runtime-delta"
set "JAVAC=%PORTAL_BUILD_JDK%\bin\javac.exe"
set "JAVA=%PORTAL_BUILD_JDK%\bin\java.exe"
set "JAR=%PORTAL_BUILD_JDK%\bin\jar.exe"
if not exist "%JAVAC%" (
    echo no javac in %PORTAL_BUILD_JDK%, set PORTAL_BUILD_JDK to a JDK 17 or newer
    exit /b 1
)

rem the ASM jars are downloaded once and checked against the .sha1 that Maven Central publishes
call :verify "%ASM%" || exit /b 1
call :verify "%ASM_COMMONS%" || exit /b 1

if exist "%OUT%" rmdir /s /q "%OUT%"
mkdir "%OUT%\classes" "%OUT%\tools" "%OUT%\shaded" "%OUT%\bridge-classes" "%OUT%\test" "%OUT%\work" || exit /b 1

set "COMMON=-Xlint:all,-options -XDstringConcat=inline -encoding UTF-8"

echo [1/5] compiling the agent for Java 8
call :list "%SRC%\main\java" "%OUT%\main-all.txt"
rem Shade.java is a build tool, it runs below and does not go into the agent jar
findstr /v /i /c:"/build/Shade.java" "%OUT%\main-all.txt" > "%OUT%\main.txt"
"%JAVAC%" --release 8 %COMMON% -cp "%ASM%" -d "%OUT%\classes" @"%OUT%\main.txt" || goto :failed

echo [2/5] relocating ASM and packing the jar
"%JAVAC%" --release 11 %COMMON% -cp "%ASM%;%ASM_COMMONS%" -d "%OUT%\tools" "%SRC%\main\java\io\github\portal_launcher\agent\build\Shade.java" || goto :failed
"%JAVA%" -cp "%OUT%\tools;%ASM%;%ASM_COMMONS%" io.github.portal_launcher.agent.build.Shade "%ASM%" "%OUT%\classes" "%OUT%\shaded" "%OUT%\bridge-classes" || goto :failed
"%JAR%" --create --file "%OUT%\shaded\portal-bridge.jar" --date %REPRODUCIBLE% -C "%OUT%\bridge-classes" . || goto :failed
mkdir "%OUT%\shaded\META-INF" 2>nul
copy /y "%LIB%\ASM-LICENSE.txt" "%OUT%\shaded\META-INF\ASM-LICENSE.txt" >nul || goto :failed
> "%OUT%\manifest.txt" echo Premain-Class: io.github.portal_launcher.agent.PortalAgent
>> "%OUT%\manifest.txt" echo Can-Redefine-Classes: false
>> "%OUT%\manifest.txt" echo Can-Retransform-Classes: false
>> "%OUT%\manifest.txt" echo Can-Set-Native-Method-Prefix: false
>> "%OUT%\manifest.txt" echo Implementation-Title: Portal Launcher agent
>> "%OUT%\manifest.txt" echo Implementation-Version: 1.0.0
"%JAR%" --create --file "%OUT%\portal-agent.jar" --manifest "%OUT%\manifest.txt" --date %REPRODUCIBLE% -C "%OUT%\shaded" . || goto :failed

echo [3/5] compiling the tests and the fake game
set "T=%SRC%\test\java"
set "TO=%OUT%\test"
call :list "%T%\game" "%OUT%\t-game.txt"
"%JAVAC%" --release 8 %COMMON% -d "%TO%\game" @"%OUT%\t-game.txt" || goto :failed
call :list "%T%\launcher" "%OUT%\t-launcher.txt"
"%JAVAC%" --release 8 %COMMON% -cp "%ASM%" -d "%TO%\launcher" @"%OUT%\t-launcher.txt" || goto :failed
call :list "%T%\unit" "%OUT%\t-unit.txt"
"%JAVAC%" --release 8 %COMMON% -cp "%OUT%\portal-agent.jar;%ASM%" -d "%TO%\unit" @"%OUT%\t-unit.txt" || goto :failed
call :list "%T%\otheragent" "%OUT%\t-other.txt"
"%JAVAC%" --release 8 %COMMON% -d "%TO%\other" @"%OUT%\t-other.txt" || goto :failed
> "%OUT%\other-manifest.txt" echo Premain-Class: otheragent.OtherAgent
"%JAR%" --create --file "%TO%\other-agent.jar" --manifest "%OUT%\other-manifest.txt" -C "%TO%\other" . || goto :failed
rem a real named module: module-info plus the same fake GLFW source, for Java 9 and later
"%JAVAC%" --release 9 %COMMON% -d "%TO%\module\org.lwjgl.glfw" "%T%\modular\glfw-module\module-info.java" "%T%\game\org\lwjgl\glfw\GLFW.java" || goto :failed
"%JAVAC%" --release 9 %COMMON% -d "%TO%\modrunner" "%T%\modular\runner\modularfake\ModularRunner.java" || goto :failed
call :list "%T%\harness" "%OUT%\t-harness.txt"
"%JAVAC%" --release 17 %COMMON% -d "%TO%\harness" @"%OUT%\t-harness.txt" || goto :failed

echo [4/5] running the tests on every Java runtime of the launcher
"%JAVA%" ^
    -Dportal.agent.jar="%OUT%\portal-agent.jar" ^
    -Dportal.asm.jar="%ASM%" ^
    -Dportal.game.dir="%TO%\game" ^
    -Dportal.launcher.dir="%TO%\launcher" ^
    -Dportal.module.dir="%TO%\module" ^
    -Dportal.modrunner.dir="%TO%\modrunner" ^
    -Dportal.unit.dir="%TO%\unit" ^
    -Dportal.other.jar="%TO%\other-agent.jar" ^
    -Dportal.work.dir="%OUT%\work" ^
    -cp "%TO%\harness" io.github.portal_launcher.agent.test.TestMain
if errorlevel 1 goto :failed

echo [5/5] done
echo TESTS OK
exit /b 0

:failed
echo BUILD OR TESTS FAILED
exit /b 1

:verify
powershell -NoProfile -ExecutionPolicy Bypass -Command "$f='%~1'; if (-not (Test-Path $f)) { Write-Host ('missing ' + $f + ', see NOTES.md'); exit 1 }; $e=(Get-Content ($f + '.sha1') -Raw).Trim().Split()[0].ToLower(); $a=(Get-FileHash -Algorithm SHA1 $f).Hash.ToLower(); if ($a -ne $e) { Write-Host ('SHA-1 mismatch for ' + $f); exit 1 }"
exit /b %errorlevel%

:list
rem every .java file under %1 into the argument file %2, with forward slashes because javac reads backslashes as escapes
if exist "%~2" del "%~2"
for /r "%~1" %%f in (*.java) do (
    set "p=%%f"
    echo "!p:\=/!">>"%~2"
)
exit /b 0
