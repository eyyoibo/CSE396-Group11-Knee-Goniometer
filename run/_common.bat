@echo off
rem Shared by the other scripts: the repository root (ROOT), the folder of the
rem built programs (BIN), and MSYS2 on PATH, which has the DLLs they need.
pushd "%~dp0.." >nul
set "ROOT=%CD%"
popd >nul
set "BIN=%ROOT%\build\ucrt64\bin"
if exist "C:\msys64\ucrt64\bin" set "PATH=C:\msys64\ucrt64\bin;%PATH%"
exit /b 0
