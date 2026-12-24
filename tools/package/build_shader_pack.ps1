# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# The release's compiled shaders (r4_shaders.cpp, shader_pack_path): the QA rig runs every quality preset with each
# anti-aliasing mode from an empty cache (tools\qa\water\shader_sweep.lua) and what it compiled is staged in
# artifacts\shader_pack; New-DeadAirCompatibilityArchive packs it as gamedata\shaders_cache_pack. The engine reads a
# file there where the player's own cache has none valid, so the first start after an update compiles only what the
# sweep did not reach. SPIR-V does not depend on the GPU, but its folders are named after the device's shader model,
# wave size and 16-bit support: the rig's card fills the NVIDIA ones. The pipeline journal (r6\pipelines.journal)
# comes along.
#
# The sweep compiles container v2 (docs/dead-air/vulkan-native/SHADERS.md) into the cache's r6_v2; the pack keeps the
# first container's folder name, r6_spirv, which the engine reads it from (da_dxc_pack_dir).
#
#   pwsh -File tools\package\build_shader_pack.ps1 [-Save qa_meadow] [-Seconds 900]
[CmdletBinding()]
param(
    [string]$Save = "qa_meadow",
    [string]$Rig = (& "$PSScriptRoot\..\place.ps1" rig),
    [int]$Seconds = 900
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
$cache = Join-Path $Rig "appdata\shaders_cache_grizzly"
$pack = Join-Path $repo "artifacts\shader_pack"

# From an empty cache: a file the sweep did not write is not in the pack, and none of an older build's stays.
if (Test-Path -LiteralPath $cache) { Remove-Item -LiteralPath $cache -Recurse -Force }
Write-Host "== sweep"
# -no_shader_pack: the rig's database is the live install's, whose archive holds the last pack; read, it would leave
# the cache (and so the new pack) nearly empty.
& (Join-Path $repo "tools\qa\Run-WaterQa.ps1") -Name "shader-pack" -Scenario shader_sweep -Save $Save `
    -Seconds $Seconds -KeepShaderCache -ExtraArgs "-no_shader_pack" | Out-Null
$log = Join-Path $Rig 'appdata\logs' (& "$PSScriptRoot\..\place.ps1" log_name)
if (-not (Select-String -LiteralPath $log -Pattern "\[qa\] sweep DONE" -Quiet)) {
    throw "the sweep did not finish (see $log)"
}

# A sweep that took its shaders from somewhere else compiled few: the old pack stays.
$swept = @(Get-ChildItem -LiteralPath $cache -Recurse -File).Count
if ($swept -lt 500) { throw "the sweep left $swept files in ${cache}: the pack is kept as it was" }
if (Test-Path -LiteralPath $pack) { Remove-Item -LiteralPath $pack -Recurse -Force }
New-Item -ItemType Directory -Path $pack -Force | Out-Null
# The pipeline cache is the driver's, not bytecode: it stays out. The journal (pipelines.journal, by content) goes in:
# the first start's prewarm builds the pipelines the sweep met (vk_prewarm.cpp).
Get-ChildItem -LiteralPath $cache -Directory | Copy-Item -Destination $pack -Recurse
Get-ChildItem -LiteralPath $pack -Recurse -File -Include "pipelines.bin", "*.vkcache", "*.tmp" | Remove-Item -Force
$vulkan = Join-Path $pack "r6_v2"
if (Test-Path -LiteralPath $vulkan) { Rename-Item -LiteralPath $vulkan -NewName "r6_spirv" }
$files = Get-ChildItem -LiteralPath $pack -Recurse -File
$bytes = ($files | Measure-Object -Property Length -Sum).Sum
Write-Host ("shader pack: {0} files, {1:N1} MB in {2}" -f $files.Count, ($bytes / 1MB), $pack)
foreach ($dir in Get-ChildItem -LiteralPath $pack -Directory) {
    $n = @(Get-ChildItem -LiteralPath $dir.FullName -Recurse -File).Count
    Write-Host ("  {0}: {1} files" -f $dir.Name, $n)
}
