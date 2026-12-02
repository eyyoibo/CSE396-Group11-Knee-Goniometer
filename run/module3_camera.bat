@echo off
rem =====================================================================
rem  module3_camera.bat - MODULE 3: camera application (MediaPipe pose).
rem
rem  Opens the camera, runs the pose pipeline and shows its own window with
rem  the skeleton overlay, the knee angle arc, the HUD (angle, visibility,
rem  FPS) and the measured leg - the one that faces the camera.
rem
rem  Any extra arguments are passed straight to the pipeline, e.g.
rem      run\module3_camera.bat --camera 1 --csv trial01.csv
rem      run\module3_camera.bat --video trial01.mp4 --side right
rem  Press q or ESC in the window to stop.
rem =====================================================================
setlocal
call "%~dp0_common.bat"

if not defined PY (
    echo [ERROR] No Python found. Run run\setup.bat first.
    if not defined KG_NOPAUSE pause
    exit /b 1
)

cd /d "%ROOT%"

rem The pose model is a separate ~9 MB download and is git-ignored.
if not exist "%ROOT%\module3_mediapipe_simulation\models\*.task" (
    echo Pose model missing, downloading it once...
    "%PY%" scripts\download_pose_model.py
    if errorlevel 1 (
        echo [ERROR] Could not download the model. Check the internet connection.
        if not defined KG_NOPAUSE pause
        exit /b 1
    )
)

echo Starting Module 3 camera pipeline...
echo   Python: %PY%
echo   Stop:   press q or ESC in the video window
echo.
rem Camera 0 is the built-in laptop camera on most machines; override with
rem --camera N. run\module2_desktop.bat has a Rescan button that lists the
rem indices that actually work on this PC.
"%PY%" -m module3_mediapipe_simulation.src.live_pipeline %*
set "CODE=%ERRORLEVEL%"
if not "%CODE%"=="0" (
    echo.
    echo [ERROR] The pipeline exited with code %CODE%.
    echo         Code 2 means the pose model is missing; anything else is
    echo         usually a camera held by another application.
)
if not defined KG_NOPAUSE pause
exit /b %CODE%
