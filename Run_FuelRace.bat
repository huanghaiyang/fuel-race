@echo off
rem FUEL: AFTERBURN launcher - keeps save data and logs on D: inside the project folder.
setlocal
set "ROOT=%~dp0"
start "" "%ROOT%Build\Windows\FuelRace.exe" -UserDir="%ROOT%Saved\PackagedUser" -windowed -ResX=1920 -ResY=1080 %*
endlocal