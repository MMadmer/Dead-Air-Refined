# Makes the profile the Release program is laid out by (src/xr_3da/CMakeLists.txt): links the program with counters in it,
# plays the training scenario with it on the hidden desktop of the QA rig and merges what the counters say into
# build\profile\xrEngine.pgd. The next Release build links with it; a tree without a profile builds all the same.
#
# The profile stays right while the code changes: a function changed since is optimised without one. It is made anew before
# a release. Takes about ten minutes. What the repository holds of it is its hash, in profile.txt: commit it with the release.
[CmdletBinding()]
param(
    # Saves of the rig, one run each.
    [string[]]$Saves = @('qa_qs4', 'qa_pedro'),
    [int]$Seconds = 600,
    [string]$Rig = (& "$PSScriptRoot\..\place.ps1" rig),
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
$toolset = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'toolset.txt') -TotalCount 1).Trim()
$msvc = & $vswhere -latest -products * -find "VC\Tools\MSVC\$toolset*\bin\Hostx64\x64\pgomgr.exe" | Sort-Object | Select-Object -Last 1
$tools = Split-Path $msvc

$runtime = Join-Path $Rig 'pgort140.dll'
Copy-Item -LiteralPath (Join-Path $tools 'pgort140.dll') -Destination $runtime -Force
Get-ChildItem -LiteralPath $Rig, $counted -Filter '*.pgc' | Remove-Item -Force
$merged = Join-Path $counted 'xrEngine.pgd'
try {
    foreach ($save in $Saves) {
        & (Join-Path $root 'tools\qa\stand\Invoke-Stand.ps1') -Name "training-$save" -Scenario profile_training -Save $save `
            -Seconds $Seconds -Bin $counted -ExtraArgs '-always_active -prefetch' -PreCommands 'rs_always_active on;rs_v_sync off'
        # The counters are written as the process ends: they go to the program's folder before the next run.
        $count = $null
        for ($wait = 0; $wait -lt 20 -and -not $count; $wait++) {
            $count = Get-ChildItem -LiteralPath $Rig -Filter 'xrEngine!*.pgc' | Select-Object -First 1
            if (-not $count) { Start-Sleep -Seconds 1 }
        }
        if (-not $count) { throw "The run of $save left no counters: it did not end by itself, see its log." }
        Move-Item -LiteralPath $count.FullName -Destination (Join-Path $counted "$save.pgc") -Force
    }

    & (Join-Path $tools 'pgomgr.exe') /clear $merged
    foreach ($save in $Saves) {
        & (Join-Path $tools 'pgomgr.exe') /merge (Join-Path $counted "$save.pgc") $merged
        if ($LASTEXITCODE -ne 0) { throw "pgomgr refused the counters of $save." }
    }
    $summary = & (Join-Path $tools 'pgomgr.exe') /summary $merged
    $summary | Select-Object -First 40
    New-Item -ItemType Directory -Force -Path (Split-Path $profile) | Out-Null
    Copy-Item -LiteralPath $merged -Destination $profile -Force
    $named = Join-Path $PSScriptRoot 'profile.txt'
    $lines = @(Get-Content -LiteralPath $named | Where-Object { $_.StartsWith('#') }) + @(
        "sha256 = $((Get-FileHash -LiteralPath $profile -Algorithm SHA256).Hash.ToLowerInvariant())"
        "made = $(Get-Date -Format 'yyyy-MM-dd')")
    Set-Content -LiteralPath $named -Value $lines -Encoding ascii
} finally {
    Remove-Item -LiteralPath $runtime -Force -ErrorAction SilentlyContinue
}
