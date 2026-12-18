@echo off
set "V=%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\URMK_Watcher.vbs"
echo Set s = CreateObject("WScript.Shell") > "%V%"
echo s.Run "pythonw ""%~dp0urmk_watcher.py""", 0 >> "%V%"
wscript "%V%"
echo Autostart terpasang. Watcher aktif sekarang dan setiap Windows login.
pause
