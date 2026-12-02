@echo off
rem =====================================================================
rem  test_module4.bat - MODULE 4 unit tests (mobile app, Jest).
rem
rem  Covers the TypeScript packet parser and CRC, the Bluetooth service,
rem  permissions, the gauge geometry, session recording / CSV export and
rem  every screen, rendered with @testing-library/react-native. No phone
rem  and no ESP32 are needed.
rem
rem  Extra arguments go to Jest, e.g.  run\test_module4.bat --coverage
rem =====================================================================
setlocal
call "%~dp0_common.bat"

call npm --version >nul 2>&1
if errorlevel 1 (
    echo [ERROR] npm is not on PATH. Install Node.js LTS from nodejs.org.
    if not defined KG_NOPAUSE pause
    exit /b 1
)

cd /d "%ROOT%\module4_mobile_app"

if not exist "node_modules" (
    echo Installing npm packages ^(first run only, a few minutes^)...
    call npm install
    if errorlevel 1 (
        echo [ERROR] npm install failed.
        if not defined KG_NOPAUSE pause
        exit /b 1
    )
)

echo ==============================================================
echo  MODULE 4 TESTS - mobile companion app
echo ==============================================================
call npm test -- %*
set "CODE=%ERRORLEVEL%"
echo.
if "%CODE%"=="0" (
    echo [OK] Module 4 tests passed.
) else (
    echo [FAIL] Module 4 tests failed ^(exit code %CODE%^).
)
if not defined KG_NOPAUSE pause
exit /b %CODE%
