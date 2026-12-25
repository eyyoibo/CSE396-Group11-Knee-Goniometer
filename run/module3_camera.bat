@echo off
rem Camera window without the desktop program. Options: --help
call "%~dp0_program.bat" live_pipeline %*
exit /b %ERRORLEVEL%
