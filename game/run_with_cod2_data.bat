@echo off
setlocal
rem Run QIO with Call of Duty 2 data (.iwd archives) mounted. Arguments are
rem passed to QIO (including CoD2 .menu UI and .d3dbsp maps, e.g. +spdevmap newvillers).
set "QIO_DATA_ROOT=W:/GAMES/Call of Duty 2"
set "QIO_DATA_DIR=main"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
