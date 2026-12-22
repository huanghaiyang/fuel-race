@echo off
rem FUEL: AFTERBURN - Debug launcher (latest local source + assets, NO packaging needed).
rem Runs the UE 5.9 editor in -game mode (Development, non-Shipping):
rem   * game window + live console log window (-log)
rem   * dev-only QA grid matrix A1..S20 on by default (append -NoDevGrid to hide it)
rem   * console commands FuelGrid 0^|1 and FuelCell <Q10> [yaw] are available
rem   * extra arguments are forwarded, e.g.  Run_FuelRace_Debug.bat -NoDevGrid -ResX=3840 -ResY=2160
setlocal
set "ROOT=%~dp0"
set "UE=D:\UE_5.9\UE_5.9"
set "EDITOR=%UE%\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%EDITOR%" (
    echo [FuelRace] UE 5.9 editor not found: %EDITOR%
    pause
    exit /b 1
)
if not exist "%ROOT%Binaries\Win64\UnrealEditor-FuelRace.dll" (
    echo [FuelRace] Editor module missing. Compile FuelRaceEditor Win64 Development first.
    pause
    exit /b 1
)

rem Single-instance guard: never run two game instances at once.
powershell -NoProfile -Command "if (Get-Process UnrealEditor,UnrealEditor-Win64-DebugGame,FuelRace-Win64-Shipping,FuelRace -ErrorAction SilentlyContinue) { exit 1 }"
if errorlevel 1 (
    echo [FuelRace] A FuelRace / UnrealEditor instance is already running. Close it before launching debug mode.
    exit /b 1
)

rem Keep every temp file, DDC and log on D: inside the project (nothing written to C:).
if not exist "%ROOT%.tmp" mkdir "%ROOT%.tmp"
set "TEMP=%ROOT%.tmp"
set "TMP=%ROOT%.tmp"
set "UE_LocalDataCachePath=%ROOT%.ue\LocalDataCache"
set "UE_SharedDataCachePath=%ROOT%.ue\SharedDataCache"
set "UE_DDC_CommandLine=-ddc=%ROOT%.ue\LocalDataCache"

echo [FuelRace] Debug launch: %EDITOR% -game -windowed -ResX=1920 -ResY=1080 -log %*
echo [FuelRace] Log: %ROOT%Saved\Logs\FuelRace.log   (dev grid on by default; append -NoDevGrid to disable)
start "" "%EDITOR%" "%ROOT%FuelRace.uproject" -game -windowed -ResX=1920 -ResY=1080 -log %*
endlocal