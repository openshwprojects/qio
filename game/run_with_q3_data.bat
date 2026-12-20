@echo off
setlocal
rem Run QIO with Quake III Arena data mounted. Arguments are passed to QIO,
rem e.g. run_with_q3_data.bat +devmap q3dm6
set "QIO_DATA_ROOT=W:/GAMES/Q3/Quake III Arena (Complete)"
set "QIO_DATA_DIR=baseq3"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
