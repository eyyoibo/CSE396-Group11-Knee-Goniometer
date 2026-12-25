@echo off
rem Text output of the ESP32 over USB. Options: --help
call "%~dp0_program.bat" serial_monitor %*
exit /b %ERRORLEVEL%
