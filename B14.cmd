@echo off
cd /d "%~dp0"
"local\pyidf\Scripts\python.exe" b14\panel.py
if errorlevel 1 pause
