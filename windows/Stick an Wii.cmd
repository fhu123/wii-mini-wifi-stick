@echo off
rem Benutzername auf dem Pi hier eintragen / put your Pi user name here
set "PI=pi@wiistick.local"
echo Stick wird an die Wii gegeben ...
ssh -i "%USERPROFILE%\.ssh\wiistick_ed25519" -o IdentitiesOnly=yes -o BatchMode=yes -o ConnectTimeout=20 %PI% "sudo -n /usr/local/sbin/wii-stick wii"
if errorlevel 1 (echo. & echo Hat nicht geklappt. Bitte noch einmal versuchen. & pause & exit /b 1)
echo Fertig. Jetzt darfst du den Homebrew Channel oeffnen.
timeout /t 5 >nul
