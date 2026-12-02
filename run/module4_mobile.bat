@echo off
rem =====================================================================
rem  module4_mobile.bat - MODULE 4: companion mobile app (React Native).
rem
rem  Installs the npm packages the first time, then starts the Expo dev
rem  server. Scan the QR code with Expo Go on the phone, or press "a" in
rem  the terminal for an Android emulator.
rem
rem  The app runs without hardware: its Settings screen has a mock data
rem  source that replays a synthetic squat cycle.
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

echo Starting the Expo development server ^(Ctrl+C to stop^)...
echo.
call npx expo start
set "CODE=%ERRORLEVEL%"
if not defined KG_NOPAUSE pause
exit /b %CODE%
