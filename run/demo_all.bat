@echo off
rem Starts the desktop program and the serial monitor. "demo_all.bat mobile"
rem starts the development server of the phone app as well.
rem The camera belongs to one program at a time, so module3_camera.bat is not
rem started here.
setlocal
start "Module 1 - Serial Monitor" "%~dp0module1_monitor.bat"
call "%~dp0module2_desktop.bat"
if /i "%~1"=="mobile" start "Module 4 - Phone App" "%~dp0module4_mobile.bat"
exit /b 0
