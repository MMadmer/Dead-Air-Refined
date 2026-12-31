# The ladder of the quality presets in numbers: a run of the stand for each, the same save and views, and a table of the
# GPU's time, the frame rate and the video memory (tools\qa\water\preset_view.lua).
#
#   pwsh -NoProfile -File tools\qa\stand\Measure-Presets.ps1 -Tag ladder
#
# The upscaler, frame generation and ray tracing are outside the presets and off; anti-aliasing is the one a preset brings.
[CmdletBinding()]
param(
    [string]$Tag = 'ladder',
    [string]$Save = 'qa_pedro',
    [string[]]$Presets = @('Minimum', 'Low', 'Default', 'High', 'Extreme'),
    [string]$Resolution = '2560x1440 (60Hz)',
    [string]$Bin = '',
    [int]$Seconds = 300,
    [string]$Out = (& "$PSScriptRoot\..\..\place.ps1" runs 'stand\qa')
)

$ErrorActionPreference = 'Stop'
$smoothing = @{ Minimum = 'st_aa_fxaa'; Low = 'st_aa_fxaa'; Default = 'st_aa_smaa'; High = 'st_aa_smaa'; Extreme = 'st_aa_taa' }
$rows = foreach ($preset in $Presets) {
    $name = "$Tag-$($preset.ToLower())"
    $dir = Join-Path $Out $name
    New-Item -ItemType Directory -Force -Path $Out | Out-Null
    $memory = Join-Path $Out "$name-vram.txt"
    $watch = Start-Process pwsh -PassThru -WindowStyle Hidden -ArgumentList '-NoProfile', '-File',
        "`"$(Join-Path $PSScriptRoot 'Measure-StandVram.ps1')`"", '-OutFile', "`"$memory`"", '-MaxSeconds', ($Seconds + 120)
    $with = @{
        Name = $name; Scenario = 'preset_view'; Save = $Save; Seconds = $Seconds; Out = $Out
        PreCommands = "rs_always_active on;vid_mode $Resolution;_preset $preset;r__aa $($smoothing[$preset]);rs_v_sync off;r__fsr st_fsr_off;" +
            'r__dlss st_dlss_off;r__xess st_xess_off;r__framegen st_fg_off;' +
            'r__rt_gi 0;r__rt_shadows 0;r__rt_reflections 0;r__rtao 0'
    }
    if ($Bin) { $with.Bin = $Bin }
    & (Join-Path $PSScriptRoot 'Invoke-Stand.ps1') @with *> (Join-Path $Out "$name-run.txt")
    Wait-Process -Id $watch.Id -Timeout 60 -ErrorAction SilentlyContinue

    $view = ''; $gpu = @{}; $fps = @{}
    foreach ($line in Get-Content (Join-Path $dir 'log.txt')) {
        if ($line -match '\[qa\] VIEW (\w+)') { $view = $Matches[1]; $gpu[$view] = @() }
        elseif ($view -and $line -match '\[gpu\] frame=([0-9.]+)') { $gpu[$view] += [double]$Matches[1] }
        elseif ($view -and $line -match '\[qa\] FPS ([0-9.]+)') { $fps[$view] = [double]$Matches[1] }
    }
    $mean = { param($v) if ($gpu[$v]) { [math]::Round(($gpu[$v] | Select-Object -Skip 1 | Measure-Object -Average).Average, 2) } }
    [pscustomobject]@{
        Preset = $preset
        NoonMs = & $mean 'noon'; NoonFps = $fps['noon']
        StormMs = & $mean 'storm'; StormFps = $fps['storm']
        OpenMs = & $mean 'open'; OpenFps = $fps['open']
        VramMB = if ((Get-Content $memory -TotalCount 1) -match 'peak dedicated (\d+)') { [int]$Matches[1] }
    }
}
$rows | Format-Table -AutoSize | Out-String -Width 160
$rows | Export-Csv (Join-Path $Out "$Tag.csv") -NoTypeInformation
