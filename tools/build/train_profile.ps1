# Makes the profile the Release program is laid out by (src/xr_3da/CMakeLists.txt): links the program with counters in it,
# plays the training scenario with it on the hidden desktop of the QA rig and merges what the counters say into
# build\profile\xrEngine.pgd. The next Release build links with it; a tree without a profile builds all the same.
#
# The profile stays right while the code changes: a function changed since is optimised without one. It is made anew before
# a release. Takes about ten minutes.
[CmdletBinding()]
param(
    # Saves of the rig, one run each.
    [string[]]$Saves = @('qa_qs4', 'qa_pedro'),
    [int]$Seconds = 600,
    [string]$Rig = 'D:\Games\Dead Air\_qa\lightdiag',
    # The counted program is there already: only play and merge.
    [switch]$NoBuild
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$counted = Join-Path $root 'build\ninja-x64\counted\Release'
$profile = Join-Path $root 'build\profile\xrEngine.pgd'

if (-not $NoBuild) {
    & (Join-Path $PSScriptRoot 'build_x64.ps1') -Configuration Release -Target xr_3da_counted
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msvc = & $vswhere -latest -products * -find 'VC\Tools\MSVC\*\bin\Hostx64\x64\pgomgr.exe' | Sort-Object | Select-Object -Last 1
$tools = Split-Path $msvc

$runtime = Join-Path $Rig 'pgort140.dll'
Copy-Item -LiteralPath (Join-Path $tools 'pgort140.dll') -Destination $runtime -Force
Get-ChildItem -LiteralPath $Rig -Filter 'xrEngine!*.pgc' | Remove-Item -Force
try {
    foreach ($save in $Saves) {
        & (Join-Path $root 'tools\qa\stand\Invoke-Stand.ps1') -Name "training-$save" -Scenario profile_training -Save $save `
            -Seconds $Seconds -Bin $counted -ExtraArgs '-always_active -prefetch' -PreCommands 'rs_always_active on;rs_v_sync off'
    }
    $counts = @(Get-ChildItem -LiteralPath $Rig -Filter 'xrEngine!*.pgc')
    if ($counts.Count -lt $Saves.Count) {
        throw "$($Saves.Count) runs left $($counts.Count) sets of counters: a run did not end by itself, see its log."
    }

    $merged = Join-Path $counted 'xrEngine.pgd'
    & (Join-Path $tools 'pgomgr.exe') /clear $merged
    foreach ($count in $counts) {
        & (Join-Path $tools 'pgomgr.exe') /merge $count.FullName $merged
        if ($LASTEXITCODE -ne 0) { throw "pgomgr refused $($count.Name)." }
    }
    & (Join-Path $tools 'pgomgr.exe') /summary $merged | Select-Object -First 40
    New-Item -ItemType Directory -Force -Path (Split-Path $profile) | Out-Null
    Copy-Item -LiteralPath $merged -Destination $profile -Force
} finally {
    Remove-Item -LiteralPath $runtime -Force -ErrorAction SilentlyContinue
    Get-ChildItem -LiteralPath $Rig -Filter 'xrEngine!*.pgc' | Remove-Item -Force
}
