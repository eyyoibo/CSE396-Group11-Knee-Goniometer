@echo off
rem Guided hardware test of the encoders. Options: --help
call "%~dp0_program.bat" bench_test %*
exit /b %ERRORLEVEL%
