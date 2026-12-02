@echo off
title STM32 Serial Monitor
cd /d "%~dp0"

set /p COMPORT=Enter serial port, for example COM5: 
if "%COMPORT%"=="" exit /b 1

set "PYTHON_EXE=D:\dev\python\python3.12.7\python.exe"
if not exist "%PYTHON_EXE%" set "PYTHON_EXE=python"

"%PYTHON_EXE%" -u server.py --serial %COMPORT% --host 0.0.0.0 --port 8765 --open-browser
if errorlevel 1 (
    echo.
    echo Failed to start. Check the COM port and install pyserial.
    pause
)
