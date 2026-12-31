param(
    [string]$Mode = "cell",
    [string]$Cell = "Q10",
    [string]$Tag = "qa",
    [string]$Extra = "",
    [int]$TimeoutSec = 130
)
# Unified QA launcher. ONE game instance at a time is enforced by a named mutex shared by every automation run;
# any leftover game process is terminated before the run starts.
. D:\sgames\fuel-race\Tools\Env.ps1
Set-Location D:\sgames\fuel-race
$mutex = New-Object System.Threading.Mutex($false, "Global\FuelRaceQA_SingleInstance")
if (-not $mutex.WaitOne(0)) { Write-Output "SKIP: another FuelRace QA instance is already running"; exit 2 }
try {
    Get-Process UnrealEditor*, FuelRace -ErrorAction SilentlyContinue | ForEach-Object { try { $_.Kill() } catch {} }
    Start-Sleep 2
    Remove-Item Saved\Logs\FuelRace.log -ErrorAction SilentlyContinue
    $done = ".tmp\run_qa_$Tag.done"
    Remove-Item $done -ErrorAction SilentlyContinue
    $shotDir = "D:\sgames\fuel-race\Screenshots\QA_$Tag"
    Remove-Item $shotDir -Recurse -ErrorAction SilentlyContinue
    $t0 = Get-Date
    $argList = @('D:\sgames\fuel-race\FuelRace.uproject', '-game', '-AutoDemo', "-AutoMode=$Mode", '-windowed', '-ResX=1920', '-ResY=1080', "-AutoShotDir=$shotDir")
    if ($Mode -eq 'cell' -or $Mode -eq 'dev') { $argList += "-Cell=$Cell" }
    if ($Extra) { $argList += $Extra.Split(' ') }
    $p = Start-Process $env:UE_EDITOR_CMD -ArgumentList $argList -PassThru
    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    while ((Get-Process -Id $p.Id -ErrorAction SilentlyContinue) -and ((Get-Date) -lt $deadline)) { Start-Sleep -Milliseconds 1500 }
    $alive = [bool](Get-Process -Id $p.Id -ErrorAction SilentlyContinue)
    if ($alive) { $p.Kill() }
    $elapsed = [int]((Get-Date) - $t0).TotalSeconds
    "mode=$Mode cell=$Cell tag=$Tag elapsed=$elapsed alive=$alive" | Out-File -Encoding utf8 $done
    Select-String -Path Saved\Logs\FuelRace.log -Pattern 'World built|DevGrid built|cell jump|Screenshot requested|AutoDemo finished|PERF |SPLIT |SPRINT |UPGRADE |RESULT |CAR CONTACT|\[P58QA\]|\[P90QA\]|\[FuelDev\]|Fatal|Error:' |
        ForEach-Object { $_.Line.Trim() } | Select-Object -Last 18 | Out-File -Encoding utf8 -Append $done
} finally {
    try { $mutex.ReleaseMutex() } catch {}
    $mutex.Dispose()
}