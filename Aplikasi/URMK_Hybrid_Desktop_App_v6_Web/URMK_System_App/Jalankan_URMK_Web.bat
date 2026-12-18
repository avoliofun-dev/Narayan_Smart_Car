@echo off
cd /d "%~dp0"
echo Memulai URMK Web Dashboard...
py -3 urmk_web.py
if errorlevel 1 pause
