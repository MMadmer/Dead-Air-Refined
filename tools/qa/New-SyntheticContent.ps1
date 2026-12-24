# A small synthetic content set for the content-flow and installer tests: a real build by the
# shipping bundle builder (not layout mode), so the manifest, the names and the bundles are
# exactly what a release produces - only smaller (about 24 MB over four bundles). Prints the
# asset root and the manifest path.
[CmdletBinding()]
param(
    [string]$WorkRoot = (Join-Path $env:TEMP "dar-synth-content"),
    [string]$RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path,
    [int]$FilesPerDir = 6,
    [int]$FileKB = 700
)
$ErrorActionPreference = "Stop"
$source = Join-Path $WorkRoot "source\gamedata"
$cache = Join-Path $WorkRoot "cache"
$groups = Join-Path $WorkRoot "groups.ltx"
if (Test-Path -LiteralPath $WorkRoot) { Remove-Item -LiteralPath $WorkRoot -Recurse -Force }
New-Item -ItemType Directory -Force -Path $source, $cache | Out-Null
@"
[groups]
textures        = textures
meshes          = meshes
sounds          = sounds
anims           = anims
[shard]
target_mb       = 250
max_mb          = 1536
[assign]
"@ | Set-Content -LiteralPath $groups -Encoding utf8

# A fixed seed: the same set every time, so a bundle name in a failure report means something.
$random = [Random]::new(20260905)
$buffer = New-Object byte[] ($FileKB * 1KB)
foreach ($dir in @("textures\synth_a", "textures\synth_b", "meshes\synth", "sounds\synth", "anims\synth")) {
    $path = Join-Path $source $dir
    New-Item -ItemType Directory -Force -Path $path | Out-Null
    for ($i = 0; $i -lt $FilesPerDir; $i++) {
        $random.NextBytes($buffer)
        # Every second one as text, which packs to three quarters: a pack has something to save.
        $data = $i % 2 ? [Text.Encoding]::ASCII.GetBytes([Convert]::ToBase64String($buffer)) : $buffer
        [IO.File]::WriteAllBytes((Join-Path $path ("asset{0:D2}.dds" -f $i)), $data)
    }
}

$builder = Join-Path $RepositoryRoot "tools\package\dead_air_x64_content_bundles.ps1"
$manifest = Join-Path $WorkRoot "content-manifest.txt"
& $builder -SourceRoot $source -BundleCache $cache -OutputManifest $manifest `
    -PortVersion "9.9.9" -ReleaseTag "content-9.9.9" -GroupsFile $groups `
    -WorkRoot (Join-Path $WorkRoot "work") | Out-Host

# And a small game for an installation into an empty folder, listed the way the real one is.
$game = Join-Path $WorkRoot "game"
$gameFiles = Join-Path $WorkRoot "game-files.txt"
New-Item -ItemType Directory -Force -Path (Join-Path $game "database") | Out-Null
$rows = foreach ($file in @("database/configs.xdb0", 300), @("database/levels.xdb0", 2500), @("fsgame.ltx", 2)) {
    $data = New-Object byte[] ($file[1] * 1KB)
    $random.NextBytes($data)
    [IO.File]::WriteAllBytes((Join-Path $game $file[0]), $data)
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data)).ToLowerInvariant() + "`t$($data.Length)`t$($file[0])"
}
$text = "schema=dead-air-refined.game/1`ngame=0.98b`nrelease=game-9.9.9`n[files]`n" + ($rows -join "`n") + "`n"
[IO.File]::WriteAllText($gameFiles, $text, [Text.UTF8Encoding]::new($false))
& python (Join-Path $RepositoryRoot "tools\package\game_files.py") --list $gameFiles pack $game $cache | Out-Host
if ($LASTEXITCODE -ne 0) { throw "The files of the synthetic game were not packed." }
"ASSET_ROOT=$cache"
"MANIFEST=$manifest"
Get-Content -LiteralPath $manifest | Select-Object -First 12
