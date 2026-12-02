@echo off
rem =====================================================================
rem  test_module2.bat - MODULE 2 unit tests (desktop interface).
rem
rem  Covers the sliding RMSE / MAE / Bland-Altman engine, encoder-camera
rem  pairing and interpolation, link statistics, the stick figure geometry
rem  and the built-in ESP32 simulator (including the settings commands).
rem  No window is opened and no hardware is used.
rem
rem  Extra arguments go to pytest, e.g.  run\test_module2.bat -k rmse
rem =====================================================================
setlocal
call "%~dp0_common.bat"

if not defined PY (
    echo [ERROR] No Python found. Run run\setup.bat first.
    if not defined KG_NOPAUSE pause
    exit /b 1
)

cd /d "%ROOT%"
echo ==============================================================
echo  MODULE 2 TESTS - desktop interface and analytics
echo ==============================================================
"%PY%" -m pytest tests\module2_interface_rmse -v %*
set "CODE=%ERRORLEVEL%"
echo.
if "%CODE%"=="0" (
    echo [OK] Module 2 tests passed.
) else (
    echo [FAIL] Module 2 tests failed ^(exit code %CODE%^).
)
if not defined KG_NOPAUSE pause
exit /b %CODE%
