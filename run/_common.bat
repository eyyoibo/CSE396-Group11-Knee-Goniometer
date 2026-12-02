@echo off
rem =====================================================================
rem  _common.bat - shared setup for every launcher in this folder.
rem
rem  Not meant to be run on its own: the other scripts call it with
rem      call "%~dp0_common.bat"
rem  and it leaves two variables behind:
rem      ROOT  absolute path of the repository root
rem      PY    absolute path of the Python interpreter to use (may be empty)
rem
rem  Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin,
rem                Cansu Bulut, Mertalp Ovali
rem =====================================================================

rem Repository root is the folder above this one; resolve it to a full path.
pushd "%~dp0.." >nul
set "ROOT=%CD%"
popd >nul

set "PY="

rem 1. The project virtual environment created by run\setup.bat. Preferred,
rem    so a system Python without the project packages is never used by
rem    accident.
if exist "%ROOT%\.venv\Scripts\python.exe" set "PY=%ROOT%\.venv\Scripts\python.exe"
if defined PY goto :done

rem 2. The Windows Python launcher's default interpreter.
for /f "delims=" %%I in ('py -3 -c "import sys;print(sys.executable)" 2^>nul') do set "PY=%%I"
if defined PY goto :done

rem 3. Whatever "python" happens to mean on PATH.
for /f "delims=" %%I in ('python -c "import sys;print(sys.executable)" 2^>nul') do set "PY=%%I"

:done
exit /b 0
