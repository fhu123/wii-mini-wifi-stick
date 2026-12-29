@echo off
rem Benutzername auf dem Pi hier eintragen / put your Pi user name here
set "PI=pi@wiistick.local"
echo Stick wird an den PC gegeben ...
ssh -i "%USERPROFILE%\.ssh\wiistick_ed25519" -o IdentitiesOnly=yes -o BatchMode=yes -o ConnectTimeout=20 %PI% "sudo -n /usr/local/sbin/wii-stick pc"
if errorlevel 1 (echo. & echo Hat nicht geklappt. Ist die Wii an und im Hauptmenue? & pause & exit /b 1)
start "" explorer.exe \\wiistick.local\wii
echo Wenn du fertig bist: "Stick an Wii" doppelklicken.
timeout /t 5 >nul
