# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# The release's compiled shaders and its journal of pipelines, staged in artifacts\shader_pack;
# New-DeadAirCompatibilityArchive packs them as gamedata\shaders_cache_pack.
#
# The shaders are compiled without the game: GrizzlyShaders takes every permutation of the list of options
# (src\Layers\Vulkan\Shader\gvk_shader_options.inl) for every kind of graphics card. Then the QA rig runs every quality
# preset with each anti-aliasing mode over that pack from an empty cache (tools\qa\water\shader_sweep.lua): the pipelines
# it met are the journal, from which the first start builds them ahead (vk_prewarm.cpp), and a shader the game had to
# compile in spite of the pack is a permutation the list does not declare.
#
#   pwsh -File tools\package\build_shader_pack.ps1 [-Save qa_meadow] [-Seconds 900]
#   pwsh -File tools\package\build_shader_pack.ps1 -NoSweep    # the shaders alone; the last journal stays
[CmdletBinding()]
param(
    [string]$Save = "qa_meadow",
    [string]$Rig = (& "$PSScriptRoot\..\place.ps1" rig),
    [int]$Seconds = 900,
    [switch]$NoSweep
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "dead_air_x64_shaders.ps1")
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
$pack = Get-ShaderPack -RepositoryRoot $repo
$journal = Join-Path $pack "r6\pipelines.journal"

# Only r6 is a pack's: what another layout left would go into the archive.
if (Test-Path -LiteralPath $pack) {
    Get-ChildItem -LiteralPath $pack | Where-Object Name -ne "r6" | Remove-Item -Recurse -Force
}
Write-Host "== shaders"
if ((Invoke-GrizzlyShaders -Mode pack -RepositoryRoot $repo) -ne 0) { throw "the shader pack was not built" }
if ($NoSweep) { return }

Write-Host "== sweep"
$cache = Join-Path $Rig "appdata\shaders_cache_grizzly"
$staged = Join-Path $Rig "gamedata\shaders_cache_pack"
foreach ($old in $cache, $staged) {
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
}
# Beside the game's files the pack stands before the one of the rig's archives, which are the live install's. A file
# that is no journal takes the place of the last ones: the game would merge them into the one of this sweep.
Copy-Item -LiteralPath $pack -Destination $staged -Recurse
Set-Content -LiteralPath (Join-Path $staged "r6\pipelines.journal") -Value "none"
try {
    & (Join-Path $repo "tools\qa\Run-WaterQa.ps1") -Name "shader-pack" -Scenario shader_sweep -Save $Save `
        -Seconds $Seconds -KeepShaderCache | Out-Null
}
finally {
    Remove-Item -LiteralPath $staged -Recurse -Force
}
$log = Join-Path $Rig 'appdata\logs' (& "$PSScriptRoot\..\place.ps1" log_name)
if (-not (Select-String -LiteralPath $log -Pattern "\[qa\] sweep DONE" -Quiet)) {
    throw "the sweep did not finish (see $log)"
}
Copy-Item -LiteralPath (Join-Path $cache "r6\pipelines.journal") -Destination $journal -Force

# The player's cache holds what the pack did not have: <file>\<key>. The shaders the program carries in itself are no part
# of a pack.
$compiled = Join-Path $cache "r6_v3"
$own = "native", "imgui_vs.hlsl", "imgui_ps.hlsl"
$missed = if (Test-Path -LiteralPath $compiled) {
    Get-ChildItem -LiteralPath $compiled -Recurse -File |
        ForEach-Object { [IO.Path]::GetRelativePath($compiled, $_.DirectoryName) } |
        Where-Object { ($_ -split '\\')[0] -notin $own } | Group-Object | ForEach-Object { "$($_.Name) ($($_.Count))" }
}
if ($missed) {
    throw ("the game compiled shaders the pack does not hold, so gvk_shader_options.inl does not declare what they are " +
        "compiled with: " + ($missed -join ", "))
}
Write-Host ("shader pack: {0}, the journal {1:N0} KB" -f $pack, ((Get-Item -LiteralPath $journal).Length / 1KB))
