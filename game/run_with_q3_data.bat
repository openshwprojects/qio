@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Optional arguments are passed to QIO, e.g. run_with_q3_data.bat +devmap q3dm6
pushd "%~dp0" || exit /b 1
set "Q3_ROOT=W:/GAMES/Q3/Quake III Arena (Complete)"
set "Q3_LAUNCH_STATE=system\run_with_q3_data.lock"
set "Q3_LAUNCH_EXIT=1"

if not exist "%Q3_ROOT%/baseq3/pak0.pk3" goto missing_data
if not exist "qio.exe" goto missing_exe
mkdir "%Q3_LAUNCH_STATE%" 2>nul
if errorlevel 1 goto locked

rem Save the original bytes; keep the mount active through filesystem restarts.
if not exist "system\gameDirs.cfg" goto mount
copy /b /y "system\gameDirs.cfg" "%Q3_LAUNCH_STATE%\gameDirs.cfg" >nul
if errorlevel 1 goto backup_failed

:mount
>>"system\gameDirs.cfg" echo(
if errorlevel 1 goto restore
>>"system\gameDirs.cfg" echo "%Q3_ROOT%" "baseq3"
if errorlevel 1 goto restore
"%~dp0qio.exe" %*
set "Q3_LAUNCH_EXIT=%ERRORLEVEL%"

:restore
if not exist "%Q3_LAUNCH_STATE%\gameDirs.cfg" goto remove_mount
copy /b /y "%Q3_LAUNCH_STATE%\gameDirs.cfg" "system\gameDirs.cfg" >nul
if errorlevel 1 goto restore_failed
del /q "%Q3_LAUNCH_STATE%\gameDirs.cfg"
goto unlock

:remove_mount
if exist "system\gameDirs.cfg" del /q "system\gameDirs.cfg"
if exist "system\gameDirs.cfg" goto restore_failed

:unlock
rmdir "%Q3_LAUNCH_STATE%"
goto done

:missing_data
echo Quake III data not found: "%Q3_ROOT%/baseq3/pak0.pk3" >&2
goto done

:missing_exe
echo QIO executable not found: "%~dp0qio.exe" >&2
goto done

:locked
echo Another Q3 launcher is running, or its previous session was interrupted. >&2
echo Check "%~dp0%Q3_LAUNCH_STATE%" for the saved gameDirs.cfg before removing that folder. >&2
goto done

:backup_failed
echo Could not back up gameDirs.cfg; QIO was not started. >&2
if exist "%Q3_LAUNCH_STATE%\gameDirs.cfg" del /q "%Q3_LAUNCH_STATE%\gameDirs.cfg"
rmdir "%Q3_LAUNCH_STATE%"
goto done

:restore_failed
echo Could not restore gameDirs.cfg. The saved original, if any, is in "%Q3_LAUNCH_STATE%". >&2
set "Q3_LAUNCH_EXIT=1"

:done
popd
exit /b %Q3_LAUNCH_EXIT%
