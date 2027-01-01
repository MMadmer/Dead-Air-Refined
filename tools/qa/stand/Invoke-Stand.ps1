# One stand run. Stages the renderer binaries from
# bin\x64\Release under ninja.lock (or takes a snapshot with -Bin), then, under stand.lock, copies
# them and the gamedata overlay into the rig, records their SHA-256 in the run folder and runs
# tools\qa\Run-WaterQa.ps1.
#
#   tools\qa\stand\Invoke-Stand.ps1 -Name vrs-v4-sunlight -Save qa_pedro -Tga
#   tools\qa\stand\Invoke-Stand.ps1 -Name core-g0-pedro-a -ExtraArgs '-always_active' -Tga `
#       -Bin <baseline>\bin -Overlay <baseline>\gamedata
#
# Runs land in <runs>\stand\qa\<Name> (tools\places.py). Every run re-copies the
# runtime DLLs, so a fallback test that renamed one in the rig is undone by the next run.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Name,
    [string]$Scenario = 'render_check',
    [string]$Save = 'qa_pedro',
    [string]$Weather = 'af3_bright_clear_4',
    # Ceiling for load + scenario; the run stops at the scenario's marker.
    [int]$Seconds = 150,
    [string]$ExtraArgs = '-always_active',
    # Console commands before the save loads; 'a;b' separates several.
    [string[]]$PreCommands = @(),
    [string]$Globals = '',
    # A binary snapshot to run instead of bin\x64\Release (no ninja.lock needed).
    [string]$Bin = '',
    # A gamedata overlay to run instead of the working tree's packaging overlay.
    [string]$Overlay = '',
    # The caller holds ninja.lock already (Invoke-StandPerf).
    [switch]$NinjaHeld,
    # The caller holds stand.lock already and keeps it until its own work on the rig engine is done
    # (a tool that attaches to the engine after the scenario, like the tree draw counter).
    [switch]$StandHeld,
    # Lossless parity shot: -ss_tga and qa_tga = true (render_check).
    [switch]$Tga,
    # Further module base names to deploy with the renderer, e.g. xrGame.
    [string[]]$ExtraModules = @(),
    # A mod the scenario comes with, a folder of tools\qa\water\modules: it lies on the rig for this run alone.
    [string]$Module = '',
    [switch]$ClearShaderCache,
    # Grab the window on the scenario's "[qa] SHOT <n>" lines into <run>\window (UI scenarios).
    [switch]$WindowShots,
    [string]$Out = (& "$PSScriptRoot\..\..\place.ps1" runs 'stand\qa'),
    [string]$Rig = (& "$PSScriptRoot\..\..\place.ps1" rig)
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'StandLocks.ps1')
# 'a;b' is two commands: pwsh -File from another shell hands a string[] over as one string.
$PreCommands = @($PreCommands | ForEach-Object { $_ -split ';' } | ForEach-Object Trim | Where-Object { $_ })
$repo = $script:StandRepo

$modules = @('xrEngine') + $ExtraModules
$runtime = @('dxcompiler.dll')
$overlayDir = if ($Overlay) { $Overlay } else { Join-Path $repo 'packaging\dead-air-x64\compatibility\gamedata' }

function Get-BinaryList([string]$dir) {
    $files = foreach ($m in $modules) { foreach ($ext in '.exe', '.pdb') { Join-Path $dir "$m$ext" } }
    # The program and every other engine module of the folder go with them: they share headers, and a rig
    # that mixes two builds may not start.
    $files += Join-Path $dir 'xrEngine.exe'
    $files += Get-ChildItem -LiteralPath $dir -Filter 'xr*.dll' -File | Where-Object { $_.BaseName -notin $modules } | ForEach-Object FullName
    $files += $runtime | ForEach-Object { Join-Path $dir $_ }
    $files | Where-Object { Test-Path -LiteralPath $_ }
}

