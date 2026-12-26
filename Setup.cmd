@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
set "PYTHONPATH="
set "PYTHONHOME="
set "PYTHONHASHSEED=0"
set "PYTHONDONTWRITEBYTECODE=1"
set "PYTHONUTF8=1"
set "IMAGEIO_FFMPEG_EXE="
set "runner=py -3.13"
py -3.13 -V >nul 2>&1
if errorlevel 1 set "runner=python"
%runner% -c "import sys; assert (3,12) <= sys.version_info[:2] <= (3,14) and sys.maxsize > 2**32" >nul 2>&1
if errorlevel 1 (
    echo Install 64-bit Python 3.13 with pip and the Python launcher, then run Setup again.
    goto failed
)
if not exist "evil_dead_recomp.exe" (
    call "tools\release\compile.cmd" --check
    if errorlevel 1 goto failed
)
if not exist ".venv\Scripts\python.exe" (
    echo Setting up a private Python environment ...
    %runner% -m venv .venv
    if errorlevel 1 goto failed
)
".venv\Scripts\python.exe" -m pip install --disable-pip-version-check --only-binary=:all: -r "tools\release\requirements.txt"
if errorlevel 1 goto failed
".venv\Scripts\python.exe" -u "tools\release\setup_game.py" %*
if errorlevel 1 goto failed
popd
if "%~1"=="" pause
exit /b 0
:failed
echo Setup stopped. Check the message above. You can run Setup again after fixing it.
popd
if "%~1"=="" pause
exit /b 1
