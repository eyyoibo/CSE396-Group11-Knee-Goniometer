@echo off
rem =====================================================================
rem  test_module1.bat - MODULE 1 unit tests (firmware, no ESP32 needed).
rem
rem  packet_core.c has no ESP-IDF dependency on purpose, so the firmware's
rem  CRC-16, pulse-to-angle conversion and 28-byte packet framing can be
rem  compiled and tested with a plain host compiler. The suite also checks
rem  config.h / telemetry_packet.h for consistency.
rem
rem  Source: tests\module1_hardware_encoder\test_packet_core.c
rem  Needs gcc: MSYS2 / MinGW-w64, or any gcc on PATH.
rem =====================================================================
setlocal
call "%~dp0_common.bat"
cd /d "%ROOT%"

rem --- Locate a C compiler. A tool counts as present when it answers
rem     --version; "where" is avoided because it lives in System32, which a
rem     stripped PATH may not contain. MSYS2 comes before PATH: the old
rem     MinGW.org gcc 6 (C:\MinGW) pads the packed 28-byte struct and fails.
set "CC="
if exist "C:\msys64\ucrt64\bin\gcc.exe" set "CC=C:\msys64\ucrt64\bin\gcc.exe"
if defined CC goto :have_cc
if exist "C:\msys64\mingw64\bin\gcc.exe" set "CC=C:\msys64\mingw64\bin\gcc.exe"
if defined CC goto :have_cc
gcc --version >nul 2>&1
if not errorlevel 1 set "CC=gcc"
if defined CC goto :have_cc

echo [ERROR] No C compiler found. Install MSYS2 ^(msys2.org^) and then:
echo           pacman -S mingw-w64-ucrt-x86_64-gcc
echo         or add a recent gcc to PATH.
if not defined KG_NOPAUSE pause
exit /b 1

:have_cc
rem gcc needs its own DLLs, which are next to it.
for %%I in ("%CC%") do if not "%%~dpI"=="" set "PATH=%%~dpI;%PATH%"
if not exist "%ROOT%\build" mkdir "%ROOT%\build"
set "EXE=%ROOT%\build\test_packet_core.exe"

echo ==============================================================
echo  MODULE 1 TESTS - firmware packet/angle maths
echo ==============================================================
echo Compiler: %CC%
"%CC%" -std=c11 -Wall -Wextra -Werror ^
    -I "%ROOT%\core\include" ^
    -I "%ROOT%\module1_hardware_encoder\include" ^
    -o "%EXE%" ^
    "%ROOT%\tests\module1_hardware_encoder\test_packet_core.c" ^
    "%ROOT%\core\src\packet_core.c" -lm
if errorlevel 1 (
    echo.
    echo [FAIL] The firmware test suite did not compile.
    if not defined KG_NOPAUSE pause
    exit /b 1
)

echo.
"%EXE%"
set "CODE=%ERRORLEVEL%"
echo.
if "%CODE%"=="0" (
    echo [OK] Module 1 tests passed.
) else (
    echo [FAIL] Module 1 tests failed ^(exit code %CODE%^).
)
if not defined KG_NOPAUSE pause
exit /b %CODE%
