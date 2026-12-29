@echo off
chcp 65001 >nul
call "%~dp0Watch206.cmd" provision
set "rc=%errorlevel%"
if not defined WATCH206_BATCH pause
exit /b %rc%
