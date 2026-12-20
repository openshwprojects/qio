@echo off
setlocal
rem Run QIO with Call of Duty data mounted. Arguments are passed to QIO,
rem e.g. run_with_cod1_data.bat +devmap mp/mp_carentan
set "QIO_DATA_ROOT=W:/GAMES/Call of Duty/Call of Duty"
set "QIO_DATA_DIR=Main"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
