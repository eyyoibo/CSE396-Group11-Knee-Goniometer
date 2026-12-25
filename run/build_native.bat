@echo off
rem Builds the C and C++ programs and runs their tests.
rem   build_native.bat          build and test
rem   build_native.bat notest   build only
setlocal
call "%~dp0_common.bat"
cd /d "%ROOT%"
if exist "C:\msys64\ucrt64\bin\cmake.exe" goto :have_cmake
echo [ERROR] CMake of MSYS2 is missing. Run run\setup.bat once.
if not defined KG_NOPAUSE pause
exit /b 1
:have_cmake
cmake --preset ucrt64
if errorlevel 1 goto :fail
cmake --build --preset ucrt64
if errorlevel 1 goto :fail
if /i "%~1"=="notest" goto :done
ctest --preset ucrt64
if errorlevel 1 goto :fail
:done
echo.
echo [OK] Native build finished: build\ucrt64\bin
if not defined KG_NOPAUSE pause
exit /b 0
:fail
echo.
echo [FAIL] Native build or tests failed, see above.
if not defined KG_NOPAUSE pause
exit /b 1
