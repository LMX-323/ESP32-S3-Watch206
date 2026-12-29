@echo off
setlocal
cd /d "%~dp0"
start "" "local\pyidf\Scripts\pythonw.exe" -I -B -X utf8 "mcpwatch\pair_gui.py"
