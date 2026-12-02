@echo off
rem =====================================================================
rem  test_module3.bat - MODULE 3 unit tests (camera / pose pipeline).
rem
rem  Covers the 2D vector angle maths, the ankle angle, the Butterworth
rem  and median filters, normalized-to-pixel conversion, camera-facing leg
rem  selection with hysteresis, visibility screening and the overlay
rem  renderer. Landmarks are faked, so no camera and no model file are
rem  needed - that is what makes this suite runnable in CI.
rem
rem  Extra arguments go to pytest, e.g.  run\test_module3.bat -k ankle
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
echo  MODULE 3 TESTS - pose pipeline and optical kinematics
echo ==============================================================
"%PY%" -m pytest tests\module3_mediapipe_simulation -v %*
set "CODE=%ERRORLEVEL%"
echo.
if "%CODE%"=="0" (
    echo [OK] Module 3 tests passed.
) else (
    echo [FAIL] Module 3 tests failed ^(exit code %CODE%^).
)
if not defined KG_NOPAUSE pause
exit /b %CODE%
