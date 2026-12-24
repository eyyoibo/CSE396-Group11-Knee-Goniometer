@echo off
rem =====================================================================
rem  build_native.bat - build and test the C / C++ part of the project.
rem
rem      run\build_native.bat             configure, build, run the C tests
rem      run\build_native.bat notest      without the tests
rem
rem  Needs MSYS2 in C:\msys64 with these packages (MSYS2 UCRT64 shell):
rem      pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}
rem
rem  The Python modules that were already moved to C load
rem  build\ucrt64\bin\libkg.dll, so run this after every pull that changes
rem  core\.
rem =====================================================================
setlocal
call "%~dp0_common.bat"
cd /d "%ROOT%"

set "UCRT=C:\msys64\ucrt64\bin"
if exist "%UCRT%\cmake.exe" goto :have_cmake
echo [ERROR] %UCRT%\cmake.exe not found. Install MSYS2 ^(msys2.org^), then in its
echo         UCRT64 shell:
echo           pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}
if not defined KG_NOPAUSE pause
exit /b 1

:have_cmake
set "PATH=%UCRT%;%PATH%"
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
