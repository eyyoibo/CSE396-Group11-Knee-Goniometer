@echo off
rem Once per computer: compiler and libraries (MSYS2), MediaPipe with the pose
rem model, the build, and the packages of the phone app if Node.js is there.
setlocal
call "%~dp0_common.bat"
set "KG_NOPAUSE=1"
if exist "C:\msys64\usr\bin\bash.exe" goto :packages
echo [ERROR] MSYS2 is missing. Install it from https://www.msys2.org into
echo         C:\msys64 and run this script again.
goto :fail
:packages
echo --- Compiler and libraries ---------------------------------
set "MSYSTEM=UCRT64"
C:\msys64\usr\bin\bash.exe -lc "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,opencv,qt6-base,libxlsxwriter}"
if errorlevel 1 goto :fail
echo.
echo --- MediaPipe and the pose model ---------------------------
C:\msys64\ucrt64\bin\cmake.exe -P "%ROOT%\module3_vision\download_deps.cmake"
if errorlevel 1 goto :fail
echo.
echo --- Build and tests ----------------------------------------
call "%~dp0build_native.bat"
if errorlevel 1 goto :fail
call npm --version >nul 2>&1
if errorlevel 1 goto :no_node
echo.
echo --- Phone app ----------------------------------------------
cd /d "%ROOT%\module4_mobile_app"
call npm install
if errorlevel 1 goto :fail
goto :ok
:no_node
echo [INFO] Node.js is missing, so the phone app was left out.
:ok
echo.
echo [OK] Ready. Start the desktop program with run\module2_desktop.bat
pause
exit /b 0
:fail
echo.
echo [FAIL] Setup did not finish, see above.
pause
exit /b 1
