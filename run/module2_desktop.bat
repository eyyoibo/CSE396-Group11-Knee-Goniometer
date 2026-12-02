@echo off
rem =====================================================================
rem  module2_desktop.bat - MODULE 2: desktop interface and RMSE analysis.
rem
rem  Starts the PyQt6 dashboard: encoder telemetry over Bluetooth SPP,
rem  the Module 3 camera pipeline, live MAE / RMSE / Bland-Altman, the
rem  stick figure and CSV recording.
rem
rem  Runs on its own with no hardware: pick "Simulator (no hardware)" as
rem  the port and "Simulated (encoder + noise)" as the camera source.
rem =====================================================================
setlocal
call "%~dp0_common.bat"

if not defined PY (
    echo [ERROR] No Python found. Run run\setup.bat first.
    if not defined KG_NOPAUSE pause
    exit /b 1
)

cd /d "%ROOT%"
echo Starting Module 2 desktop application...
echo   Python: %PY%
echo   Keys:   S start  P pause  Z zero  C camera  R record  Esc stop camera
echo.
"%PY%" -m module2_interface_rmse.src.main_window
set "CODE=%ERRORLEVEL%"
if not "%CODE%"=="0" (
    echo.
    echo [ERROR] The application exited with code %CODE%.
    echo         A missing package is the usual cause - run run\setup.bat.
)
if not defined KG_NOPAUSE pause
exit /b %CODE%
