@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Copies the build output into the darner mods folder. Run it yourself after build.cmd.
rem   yoobe.dll (loader)        -> %LOCALAPPDATA%\darner\mods\
rem   yoobe-core.dll (core)     -> %LOCALAPPDATA%\darner\mods\yoobe\   (never the mods root:
rem                                 darner loads every DLL there, so the core would load twice)
rem The old loader mods\leonida.dll is renamed to mods\leonida.dll.old (never deleted; darner loads only *.dll), so
rem it no longer starts. The old folder mods\leonida\ is left alone: the loader copies its settings across at its
rem next start.
setlocal
set "SRC=%~dp0..\build"
set "MODS=%LOCALAPPDATA%\darner\mods"
if not exist "%SRC%\yoobe-core.dll" (echo build first: %SRC%\yoobe-core.dll missing & exit /b 1)
if not exist "%MODS%\yoobe" mkdir "%MODS%\yoobe" || exit /b 1
copy /y "%SRC%\yoobe-core.dll" "%MODS%\yoobe\yoobe-core.dll" || exit /b 1
rem The loader stays loaded while the game runs; if it is locked, the core copy above still hot-reloads.
copy /y "%SRC%\yoobe.dll" "%MODS%\yoobe.dll"
if not exist "%MODS%\leonida.dll" goto :old_done
set "OLD=%MODS%\leonida.dll.old"
set /a N=1
:old_name
if not exist "%OLD%" goto :old_move
set /a N+=1
set "OLD=%MODS%\leonida.dll.old%N%"
goto :old_name
:old_move
move "%MODS%\leonida.dll" "%OLD%" >nul && echo renamed the old loader %MODS%\leonida.dll to %OLD% ^(not deleted; Yoobe Menu replaces it^)
if exist "%MODS%\leonida.dll" echo note: could not rename %MODS%\leonida.dll ^(the game may be running^): rename it to leonida.dll.old yourself
:old_done
echo done: %MODS%
