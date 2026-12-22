@echo off
setlocal
rem Run QIO with ONLY Heavy Metal: F.A.K.K. 2 data mounted (no baseqio assets).
rem Arguments are passed to QIO, e.g. run_with_fakk2_data.bat +tanTest
set "QIO_DATA_ROOT=W:/GAMES/Heavy Metal - FAKK2"
set "QIO_DATA_DIR=fakk"
set "QIO_ONLY_EXTERNAL=1"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
