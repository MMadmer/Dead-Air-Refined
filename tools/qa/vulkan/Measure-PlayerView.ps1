# The speed gate of the Vulkan-native work (docs/dead-air/vulkan-native/ARCHITECTURE.md, gate 6): the
# reference save under the player's own settings, the median of the runs.
#
#   tools\qa\vulkan\Measure-PlayerView.ps1                          # three runs
#   tools\qa\vulkan\Measure-PlayerView.ps1 -Runs 1 -Tag anatomy
#
# The stand's probe starts every run from the player's user.ltx. Runs land beside the stand's other runs as <Tag>-<n>.
[CmdletBinding()]
param(
    [int]$Runs = 3,
    [string]$Tag = 'view',
    [string]$Save = 'qa_qs4',
    # Console commands before the save loads.
    [string]$Pre = '',
    [int]$SettleMs = 20000,
    [int]$FpsMs = 15000,
    [int]$Seconds = 300,
    # A folder of engine modules to stage in place of bin\x64\Release (a kept build, the live game).
    [string]$Bin = '',
    # A gamedata overlay to stage in place of the working tree's (the shaders the kept build was made with).
    [string]$Overlay = '',
    # Command line arguments added to every run (a switch under measurement).
    [string]$Extra = '',
    # Lua assignments for the scenario beside its timings (qa_render_cmds = {...}: console commands once the level stands).
    [string]$Set = '',
    [string]$Rig = (& "$PSScriptRoot\..\..\place.ps1" rig),
    [string]$Out = (& "$PSScriptRoot\..\..\place.ps1" runs 'stand\qa')
)

$ErrorActionPreference = 'Stop'
$stand = Join-Path $PSScriptRoot '..\stand\Invoke-Stand.ps1'
$commands = 'rs_always_active on;r__framegen st_fg_off;rs_v_sync off;r__gpu_log 200'
if ($Pre) { $commands = "$commands;$Pre" }
$globals = "qa_fps_ms = $FpsMs; qa_settle_ms = $SettleMs"
if ($Set) { $globals = "$globals; $Set" }

$rows = @()
for ($n = 1; $n -le $Runs; $n++) {
    . {
        $name = "$Tag-$n"
        $csv = Join-Path ([IO.Path]::GetTempPath()) "$name.csv"
        # The sampler's own file output is buffered and lost when it is stopped; its standard output is not.
        $smi = Start-Process -FilePath nvidia-smi -PassThru -WindowStyle Hidden -RedirectStandardOutput $csv -ArgumentList `
            '--query-gpu=power.draw,utilization.gpu,temperature.gpu,enforced.power.limit', '--format=csv,noheader,nounits', '-lms', '500'
        try {
            $with = @{
                Name = $name; Scenario = 'user_view'; Save = $Save; Seconds = $Seconds; ExtraArgs = "-always_active $Extra".Trim()
                Globals = $globals; PreCommands = $commands; Out = $Out; Rig = $Rig
            }
            if ($Bin) { $with.Bin = $Bin }
            if ($Overlay) { $with.Overlay = $Overlay }
            $lines = & $stand @with 2>&1 | ForEach-Object { "$_" }
        } finally {
            Stop-Process -Id $smi.Id -ErrorAction SilentlyContinue
        }
        $fps = ($lines | Select-String '\[qa\] FPS ([\d.]+)' | Select-Object -Last 1)
        $busy = @(Get-Content $csv -ErrorAction SilentlyContinue | ForEach-Object { , ($_ -split ',\s*') } |
            Where-Object { [double]$_[1] -ge 50 } | Select-Object -Last 30)
        Remove-Item $csv -Force -ErrorAction SilentlyContinue
        $rows += [pscustomobject]@{
            Run   = $name
            Fps   = if ($fps) { [double]$fps.Matches[0].Groups[1].Value } else { $null }
            Watts = if ($busy) { [math]::Round(($busy | ForEach-Object { [double]$_[0] } | Measure-Object -Average).Average, 1) } else { $null }
            Limit = if ($busy) { [math]::Round(($busy | ForEach-Object { [double]$_[3] } | Measure-Object -Average).Average) } else { $null }
            Busy  = if ($busy) { [math]::Round(($busy | ForEach-Object { [double]$_[1] } | Measure-Object -Average).Average) } else { $null }
            Temp  = if ($busy) { [math]::Round(($busy | ForEach-Object { [double]$_[2] } | Measure-Object -Average).Average) } else { $null }
            Fatal = [bool]($lines | Select-String 'FATAL')
        }
        $rows[-1] | Format-Table -AutoSize -HideTableHeaders | Out-String -Width 160 | ForEach-Object Trim
    }
}

function Get-Median([double[]]$v) {
    $s = @($v | Sort-Object)
    if (-not $s.Count) { return $null }
    if ($s.Count % 2) { $s[($s.Count - 1) / 2] } else { ($s[$s.Count / 2 - 1] + $s[$s.Count / 2]) / 2 }
}

$fpsValues = @($rows | Where-Object { $_.Fps } | ForEach-Object Fps)
"median: {0:N1} FPS over {1} run(s)" -f (Get-Median $fpsValues), $fpsValues.Count
