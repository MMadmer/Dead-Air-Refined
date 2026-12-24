# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# The release's compiled shaders for the packaging scripts. Dot-source this file, then call Invoke-GrizzlyShaders:
# build_shader_pack.ps1 makes the pack with it, the compatibility archive holds the pack to the shaders beside it.

# The pack lies in artifacts\shader_pack as it does in gamedata\shaders_cache_pack: r6\shaders.index, r6\modules and
# r6\pipelines.journal.
function Get-ShaderPack {
    param([Parameter(Mandatory)][string]$RepositoryRoot)
    return Join-Path $RepositoryRoot "artifacts\shader_pack"
}

# The renderer's shader folders as the game lays them over each other: the original archives', then this repository's.
function Get-ShaderFolders {
    param([Parameter(Mandatory)][string]$RepositoryRoot)
    $unpacked = & "$PSScriptRoot\..\place.ps1" unpacked
    $folders = "configs\shaders\r3", "xtra\shaders\r3", "r3" | ForEach-Object { Join-Path $unpacked $_ } |
        Where-Object { Test-Path -LiteralPath $_ -PathType Container }
    if (-not $folders) {
        throw "The original game's shaders are not under ${unpacked}: unpack its archives there first."
    }
    return @($folders) + (Join-Path $RepositoryRoot "packaging\dead-air-x64\compatibility\gamedata\shaders\r3")
}

# "pack" compiles the pack, "check" says whether the present one was made of these shaders. What the tool says goes to the
# host; the result is its exit code.
function Invoke-GrizzlyShaders {
    param(
        [Parameter(Mandatory)][ValidateSet("pack", "check")][string]$Mode,
        [Parameter(Mandatory)][string]$RepositoryRoot
    )
    $tool = Join-Path $RepositoryRoot "bin\x64\Release\GrizzlyShaders.exe"
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
        throw "GrizzlyShaders.exe was not found: $tool. Build the x64 Release tools first."
    }
    $folders = Get-ShaderFolders -RepositoryRoot $RepositoryRoot
    & $tool $Mode (Join-Path (Get-ShaderPack -RepositoryRoot $RepositoryRoot) "r6") @folders | Out-Host
    return $LASTEXITCODE
}
