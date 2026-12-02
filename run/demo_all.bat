@echo off
rem =====================================================================
rem  demo_all.bat - starts every module at once, each in its own window.
rem
rem      Window 1   Module 1  serial console of the ESP32 (USB)
rem      Window 2   Module 2  desktop interface (encoder + camera + RMSE)
rem      Window 3   Module 3  standalone camera application
rem      Window 4   Module 4  Expo dev server for the mobile app (optional)
rem
rem  Usage:
rem      run\demo_all.bat             modules 1-3
rem      run\demo_all.bat mobile      modules 1-4
rem
rem  IMPORTANT: a camera can only be opened by one program at a time. With
rem  Module 3 running standalone on the camera, set Module 2's camera
rem  source to "Simulated (encoder + noise)" - or stop Module 3's window
rem  first and press Start camera in Module 2 instead.
rem =====================================================================
setlocal
call "%~dp0_common.bat"

echo ##############################################################
echo #  Knee Goniometer - starting every module
echo ##############################################################
echo.
echo Reminder: only one program can hold the camera. If Module 3 has it,
echo use the simulated camera source in Module 2.
echo.

echo [1/3] Module 1 - serial console...
start "Module 1 - Serial Monitor" "%~dp0module1_monitor.bat"

rem Give each window a moment so their first output does not interleave.
timeout /t 2 /nobreak >nul

echo [2/3] Module 2 - desktop interface...
start "Module 2 - Desktop Interface" "%~dp0module2_desktop.bat"

timeout /t 2 /nobreak >nul

echo [3/3] Module 3 - camera application...
start "Module 3 - Camera Pipeline" "%~dp0module3_camera.bat"

if /i "%~1"=="mobile" (
    timeout /t 2 /nobreak >nul
    echo [4/4] Module 4 - Expo dev server...
    start "Module 4 - Mobile App" "%~dp0module4_mobile.bat"
)

echo.
echo All windows started. Close each window to stop that module.
echo.
if not defined KG_NOPAUSE pause
exit /b 0
