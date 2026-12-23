@echo off
rem Double-click to build the firmware and flash it through the USBasp.
cd /d "%~dp0"
python flash.py %*
pause
