@echo off
setlocal
rem Run QIO with Star Trek: Voyager - Elite Force data mounted. Arguments are passed to QIO,
rem e.g. run_with_ef_data.bat +devmap ctf_voy1
set "QIO_DATA_ROOT=W:/GAMES/Star Trek Elite Force"
set "QIO_DATA_DIR=BaseEF"
call "%~dp0run_with_external_data.bat" %*
exit /b %ERRORLEVEL%
