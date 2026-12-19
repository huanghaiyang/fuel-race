# FuelRace project environment: keep every cache, temp file and log on D:.
$ErrorActionPreference = 'Stop'
$ProjectRoot = 'D:\sgames\fuel-race'
$env:TEMP = Join-Path $ProjectRoot '.tmp'
$env:TMP = Join-Path $ProjectRoot '.tmp'
$env:PIP_CACHE_DIR = Join-Path $ProjectRoot '.tmp\pip-cache'
$env:UE_LocalDataCachePath = Join-Path $ProjectRoot '.ue\LocalDataCache'
$env:UE_SharedDataCachePath = Join-Path $ProjectRoot '.ue\SharedDataCache'
$env:UE_DDC_CommandLine = "-ddc=$(Join-Path $ProjectRoot '.ue\LocalDataCache')"
$env:BLENDER_USER_RESOURCES = Join-Path $ProjectRoot '.blender'
$env:PYTHONPYCACHEPREFIX = Join-Path $ProjectRoot '.tmp\pycache'
$env:PYTHONPATH = Join-Path $ProjectRoot '.deps'
$env:UE_ENGINE = 'D:\UE_5.9\UE_5.9'
$env:UE_EDITOR_CMD = 'D:\UE_5.9\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$env:UE_EDITOR = 'D:\UE_5.9\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe'
$env:UE_BUILD_BAT = 'D:\UE_5.9\UE_5.9\Engine\Build\BatchFiles\Build.bat'
$env:RUNUAT = 'D:\UE_5.9\UE_5.9\Engine\Build\BatchFiles\RunUAT.bat'
$env:BLENDER = 'D:\blender\blender.exe'
$env:BLENDER_PY = 'D:\blender\5.2\python\bin\python.exe'
$env:PROJECT_ROOT = $ProjectRoot
# MSVC 14.44.35230 toolchain extracted from the VS2022 layout into the project AutoSDK.
$env:UE_SDKS_ROOT = Join-Path $ProjectRoot 'AutoSDK'
# Keep UBT logs off C:.
$env:LOCALAPPDATA_ORIG = $env:LOCALAPPDATA
Set-Location $ProjectRoot