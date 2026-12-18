@echo off
del "%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\URMK_Watcher.vbs"
taskkill /f /im pythonw.exe >nul 2>&1
echo Autostart dihapus.
pause
