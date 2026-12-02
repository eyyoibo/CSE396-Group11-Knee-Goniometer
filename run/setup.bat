@echo off
rem =====================================================================
rem  setup.bat - one-time environment setup for the whole project.
rem
rem  Creates .venv in the repository root, installs the Python packages of
rem  Module 2 and Module 3 into it and downloads the MediaPipe pose model.
rem  Every other script in run\ then picks that .venv up automatically.
rem
rem  Run this once per computer (and again after a requirements.txt change).
rem =====================================================================
setlocal
call "%~dp0_common.bat"

echo ==============================================================
echo  Knee Goniometer - environment setup
echo ==============================================================

if exist "%ROOT%\.venv\Scripts\python.exe" goto :have_venv

rem --- No virtual environment yet: find a system interpreter to build one.
set "BOOTSTRAP="
for /f "delims=" %%I in ('py -3 -c "import sys;print(sys.executable)" 2^>nul') do set "BOOTSTRAP=%%I"
if defined BOOTSTRAP goto :make_venv
for /f "delims=" %%I in ('python -c "import sys;print(sys.executable)" 2^>nul') do set "BOOTSTRAP=%%I"
if defined BOOTSTRAP goto :make_venv

echo [ERROR] No Python found. Install Python 3.12 or newer from python.org
echo         and tick "Add python.exe to PATH", then run this script again.
goto :fail

:make_venv
echo Creating the virtual environment with:
"%BOOTSTRAP%" --version
"%BOOTSTRAP%" -m venv "%ROOT%\.venv"
if errorlevel 1 (
    echo [ERROR] Could not create %ROOT%\.venv
    goto :fail
)
goto :install

:have_venv
echo Virtual environment already present, reusing it.

:install
set "PY=%ROOT%\.venv\Scripts\python.exe"
cd /d "%ROOT%"

echo.
echo --- Upgrading pip -------------------------------------------
"%PY%" -m pip install --upgrade pip

echo.
echo --- Module 2 packages (PyQt6, pyqtgraph, pyserial, ...) ------
"%PY%" -m pip install -r module2_interface_rmse\requirements.txt
if errorlevel 1 goto :fail

echo.
echo --- Module 3 packages (OpenCV, MediaPipe, SciPy, ...) --------
"%PY%" -m pip install -r module3_mediapipe_simulation\requirements.txt
if errorlevel 1 (
    echo [WARNING] The vision packages failed to install.
    echo           MediaPipe has no wheel for every Python version. If that is
    echo           the cause, delete .venv and run this script again from a
    echo           Python 3.12 install. Modules 1 and 2 still work without it,
    echo           using the simulated camera source.
)

echo.
echo --- Test tooling (pytest, flake8) ---------------------------
"%PY%" -m pip install pytest flake8
if errorlevel 1 goto :fail

echo.
echo --- MediaPipe pose model ------------------------------------
"%PY%" scripts\download_pose_model.py
if errorlevel 1 (
    echo [WARNING] The pose model could not be downloaded; Module 3 needs it.
    echo           Retry later with:
    echo             .venv\Scripts\python scripts\download_pose_model.py
)

echo.
echo ==============================================================
echo  Setup finished. Next:
echo    run\test_all.bat          check every module
echo    run\module2_desktop.bat   start the desktop application
echo ==============================================================
if not defined KG_NOPAUSE pause
exit /b 0

:fail
echo.
echo Setup FAILED. Nothing else in run\ will work until this succeeds.
if not defined KG_NOPAUSE pause
exit /b 1
