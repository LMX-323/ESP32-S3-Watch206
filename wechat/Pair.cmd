@echo off
cd /d "%~dp0"
"..\local\pyidf\Scripts\python.exe" -I -B -X utf8 pair_watch.py
pause
