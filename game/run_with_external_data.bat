@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Shared by the run_with_*_data.bat launchers: mounts QIO_DATA_ROOT/QIO_DATA_DIR
rem for this QIO process via +set fs_externalPath / fs_externalDir (and optional
rem QIO_ONLY_EXTERNAL=1 via +set fs_onlyExternalData) without touching gameDirs.cfg
rem or creating session lock folders.
pushd "%~dp0" || exit /b 1
set "LAUNCH_EXIT=1"

if not defined QIO_DATA_ROOT goto usage
if not defined QIO_DATA_DIR goto usage
if not defined QIO_ONLY_EXTERNAL set "QIO_ONLY_EXTERNAL=0"

set "DATA_PATH=%QIO_DATA_ROOT%/%QIO_DATA_DIR%"
set "DATA_PATH_WIN=%DATA_PATH:/=\%"
if exist "%DATA_PATH_WIN%\*.pk*" goto data_found
if exist "%DATA_PATH_WIN%\*.iwd" goto data_found
if exist "%DATA_PATH_WIN%\default.cfg" goto data_found
goto missing_data

:data_found
if not exist "qio.exe" goto missing_exe

"%~dp0qio.exe" +set fs_externalPath "%QIO_DATA_ROOT%" +set fs_externalDir "%QIO_DATA_DIR%" +set fs_onlyExternalData %QIO_ONLY_EXTERNAL% %*
set "LAUNCH_EXIT=%ERRORLEVEL%"
goto done

:usage
echo Set QIO_DATA_ROOT and QIO_DATA_DIR, or use a run_with_*_data.bat launcher. >&2
goto done

:missing_data
echo Game data not found in "%DATA_PATH%" >&2
goto done

:missing_exe
echo QIO executable not found: "%~dp0qio.exe" >&2
goto done

:done
popd
exit /b %LAUNCH_EXIT%
