# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# The release's compiled shaders (r4_shaders.cpp, shader_pack_path): the QA rig runs every quality preset with each
# anti-aliasing mode on every renderer from an empty cache (tools\qa\water\shader_sweep.lua) and what it compiled is
# staged in artifacts\shader_pack; New-DeadAirCompatibilityArchive packs it as gamedata\shaders_cache_pack. The engine
# reads a file there where the player's own cache has none valid, so the first start after an update compiles only
# what the sweep did not reach. Bytecode does not depend on the GPU, but the DXIL and SPIR-V folders are named after
# the device's shader model, wave size and 16-bit support: the rig's card fills the NVIDIA ones. The pipeline
# journals of r5 and r6 come along.
#
# The Vulkan renderer's sweep compiles container v2 (docs/dead-air/vulkan-native/SHADERS.md) into the cache's r6_v2;
# the pack keeps the folder name of the first container's, r6_spirv, which the engine reads it from (da_dxc_pack_dir).
# A pack of the first container is converted without a sweep by tools\vulkan_native\pack_convert.
#
#   pwsh -File tools\package\build_shader_pack.ps1 [-Renderers r4,r5,r6] [-Save qa_meadow] [-Seconds 900]
[CmdletBinding()]
param(
    [string[]]$Renderers = @("r4", "r5", "r6"),
    [string]$Save = "qa_meadow",
    [string]$Rig = "D:\Games\Dead Air\_qa\lightdiag",
    [int]$Seconds = 900
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
$cache = Join-Path $Rig "appdata\shaders_cache_grizzly"
$pack = Join-Path $repo "artifacts\shader_pack"

# From an empty cache: a file the sweep did not write is not in the pack, and none of an older build's stays.
if (Test-Path -LiteralPath $cache) { Remove-Item -LiteralPath $cache -Recurse -Force }
foreach ($renderer in $Renderers) {
    Write-Host "== sweep on $renderer"
    # -no_shader_pack: the rig's database is the live install's, whose archive holds the last pack; read, it would
    # leave the cache (and so the new pack) nearly empty.
    & (Join-Path $repo "tools\qa\Run-WaterQa.ps1") -Name "shader-pack-$renderer" -Scenario shader_sweep -Save $Save `
        -Seconds $Seconds -KeepShaderCache -ExtraArgs "-$renderer -no_shader_pack" | Out-Null
    $log = Join-Path $Rig "appdata\logs\grizzly_admin.log"
    if (-not (Select-String -LiteralPath $log -Pattern "\[qa\] sweep DONE" -Quiet)) {
        throw "the sweep on $renderer did not finish (see $log)"
    }
}

# A sweep that took its shaders from somewhere else compiled few: the old pack stays.
$swept = @(Get-ChildItem -LiteralPath $cache -Recurse -File).Count
if ($swept -lt 500) { throw "the sweep left $swept files in ${cache}: the pack is kept as it was" }
# The swept renderers' folders are made anew; a renderer that was not swept keeps the files of its last sweep (a
# file whose source changed since is refused by its checksum and compiled by the player).
New-Item -ItemType Directory -Path $pack -Force | Out-Null
foreach ($renderer in $Renderers) {
    Get-ChildItem -LiteralPath $pack -Directory | Where-Object { $_.Name -eq $renderer -or $_.Name -like "${renderer}_*" } |
        Remove-Item -Recurse -Force
}
# The pipeline libraries are the driver's, not bytecode: they stay out. The journals (pipelines.journal, by content)
# go in: the first start's prewarm builds the pipelines the sweep met (d12_prewarm.cpp, vk_prewarm.cpp).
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
