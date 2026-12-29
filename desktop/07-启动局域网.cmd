@echo off
chcp 65001 >nul
call "%~dp0Watch206.cmd" start lan
set "rc=%errorlevel%"
if not defined WATCH206_BATCH if not "%rc%"=="0" pause
exit /b %rc%
