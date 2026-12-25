@echo off
rem Tests of the firmware's calculations, libkg and the console tools
setlocal
call "%~dp0_common.bat"
cd /d "%ROOT%"
cmake --preset ucrt64 >nul && cmake --build --preset ucrt64 && ctest --preset ucrt64 -L "^(module1_hardware_encoder|core|tools)$"
set "CODE=%ERRORLEVEL%"
if not defined KG_NOPAUSE pause
exit /b %CODE%
