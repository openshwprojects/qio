@echo off
rem Start the bundled 20kdm2 arena map. Extra arguments are passed to QIO,
rem e.g. run_20kdm2.bat +set r_fullscreen 0
pushd "%~dp0"
qio.exe %* +devmap 20kdm2
popd
