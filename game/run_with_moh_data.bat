@echo off
setlocal
rem Run QIO with Medal of Honor: Allied Assault data mounted. Arguments are
rem passed to QIO, e.g. run_with_moh_data.bat +devmap dm/mohdm1
rem Expects W:\GAMES\MOHAA.rar extracted to W:\GAMES (MOHAA\main\*.pk3).
set "QIO_DATA_ROOT=W:/GAMES/MOHAA"
set "QIO_DATA_DIR=main"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
