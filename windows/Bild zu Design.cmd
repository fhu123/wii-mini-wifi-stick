@echo off
if "%~1"=="" (echo Zieh ein oder mehrere Bilder auf diese Datei. & pause & exit /b)
if not exist "\\wiistick.local\wii\wiiflow\themes_lite\" (echo Der Stick ist nicht erreichbar. Erst "Stick an PC" doppelklicken. & pause & exit /b 1)
python "%~dp0design_bauen.py" "\\wiistick.local\wii\wiiflow\themes_lite" --bilder %*
if errorlevel 1 echo Das hat nicht geklappt.
pause
