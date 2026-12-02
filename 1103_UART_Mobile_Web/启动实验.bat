@echo off
title STM32 Environment Monitor
cd /d "%~dp0"

set "PYTHON_EXE=D:\dev\python\python3.12.7\python.exe"
if not exist "%PYTHON_EXE%" set "PYTHON_EXE=python"

"%PYTHON_EXE%" -c "import sys" >nul 2>nul
if errorlevel 1 (
    echo.
    echo Python was not found.
    echo Install Python 3 and add it to PATH.
    echo.
    pause
    exit /b 1
)

echo Starting the environment monitor...
echo The browser will open automatically.
echo Keep this window open while using the monitor.
echo Press Ctrl+C to stop the service.
echo.

"%PYTHON_EXE%" -u server.py --simulate --host 0.0.0.0 --port 8765 --open-browser

echo.
echo The server stopped, or port 8765 is already in use.
pause
