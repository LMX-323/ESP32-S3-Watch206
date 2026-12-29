@echo off
chcp 65001 >nul
setlocal
if not defined WATCH206_PYTHON set "WATCH206_PYTHON=%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe"
"%WATCH206_PYTHON%" -I -B -X utf8 "%~dp0phone_input.py" %*
if errorlevel 1 if not defined WATCH206_BATCH pause
