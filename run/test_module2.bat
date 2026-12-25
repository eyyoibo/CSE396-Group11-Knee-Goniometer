@echo off
rem Tests of the desktop program
setlocal
call "%~dp0_common.bat"
cd /d "%ROOT%"
cmake --preset ucrt64 >nul && cmake --build --preset ucrt64 && ctest --preset ucrt64 -L "^module2_desktop$"
set "CODE=%ERRORLEVEL%"
if not defined KG_NOPAUSE pause
exit /b %CODE%