# Stage: copy the binaries out of bin while no build can write them.
$staging = $null
if ($Bin) {
    $source = (Resolve-Path -LiteralPath $Bin).Path
} else {
    $staging = Join-Path $env:TEMP ('stand-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
    New-Item -ItemType Directory -Force -Path $staging | Out-Null
    $ninja = if ($NinjaHeld) { $null } else { Enter-Lock 'ninja' }
    try {
        Get-BinaryList (Join-Path $repo 'bin\x64\Release') | ForEach-Object { Copy-Item -LiteralPath $_ -Destination $staging -Force }
    } finally { Exit-Lock $ninja }
    $source = $staging
}

if ($Tga) {
    if ($ExtraArgs -notmatch '-ss_tga') { $ExtraArgs = "$ExtraArgs -ss_tga" }
    $Globals = "$Globals`nqa_tga = true"
    # The weather clock pin of the Gate-0 references (each save's ten minutes): the scenario would
    # otherwise take it from the level clock, which a slow load carries across a boundary.
    $pins = @{ qa_pedro = '17:10'; foliage = '9:30'; trees = '9:00'; fogqa = '9:50' }
    if ($pins.ContainsKey($Save) -and $Globals -notmatch 'qa_env_pin') { $Globals = "$Globals`nqa_env_pin = `"$($pins[$Save])`"" }
}

$stand = if ($StandHeld) { $null } else { Enter-Lock 'stand' }
try {
    # A rig engine still alive here belongs to the previous holder, which released the lock while it
    # was still shutting down: it gets 30 s to exit, then it is stopped (the stand is ours under the
    # lock), and the rig's log must be free before this run starts one.
    $rigEngines = { @(Get-CimInstance Win32_Process -Filter "Name='xrEngine.exe'" -ErrorAction SilentlyContinue |
        Where-Object { $_.ExecutablePath -like "$Rig\*" }) }
    $deadline = (Get-Date).AddSeconds(30)
    while ((& $rigEngines).Count -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 2 }
    foreach ($engine in & $rigEngines) {
        Write-Host "stopping leftover rig engine $($engine.ProcessId)"
        Stop-Process -Id $engine.ProcessId -Force -ErrorAction SilentlyContinue
        Wait-Process -Id $engine.ProcessId -Timeout 15 -ErrorAction SilentlyContinue
    }
    # The log and the program of a run that has just ended stay held for a moment.
    foreach ($held in "appdata\logs\$(& "$PSScriptRoot\..\..\place.ps1" log_name)", 'xrEngine.exe') {
        $held = Join-Path $Rig $held
        for ($i = 0; $i -lt 30 -and (Test-Path -LiteralPath $held); $i++) {
            try { [IO.File]::Open($held, 'Open', 'ReadWrite', 'None').Dispose(); break } catch { Start-Sleep -Seconds 2 }
        }
    }

    $hashes = foreach ($file in Get-BinaryList $source) {
        Copy-Item -LiteralPath $file -Destination $Rig -Force
        '{0}  {1}' -f (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash, (Split-Path $file -Leaf)
    }

    # The overlay: shaders, effects, all the configs, textures, the option pages.
    $rigData = Join-Path $Rig 'gamedata'
    Copy-Item (Join-Path $overlayDir 'shaders\*') (Join-Path $rigData 'shaders\') -Recurse -Force
    New-Item -ItemType Directory -Force -Path (Join-Path $rigData 'effects') | Out-Null
    Copy-Item (Join-Path $overlayDir 'effects\*') (Join-Path $rigData 'effects\') -Recurse -Force
    # The effects of the scenarios themselves.
    Copy-Item (Join-Path $repo 'tools\qa\water\effects\*') (Join-Path $rigData 'effects\') -Recurse -Force
    Copy-Item (Join-Path $overlayDir 'configs\*') (Join-Path $rigData 'configs\') -Recurse -Force
    # The clips of the hands.
    New-Item -ItemType Directory -Force -Path (Join-Path $rigData 'meshes') | Out-Null
    Copy-Item (Join-Path $overlayDir 'meshes\*') (Join-Path $rigData 'meshes\') -Recurse -Force
    # The sounds that are the overlay's own.
    New-Item -ItemType Directory -Force -Path (Join-Path $rigData 'sounds') | Out-Null
    Copy-Item (Join-Path $overlayDir 'sounds\*') (Join-Path $rigData 'sounds\') -Recurse -Force
    # The textures the ui configs name.
    Copy-Item (Join-Path $overlayDir 'textures\*') (Join-Path $rigData 'textures\') -Recurse -Force
    # A script that lies loose in the rig is kept as the overlay has it, and so is one of the engine's own names. The others stay in the archive, whose place among the
    # mods decides whether they are read.
    Get-ChildItem (Join-Path $overlayDir 'scripts') -File | Where-Object {
        (Test-Path -LiteralPath (Join-Path $rigData "scripts\$($_.Name)")) -or $_.Name -like 'ui_mm_opt*.script' -or $_.Name -like 'dead_air_x64_*.script' -or $_.Name -eq 'atmosfear_options.script'
    } | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $rigData 'scripts\') -Force }

    if ($Module) {
        New-Item -ItemType Directory -Force -Path (Join-Path $Rig 'modules') | Out-Null
        Copy-Item (Join-Path $repo "tools\qa\water\modules\$Module") (Join-Path $Rig 'modules\') -Recurse -Force
    }

    # The report of a crash of an earlier run is kept beside the runs: in the rig the game would ask about it over its menu.
    $reports = Get-ChildItem (Join-Path $Rig 'appdata\session_reports') -Filter '*.zip' -File -ErrorAction SilentlyContinue
    if ($reports) {
        $kept = New-Item -ItemType Directory -Force -Path (Join-Path $Out 'crash_reports')
        $reports | Move-Item -Destination $kept.FullName -Force
    }

    $dest = Join-Path $Out $Name
    $watch = $null
    if ($WindowShots) {
        $window = Join-Path $dest 'window'
        if (Test-Path -LiteralPath $window) { Remove-Item -LiteralPath $window -Recurse -Force }
        $watch = Start-Job -ScriptBlock { param($script, $o, $s, $r) & $script -Out $o -Seconds $s -Rig $r } `
            -ArgumentList (Join-Path $repo 'tools\qa\Watch-QaShots.ps1'), $window, ($Seconds + 150), $Rig
    }
    $started = Get-Date
    & (Join-Path $repo 'tools\qa\Run-WaterQa.ps1') -Name $Name -Scenario $Scenario -Save $Save -Weather $Weather `
        -Seconds $Seconds -KeepShaderCache:(-not $ClearShaderCache) -ExtraArgs $ExtraArgs -PreCommands $PreCommands `
        -Globals $Globals -Overlay $overlayDir -Out $Out -Rig $Rig

    if ($watch) {
        Wait-Job $watch -Timeout 90 | Out-Null
        Receive-Job $watch -ErrorAction SilentlyContinue | ForEach-Object { "  window: $_" }
        Remove-Job $watch -Force
    }
    @("run: $Name", "started: $(Get-Date $started -Format s)", "seconds: $([int]((Get-Date) - $started).TotalSeconds)",
        "scenario: $Scenario", "module: $Module", "save: $Save", "weather: $Weather", "args: $ExtraArgs",
        "pre: $($PreCommands -join ' | ')", "globals: $($Globals -replace "`n", ' ; ')",
        "bin: $(if ($Bin) { $Bin } else { 'bin\x64\Release (staged)' })", "overlay: $overlayDir", '') + $hashes |
        Set-Content -LiteralPath (Join-Path $dest 'run.txt') -Encoding UTF8
} finally {
    Remove-Item -LiteralPath (Join-Path $Rig 'gamedata\scripts\qa_water.script') -Force -ErrorAction SilentlyContinue
    if ($Module) { Remove-Item -LiteralPath (Join-Path $Rig "modules\$Module") -Recurse -Force -ErrorAction SilentlyContinue }
    Exit-Lock $stand
    if ($staging) { Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue }
}
