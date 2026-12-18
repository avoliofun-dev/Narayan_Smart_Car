@echo off
cd /d "%~dp0"
py -3 URMK_System_App.py
if errorlevel 1 pause
