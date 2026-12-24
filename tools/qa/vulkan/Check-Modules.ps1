# Gate 4 of the Vulkan-native work (docs/dead-air/vulkan-native/ARCHITECTURE.md, section 10): the modules
# the game holds after a level is loaded on Vulkan, and who brought each DirectX module among them.
#
#   tools\qa\vulkan\Check-Modules.ps1                 # the reference save
#
# The stand runs its scenario as always; once the scenario has printed its frame rate the level is loaded
# and every renderer feature has drawn, and the module list is read from the stand's own process.
[CmdletBinding()]
param(
    [string]$Save = 'qa_qs4',
    [string]$Name = 'modules',
    [string]$Pre = '',
    [int]$Seconds = 240,
    [string]$Bin = '',
    [string]$Rig = (& "$PSScriptRoot\..\..\place.ps1" rig),
    [string]$Out = (& "$PSScriptRoot\..\..\place.ps1" runs 'stand\qa')
)

$ErrorActionPreference = 'Stop'
$stand = Join-Path $PSScriptRoot '..\stand\Invoke-Stand.ps1'
$gate = Join-Path $PSScriptRoot '..\..\vulkan_native\modules_gate.py'
$log = Join-Path $Rig 'appdata\logs' (& "$PSScriptRoot\..\..\place.ps1" log_name)
$commands = 'rs_always_active on'
if ($Pre) { $commands = "$commands;$Pre" }
$marker = '\[qa\] FPS '

$stand_args = @{
    Name = $Name; Scenario = 'user_view'; Save = $Save; Seconds = $Seconds; ExtraArgs = "-always_active"
    Globals = 'qa_fps_ms = 4000; qa_settle_ms = 30000; qa_hold_ms = 20000'; PreCommands = $commands; Out = $Out; Rig = $Rig
}
if ($Bin) { $stand_args.Bin = $Bin }
$started = Get-Date
$run = Start-Job -ScriptBlock { param($script, $with) & $script @with } -ArgumentList $stand, $stand_args

$code = 1
try {
    $read = $false
    while ($run.State -eq 'Running' -and ((Get-Date) - $started).TotalSeconds -lt ($Seconds + 120)) {
        Start-Sleep -Seconds 3
        # The game's reporter is the same program: the game is the large one.
        $game = Get-Process xrEngine -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($Rig, 'OrdinalIgnoreCase') } |
            Sort-Object PrivateMemorySize64 -Descending | Select-Object -First 1
        if (-not $game) { continue }
        $fresh = (Test-Path -LiteralPath $log) -and (Get-Item -LiteralPath $log).LastWriteTime -gt $started
        if ($fresh -and (Select-String -LiteralPath $log -Pattern $marker -Quiet)) {
            python $gate --pid $game.Id --engine (Split-Path $game.Path)
            $code = $LASTEXITCODE
            $read = $true
            break
        }
    }
    if (-not $read) { Write-Output 'modules: the scenario never reached its frame rate line; nothing was read' }
} finally {
    if (-not (Wait-Job $run -Timeout ($Seconds + 60))) {
        Get-Process xrEngine -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($Rig, 'OrdinalIgnoreCase') } |
            Stop-Process -Force
    }
    Receive-Job $run -ErrorAction SilentlyContinue | Select-String 'FATAL|not found|cannot' | ForEach-Object { "  stand: $($_.Line)" }
    Remove-Job $run -Force
}
exit $code
