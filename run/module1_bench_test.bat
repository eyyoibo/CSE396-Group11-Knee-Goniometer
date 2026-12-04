@echo off
rem =====================================================================
rem  module1_bench_test.bat - MODULE 1: guided encoder test with the board.
rem
rem  Reads the ESP32's USB serial console (or its Bluetooth packets) and
rem  walks through the hardware
rem  checks step by step (link, noise while still, direction, one full
rem  turn = 20000 counts, return to a mark, cable wiggle, crosstalk), then
rem  prints a PASS / WARN / FAIL summary. No GUI needed.
rem
rem      run\module1_bench_test.bat --port COM7
rem      run\module1_bench_test.bat --port COM7 --side both
rem      run\module1_bench_test.bat --bluetooth COM6 --side both
rem      run\module1_bench_test.bat --port COM7 --live   (angles only)
rem      run\module1_bench_test.bat --list
rem
rem  USB: close any other serial monitor, battery switch OFF.
rem  Bluetooth: use the paired ESP32's Outgoing COM port; close Module 2.
rem  Manual command: python scripts\module1_bench_test.py --port COM7
rem =====================================================================
setlocal
call "%~dp0_common.bat"

if not defined PY (
    echo [ERROR] No Python found. Run run\setup.bat first.
    if not defined KG_NOPAUSE pause
    exit /b 1
)

cd /d "%ROOT%"
"%PY%" scripts\module1_bench_test.py %*
set "CODE=%ERRORLEVEL%"
if not defined KG_NOPAUSE pause
exit /b %CODE%
