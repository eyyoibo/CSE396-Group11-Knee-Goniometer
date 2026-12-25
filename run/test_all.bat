@echo off
rem Every test: C and C++ first, then the phone app.
setlocal
call "%~dp0_common.bat"
set "KG_NOPAUSE=1"
set "FAILED=0"
call "%~dp0build_native.bat"
if errorlevel 1 set "FAILED=1"
call "%~dp0test_module4.bat"
if errorlevel 1 set "FAILED=1"
echo.
if "%FAILED%"=="0" (echo [OK] All tests passed.) else (echo [FAIL] Something failed, see above.)
pause
exit /b %FAILED%
