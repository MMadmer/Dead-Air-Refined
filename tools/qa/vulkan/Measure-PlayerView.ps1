# The speed gate of the Vulkan-native work (docs/dead-air/vulkan-native/ARCHITECTURE.md, gate 6): the
# reference save under the player's own settings, the renderers in turn, the median of the runs of each.
#
#   tools\qa\vulkan\Measure-PlayerView.ps1                          # -r4 against -r6, three runs each
#   tools\qa\vulkan\Measure-PlayerView.ps1 -Api '-r6' -Runs 1 -Tag anatomy
#
# The stand's probe rebuilds user.ltx from its pristine copy: the player's file stands in for that copy
# while the runs last and the copy comes back afterwards. The renderers alternate so a card that warms up
# does not favour one of them. Runs land beside the stand's other runs as <Tag>-<api>-<n>.
[CmdletBinding()]
param(
    [string[]]$Api = @('-r4', '-r6'),
    [int]$Runs = 3,
    [string]$Tag = 'view',
    [string]$Save = 'qa_qs4',
    # Console commands before the save loads; ray tracing off by default: DirectX 11 has none.
    [string]$Pre = 'r__rtao 0;r__rt_gi 0;r__rt_shadows 0;r__rt_reflections 0',
    [int]$SettleMs = 20000,
    [int]$FpsMs = 15000,
    [int]$Seconds = 300,
    # A folder of engine modules to stage in place of bind\Release (a kept build, the live game).
    [string]$Bin = '',
    # Command line arguments added to every run (a switch under measurement).
    [string]$Extra = '',
    # Lua assignments for the scenario beside its timings (qa_render_cmds = {...}: console commands once the level stands).
    [string]$Set = '',
    [string]$PlayerSettings = 'D:\Games\Dead Air\appdata\user.ltx',
    [string]$Rig = 'D:\Games\Dead Air\_qa\lightdiag',
    [string]$Out = 'D:\Games\Dead Air\_work\dx12-features-20260928\qa'
)

$ErrorActionPreference = 'Stop'
$stand = Join-Path $PSScriptRoot '..\dx12\Invoke-Dx12Stand.ps1'
$pristine = Join-Path $Rig 'appdata\user.ltx.content-probe-backup'
$kept = Join-Path ([IO.Path]::GetTempPath()) ("probe-backup-{0}.ltx" -f [guid]::NewGuid().ToString('N'))
$commands = 'rs_always_active on;r__framegen st_fg_off;rs_v_sync off;r__gpu_log 200'
if ($Pre) { $commands = "$commands;$Pre" }
$globals = "qa_fps_ms = $FpsMs; qa_settle_ms = $SettleMs"
if ($Set) { $globals = "$globals; $Set" }

Copy-Item -LiteralPath $pristine -Destination $kept -Force
$rows = @()
try {
    Copy-Item -LiteralPath $PlayerSettings -Destination $pristine -Force
    for ($n = 1; $n -le $Runs; $n++) {
        foreach ($a in $Api) {
            $name = "$Tag$a-$n"
            $csv = Join-Path ([IO.Path]::GetTempPath()) "$name.csv"
            # The sampler's own file output is buffered and lost when it is stopped; its standard output is not.
            $smi = Start-Process -FilePath nvidia-smi -PassThru -WindowStyle Hidden -RedirectStandardOutput $csv -ArgumentList `
                '--query-gpu=power.draw,utilization.gpu,temperature.gpu,enforced.power.limit', '--format=csv,noheader,nounits', '-lms', '500'
            try {
                $with = @{
                    Name = $name; Scenario = 'user_view'; Save = $Save; Seconds = $Seconds; ExtraArgs = "$a -always_active $Extra".Trim()
                    Globals = $globals; PreCommands = $commands; Out = $Out; Rig = $Rig
                }
                if ($Bin) { $with.Bin = $Bin }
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
                Api   = $a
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
} finally {
    Copy-Item -LiteralPath $kept -Destination $pristine -Force
    Remove-Item -LiteralPath $kept -Force
}

function Get-Median([double[]]$v) {
    $s = @($v | Sort-Object)
    if (-not $s.Count) { return $null }
    if ($s.Count % 2) { $s[($s.Count - 1) / 2] } else { ($s[$s.Count / 2 - 1] + $s[$s.Count / 2]) / 2 }
}

$median = @{}
foreach ($a in $Api) {
    $median[$a] = Get-Median @($rows | Where-Object { $_.Api -eq $a -and $_.Fps } | ForEach-Object Fps)
    "median {0}: {1:N1} FPS over {2} run(s)" -f $a, $median[$a], @($rows | Where-Object { $_.Api -eq $a -and $_.Fps }).Count
}
if ($median['-r4'] -and $median['-r6']) {
    "Vulkan against DirectX 11: {0:P1}" -f ($median['-r6'] / $median['-r4'] - 1)
}
