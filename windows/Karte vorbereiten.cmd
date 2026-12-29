@echo off
rem Nimmt das Wort "resize" aus der cmdline.txt einer frisch beschriebenen Raspberry-Karte.
rem Removes the word "resize" from cmdline.txt on a freshly written Raspberry Pi card.
rem Windows vergibt manchmal keinen Laufwerksbuchstaben, darum geht es ueber den Volume-Pfad.
rem Test: "Karte vorbereiten.cmd" ORDNER
set "ORDNER=%~1"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$o=$env:ORDNER; if(-not $o){$v=@(Get-Volume | Where-Object {$_.FileSystemLabel -eq 'bootfs' -and $_.DriveType -eq 'Removable'}); if($v.Count -ne 1){Write-Host ('Laufwerke mit Namen bootfs / drives named bootfs: '+$v.Count+'. Bitte genau eine Karte einstecken / please insert exactly one card.'); exit 1}; $o=$v[0].Path}; $f=$o.TrimEnd('\')+'\cmdline.txt'; if(-not (Test-Path -LiteralPath $f)){Write-Host 'cmdline.txt fehlt / is missing'; exit 1}; $e=New-Object Text.UTF8Encoding $false; $t=[IO.File]::ReadAllText($f,$e); if($t -notmatch '(^| )root='){Write-Host 'Unbekannter Inhalt / unknown content'; exit 1}; $n=$t -replace ' resize(?=\s|$)',''; if($n -eq $t){Write-Host 'Das Wort resize steht nicht darin: schon erledigt, schon einmal gestartet oder altes System. / Word resize not found: already done, already booted or an old system.'; exit 2}; [IO.File]::WriteAllText($f,$n,$e); if([IO.File]::ReadAllText($f,$e) -ne $n){Write-Host 'Schreiben fehlgeschlagen / write failed'; exit 1}; Write-Host ('OK: resize ist raus / removed.  Karte sicher auswerfen / eject the card safely.')"
set "RC=%ERRORLEVEL%"
if "%ORDNER%"=="" pause
exit /b %RC%
