@echo off
title Rebuild and Flash STM32 Firmware
cd /d "%~dp0"

set "BUILDER=D:\ST\STM32CubeIDE_1.19.0\STM32CubeIDE\headless-build.bat"
set "WORKSPACE=%~dp0.cubeide-build-fixed"
set "CONFIG=%~dp0.cubeide-config-fixed"
set "PROJECT=%~dp0firmware"
set "OPENOCD=D:\ST\STM32CubeIDE_1.19.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.openocd.win32_2.4.200.202505051030\tools\bin\openocd.exe"
set "SCRIPTS=D:\ST\STM32CubeIDE_1.19.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.debug.openocd_2.3.100.202501240831\resources\openocd\st_scripts"
set "CFG=%~dp0firmware\Spark_DHT11_Web Debug.cfg"
set "ELF=%~dp0firmware\Debug\Spark_DHT11_Web.elf"

if not exist "%BUILDER%" goto missing
if not exist "%OPENOCD%" goto missing
if not exist "%CFG%" goto missing

if not exist "%WORKSPACE%" mkdir "%WORKSPACE%"
if not exist "%CONFIG%" mkdir "%CONFIG%"

echo Building firmware...
call "%BUILDER%" -configuration "%CONFIG%" -data "%WORKSPACE%" -import "%PROJECT%" -cleanBuild Spark_DHT11_Web/Debug
if errorlevel 1 goto build_failed
if not exist "%ELF%" goto build_failed

for %%F in ("%ELF%") do echo Firmware file timestamp: %%~tF

echo.
echo Flashing firmware...
"%OPENOCD%" -s "%SCRIPTS%" -f "%CFG%" -c "init" -c "cmsis-dap quirk enable" -c "program {%ELF%} verify reset exit"
if errorlevel 1 goto flash_failed

echo.
echo Build, flash, and verification succeeded.
echo The board has been reset and is running.
pause
exit /b 0

:missing
echo Required STM32CubeIDE or OpenOCD files were not found.
pause
exit /b 1

:build_failed
echo Firmware build failed. Check the build output above.
pause
exit /b 1

:flash_failed
echo Flash programming failed. Close CubeIDE debug sessions and try again.
pause
exit /b 1
