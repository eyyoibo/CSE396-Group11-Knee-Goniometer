@echo off
rem The desktop program. It has a window of its own, so this one closes.
setlocal
call "%~dp0_common.bat"
if exist "%BIN%\knee_goniometer.exe" goto :start
echo The program has not been built yet, building it now...
set "KG_NOPAUSE=1"
call "%~dp0build_native.bat" notest
if exist "%BIN%\knee_goniometer.exe" goto :start
echo [ERROR] It could not be built. Run run\setup.bat once.
pause
exit /b 1
:start
cd /d "%ROOT%"
start "" "%BIN%\knee_goniometer.exe" %*
exit /b 0
