@echo off
setlocal
rem Run QIO with Call of Duty 2 data (.iwd archives) mounted. Arguments are
rem passed to QIO. CoD2 maps (.d3dbsp) are not supported by the map loader.
set "QIO_DATA_ROOT=W:/GAMES/Call of Duty 2"
set "QIO_DATA_DIR=main"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
