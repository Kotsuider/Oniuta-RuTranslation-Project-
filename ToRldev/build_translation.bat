@echo off
setlocal
py -3.12 "%~dp0build_translation.py" %*
if errorlevel 1 exit /b 1
pause
