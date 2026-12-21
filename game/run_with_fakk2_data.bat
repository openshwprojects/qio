@echo off
setlocal
rem Run QIO with Heavy Metal: F.A.K.K. 2 data mounted. Arguments are passed to QIO,
rem e.g. run_with_fakk2_data.bat +tanTest
set "QIO_DATA_ROOT=W:/GAMES/Heavy Metal - FAKK2"
set "QIO_DATA_DIR=fakk"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
