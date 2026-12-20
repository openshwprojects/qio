@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Shared by the run_with_*_data.bat launchers: mounts QIO_DATA_ROOT/QIO_DATA_DIR
rem through system\gameDirs.cfg for one QIO session, then restores that file.
rem Arguments are passed to QIO. QIO assets keep priority over the mounted data.
pushd "%~dp0" || exit /b 1
set "LAUNCH_STATE=system\run_with_external_data.lock"
set "LAUNCH_EXIT=1"

if not defined QIO_DATA_ROOT goto usage
if not defined QIO_DATA_DIR goto usage
set "DATA_PATH=%QIO_DATA_ROOT%/%QIO_DATA_DIR%"
set "DATA_PATH_WIN=%DATA_PATH:/=\%"
if exist "%DATA_PATH_WIN%\*.pk3" goto data_found
if exist "%DATA_PATH_WIN%\*.iwd" goto data_found
goto missing_data

:data_found
if not exist "qio.exe" goto missing_exe
mkdir "%LAUNCH_STATE%" 2>nul
if errorlevel 1 goto locked

rem Save the original bytes; keep the mount active through filesystem restarts.
if not exist "system\gameDirs.cfg" goto mount
copy /b /y "system\gameDirs.cfg" "%LAUNCH_STATE%\gameDirs.cfg" >nul
if errorlevel 1 goto backup_failed

:mount
>>"system\gameDirs.cfg" echo(
if errorlevel 1 goto restore
>>"system\gameDirs.cfg" echo "%QIO_DATA_ROOT%" "%QIO_DATA_DIR%"
if errorlevel 1 goto restore
"%~dp0qio.exe" %*
set "LAUNCH_EXIT=%ERRORLEVEL%"

:restore
if not exist "%LAUNCH_STATE%\gameDirs.cfg" goto remove_mount
copy /b /y "%LAUNCH_STATE%\gameDirs.cfg" "system\gameDirs.cfg" >nul
if errorlevel 1 goto restore_failed
del /q "%LAUNCH_STATE%\gameDirs.cfg"
goto unlock

:remove_mount
if exist "system\gameDirs.cfg" del /q "system\gameDirs.cfg"
if exist "system\gameDirs.cfg" goto restore_failed

:unlock
rmdir "%LAUNCH_STATE%"
goto done

:usage
echo Set QIO_DATA_ROOT and QIO_DATA_DIR, or use a run_with_*_data.bat launcher. >&2
goto done

:missing_data
echo Game data not found: no .pk3 or .iwd files in "%DATA_PATH%" >&2
goto done

:missing_exe
echo QIO executable not found: "%~dp0qio.exe" >&2
goto done

:locked
echo Another external-data launcher is running, or its previous session was interrupted. >&2
echo Check "%~dp0%LAUNCH_STATE%" for the saved gameDirs.cfg before removing that folder. >&2
goto done

:backup_failed
echo Could not back up gameDirs.cfg; QIO was not started. >&2
if exist "%LAUNCH_STATE%\gameDirs.cfg" del /q "%LAUNCH_STATE%\gameDirs.cfg"
rmdir "%LAUNCH_STATE%"
goto done

:restore_failed
echo Could not restore gameDirs.cfg. The saved original, if any, is in "%LAUNCH_STATE%". >&2
set "LAUNCH_EXIT=1"

:done
popd
exit /b %LAUNCH_EXIT%
