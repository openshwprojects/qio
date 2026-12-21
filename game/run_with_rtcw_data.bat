@echo off
setlocal
rem Run QIO with Return to Castle Wolfenstein data mounted. Arguments are passed to QIO,
rem e.g. run_with_rtcw_data.bat +devmap mp_beach
set "QIO_DATA_ROOT=W:/GAMES/RTCW"
set "QIO_DATA_DIR=Main"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
