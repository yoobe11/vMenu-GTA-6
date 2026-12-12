@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Packs the build output into dist\ for a release. Builds nothing: run build.cmd first.
rem   dist\yoobe-menu-<version>.zip, laid out like the install:
rem     yoobe.dll                  -> %LOCALAPPDATA%\darner\mods\
rem     yoobe\yoobe-core.dll       -> %LOCALAPPDATA%\darner\mods\yoobe\   (never the mods root:
rem                                   darner loads every DLL there, so the core would load twice)
rem     README.md, LICENSE, CREDITS.md, NOTICES\ (the third-party licences and notices)
rem   dist\yoobe-menu-<version>-src.zip: the source (GPL), from git archive HEAD (tracked files only).
rem The version is 0.1.<build> (CMakeLists.txt project VERSION, then the number of commits), from build\version.txt,
rem which every build rewrites: the zip is yoobe-menu-0.1.<build>.zip.
rem The binary zip and the source zip must come from the same commit (GPL): commit everything, run build.cmd, then
rem this. It refuses a tree with uncommitted changes to tracked files; `package-release.cmd --allow-dirty` packs
rem anyway (for a local test only: the source zip then does not match the binaries).
setlocal
set "ROOT=%~dp0.."
set "BUILD=%ROOT%\build"
set "DIST=%ROOT%\dist"
set "ALLOW_DIRTY="
if /i "%~1"=="--allow-dirty" set "ALLOW_DIRTY=1"
if not "%~1"=="" if not defined ALLOW_DIRTY (echo usage: package-release.cmd [--allow-dirty] & exit /b 1)
for %%F in (yoobe.dll yoobe-core.dll version.txt) do (
  if not exist "%BUILD%\%%F" (echo build first: %BUILD%\%%F missing & exit /b 1)
)
set "VERSION="
set /p VERSION=<"%BUILD%\version.txt"
if "%VERSION%"=="" (echo no version in %BUILD%\version.txt & exit /b 1)

rem Before anything is written: git must work here (the source zip is git archive HEAD) ...
git -C "%ROOT%" rev-parse --verify --quiet HEAD >nul 2>&1 || (echo git not found, or %ROOT% is not a git checkout with a commit: nothing written & exit /b 1)
rem ... the build must be of HEAD: version.txt's build number (0.1.<n>) is the commit count of the tree it was built
rem from, so a zip is never named after a stale build ...
set "BUILDNO="
for /f "tokens=3 delims=." %%N in ("%VERSION%") do set "BUILDNO=%%N"
set "COMMITS="
for /f %%C in ('git -C "%ROOT%" rev-list --count HEAD') do set "COMMITS=%%C"
if not "%BUILDNO%"=="%COMMITS%" (echo stale build: %BUILD%\version.txt says %VERSION% but HEAD is build %COMMITS% ^(git rev-list --count HEAD^): run build.cmd first, nothing written & exit /b 1)
rem ... and the tree must match HEAD.
set "DIRTY="
for /f "delims=" %%L in ('git -C "%ROOT%" status --porcelain -uno') do set "DIRTY=1"
if defined DIRTY if not defined ALLOW_DIRTY (echo uncommitted changes: commit them first ^(the source zip is HEAD^), or pass --allow-dirty for a local test & exit /b 1)
if defined DIRTY echo warning: --allow-dirty: the source zip holds HEAD, not the uncommitted changes

set "NAME=yoobe-menu-%VERSION%"
set "STAGE=%DIST%\%NAME%"
if exist "%STAGE%" rmdir /s /q "%STAGE%" || exit /b 1
mkdir "%STAGE%\yoobe" || exit /b 1
copy /y "%BUILD%\yoobe.dll" "%STAGE%\yoobe.dll" >nul || exit /b 1
copy /y "%BUILD%\yoobe-core.dll" "%STAGE%\yoobe\yoobe-core.dll" >nul || exit /b 1
for %%F in (README.md LICENSE CREDITS.md) do (
  copy /y "%ROOT%\%%F" "%STAGE%\%%F" >nul || exit /b 1
)
mkdir "%STAGE%\NOTICES" || exit /b 1
copy /y "%ROOT%\NOTICES\*" "%STAGE%\NOTICES\" >nul || exit /b 1

if exist "%DIST%\%NAME%.zip" del /q "%DIST%\%NAME%.zip" || exit /b 1
rem Windows' own bsdtar (Windows 10 1803 and later), by full path: a GNU tar earlier on PATH reads C: as a host.
"%SystemRoot%\System32\tar.exe" -a -c -f "%DIST%\%NAME%.zip" -C "%STAGE%" yoobe.dll yoobe README.md LICENSE CREDITS.md NOTICES || exit /b 1
if exist "%DIST%\%NAME%-src.zip" del /q "%DIST%\%NAME%-src.zip" || exit /b 1
git -C "%ROOT%" archive --format=zip --prefix=%NAME%/ -o "%DIST%\%NAME%-src.zip" HEAD || exit /b 1
rmdir /s /q "%STAGE%"
echo done: %DIST%\%NAME%.zip
echo done: %DIST%\%NAME%-src.zip
