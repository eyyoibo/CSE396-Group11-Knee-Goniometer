@echo off
rem Starts a built program: _program.bat <name> [arguments]. Builds it first if
rem it is missing.
setlocal
call "%~dp0_common.bat"
set "NAME=%~1"
set "ARGS="
:next
shift
if "%~1"=="" goto :check
set ARGS=%ARGS% "%~1"
goto :next
:check
if exist "%BIN%\%NAME%.exe" goto :start
echo %NAME% has not been built yet, building it now...
set "KG_WAS=%KG_NOPAUSE%"
set "KG_NOPAUSE=1"
call "%~dp0build_native.bat" notest
set "KG_NOPAUSE=%KG_WAS%"
if exist "%BIN%\%NAME%.exe" goto :start
echo [ERROR] %NAME% could not be built. Run run\setup.bat once.
if not defined KG_NOPAUSE pause
exit /b 1
:start
cd /d "%ROOT%"
"%BIN%\%NAME%.exe" %ARGS%
set "CODE=%ERRORLEVEL%"
if not "%CODE%"=="0" echo [INFO] %NAME% ended with code %CODE%.
if not defined KG_NOPAUSE pause
exit /b %CODE%
