@echo off
setlocal
REM Optionally set SWITCH_DEPS_DIR before running if your deps-switch folder is elsewhere.
echo [1/1] Building ZombieShooter.nro with devkitA64...
python "%~dp0build_switch.py"
if errorlevel 1 (
    echo BUILD FAILED! Check devkitPro ^(C:\devkitPro^) and your deps-switch directory.
    pause
    exit /b 1
)
echo.
echo DONE! Output NRO: %~dp0..\output\ZombieShooter.nro
pause
