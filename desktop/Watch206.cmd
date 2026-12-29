@echo off
setlocal
set "py=%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe"
if defined WATCH206_PYTHON set "py=%WATCH206_PYTHON%"
if not exist "%py%" (
  echo Python runtime missing.
  exit /b 2
)
"%py%" -I -B -X utf8 "%~dp0app.py" %*
exit /b %errorlevel%
