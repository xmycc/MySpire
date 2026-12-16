@echo off
cd /d "%~dp0.."
echo Starting Slay the Spire C++ Graphical Developer Studio...
python tools\dev_studio_web.py %*
pause
