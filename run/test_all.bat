@echo off
rem =====================================================================
rem  test_all.bat - every module's own test suite, one after another.
rem
rem  Each module is tested on its own (Module 1 with gcc, Modules 2 / 3
rem  with pytest, Module 4 with Jest) and the shared packet layer too. A
rem  summary table is printed at the end and the exit code is non-zero if
rem  anything failed, so this is also the single command for a demo check.
rem
rem  A module whose toolchain is missing is reported as SKIPPED, not as a
rem  failure: gcc, Python and Node are independent prerequisites.
rem =====================================================================
setlocal
call "%~dp0_common.bat"

rem Child scripts must not stop for a keypress inside the batch run.
set "KG_NOPAUSE=1"

set "R1=SKIPPED"
set "R2=SKIPPED"
set "R3=SKIPPED"
set "R4=SKIPPED"
set "RS=SKIPPED"
set "FAILED=0"

echo ##############################################################
echo #  Knee Goniometer - full test run
echo ##############################################################
echo.

rem ---------------------------------------------------------- Module 1 (C)
call "%~dp0test_module1.bat"
if errorlevel 1 (set "R1=FAILED" & set "FAILED=1") else (set "R1=PASSED")

rem ------------------------------------------------------ shared + Module 2
if not defined PY goto :skip_python

echo.
echo ==============================================================
echo  SHARED TESTS - 28-byte packet, CRC, synthetic stream, commands
echo ==============================================================
cd /d "%ROOT%"
"%PY%" -m pytest tests\shared tests\scripts -q
if errorlevel 1 (set "RS=FAILED" & set "FAILED=1") else (set "RS=PASSED")

echo.
call "%~dp0test_module2.bat" -q
if errorlevel 1 (set "R2=FAILED" & set "FAILED=1") else (set "R2=PASSED")

echo.
call "%~dp0test_module3.bat" -q
if errorlevel 1 (set "R3=FAILED" & set "FAILED=1") else (set "R3=PASSED")
goto :module4

:skip_python
echo.
echo [SKIP] Python not found: shared, Module 2 and Module 3 tests skipped.
echo        Run run\setup.bat to create the environment.

rem ----------------------------------------------------- Module 4 (Jest)
:module4
call npm --version >nul 2>&1
if errorlevel 1 (
    echo.
    echo [SKIP] npm not found: Module 4 tests skipped ^(install Node.js LTS^).
    goto :summary
)
echo.
call "%~dp0test_module4.bat" --silent
if errorlevel 1 (set "R4=FAILED" & set "FAILED=1") else (set "R4=PASSED")

:summary
echo.
echo ##############################################################
echo #  SUMMARY
echo ##############################################################
echo   Module 1  firmware packet/angle maths .... %R1%
echo   Shared    packet parser, generator, cmds . %RS%
echo   Module 2  desktop interface, analytics ... %R2%
echo   Module 3  pose pipeline, optical angles .. %R3%
echo   Module 4  mobile app .................... %R4%
echo ##############################################################
if "%FAILED%"=="0" (
    echo  ALL RUN SUITES PASSED
) else (
    echo  SOME SUITES FAILED - see the output above
)
echo.
if not defined KG_NOPAUSE pause
if "%FAILED%"=="0" exit /b 0
exit /b 1
