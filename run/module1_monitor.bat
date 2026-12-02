@echo off
rem =====================================================================
rem  module1_monitor.bat - MODULE 1: serial console of the ESP32 firmware.
rem
rem  Shows the firmware's USB serial log: raw encoder counts and angles at
rem  5 Hz (debug_print_task), plus every command the device receives. This
rem  is the "turn the encoder by hand and watch the numbers" test, and it
rem  needs no Bluetooth pairing.
rem
rem  Uses "pio device monitor" when PlatformIO is installed, and
rem  scripts\serial_monitor.py (pyserial) otherwise.
rem
rem  Optional arguments go to the Python monitor, e.g.
rem      run\module1_monitor.bat --list        list the serial ports
rem      run\module1_monitor.bat --port COM5
rem      run\module1_monitor.bat --port COM5 --send S
rem  Stop with Ctrl+C.
rem =====================================================================
setlocal
call "%~dp0_common.bat"
cd /d "%ROOT%"

rem PlatformIO's monitor is the primary tool: same program that builds and
rem flashes the firmware, so the baud rate comes from platformio.ini.
pio --version >nul 2>&1
if errorlevel 1 goto :python_monitor
if not "%~1"=="" goto :python_monitor

echo Using PlatformIO's serial monitor (Ctrl+C to stop)...
echo.
pio device monitor -d "%ROOT%\module1_hardware_encoder"
set "CODE=%ERRORLEVEL%"
goto :finish

:python_monitor
if not defined PY (
    echo [ERROR] Neither PlatformIO nor Python was found.
    echo         Install PlatformIO Core, or run run\setup.bat for the
    echo         pyserial-based monitor.
    if not defined KG_NOPAUSE pause
    exit /b 1
)
echo Using the pyserial monitor (Ctrl+C to stop)...
echo   Python: %PY%
echo.
"%PY%" scripts\serial_monitor.py %*
set "CODE=%ERRORLEVEL%"

:finish
if not "%CODE%"=="0" (
    echo.
    echo [INFO] Monitor exited with code %CODE%. If no port was found:
    echo        - is the ESP32 connected over USB ^(not only powered^)?
    echo        - is another monitor or the Module 2 app holding the port?
    echo        Run "run\module1_monitor.bat --list" to see the ports.
)
if not defined KG_NOPAUSE pause
exit /b %CODE%
