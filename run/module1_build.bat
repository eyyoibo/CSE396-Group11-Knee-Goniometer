@echo off
rem =====================================================================
rem  module1_build.bat - MODULE 1: build and flash the ESP32 firmware.
rem
rem      run\module1_build.bat            compile only
rem      run\module1_build.bat upload     compile and flash over USB
rem      run\module1_build.bat clean      remove the build directory
rem
rem  Needs PlatformIO Core (pio). It downloads ESP-IDF v5.3.1 on the first
rem  run, which takes a while; platformio.ini pins that version on purpose.
rem =====================================================================
setlocal
call "%~dp0_common.bat"

pio --version >nul 2>&1
if errorlevel 1 (
    echo [ERROR] PlatformIO Core ^(pio^) is not on PATH.
    echo         Install it with:  pip install platformio
    echo         or install the PlatformIO IDE extension in VS Code.
    echo.
    echo         The firmware's own unit tests do NOT need PlatformIO:
    echo         run\test_module1.bat compiles packet_core.c with gcc.
    if not defined KG_NOPAUSE pause
    exit /b 1
)

set "TARGET=%~1"
if "%TARGET%"=="" set "TARGET=build"

cd /d "%ROOT%\module1_hardware_encoder"
echo PlatformIO target: %TARGET%
echo.

if /i "%TARGET%"=="upload" goto :upload
if /i "%TARGET%"=="clean" goto :clean

pio run
set "CODE=%ERRORLEVEL%"
goto :finish

:upload
pio run --target upload
set "CODE=%ERRORLEVEL%"
if "%CODE%"=="0" (
    echo.
    echo Flashed. Watch the device with: run\module1_monitor.bat
)
goto :finish

:clean
pio run --target clean
set "CODE=%ERRORLEVEL%"

:finish
if not "%CODE%"=="0" (
    echo.
    echo [ERROR] PlatformIO exited with code %CODE%.
)
if not defined KG_NOPAUSE pause
exit /b %CODE%
