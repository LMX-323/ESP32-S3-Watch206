@echo off
cd /d "%~dp0"
"..\local\pyidf\Scripts\python.exe" -I -B -X utf8 app.py
if errorlevel 1 pause
