# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt

# Builds the game's official modules - every Grizzly Editor project under addons\ - into
# <Out>\modules\<id>, the way the release installs them (docs/dead-air/MOD_UPDATES.md 4.1).
# -List adds each built module's content digest to the official list (remote\official.txt);
# publishing that list stays remote_config.py publish, the author's step.
param(
    [Parameter(Mandatory)]
    [string]$Out,
    [string]$Editor = "D:\Games\XFined-Editor\Bin\x64\Release\Grizzly-Cmd.exe",
    [switch]$List
)

$ErrorActionPreference = "Stop"
$repositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$addonsRoot = Join-Path $repositoryRoot "addons"

$projects = @(Get-ChildItem -LiteralPath $addonsRoot -Directory -ErrorAction SilentlyContinue |
    Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName "mod.ltx") -PathType Leaf } |
    Sort-Object Name)
if (-not $projects) {
    throw "No official module under $addonsRoot."
}
if (-not (Test-Path -LiteralPath $Editor -PathType Leaf)) {
    throw "The Grizzly Editor's command line was not found: $Editor. Build the editor or pass -Editor."
}

New-Item -ItemType Directory -Path $Out -Force | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
$built = [Collections.Generic.List[string]]::new()
foreach ($project in $projects) {
    $id = (Select-String -LiteralPath (Join-Path $project.FullName "mod.ltx") -Pattern '^\s*id\s*=\s*([^\s;]+)' |
        Select-Object -First 1).Matches.Groups[1].Value
    if (-not $id) {
        throw "$($project.FullName)\mod.ltx states no [module] id."
    }
    Write-Host "Building the official module $id"
    & $Editor -project $project.FullName run mod.build target=folder "path=$Out" clean=true
    if ($LASTEXITCODE -ne 0) {
        throw "The build of $id failed with exit code $LASTEXITCODE."
    }
    $moduleFolder = Join-Path $Out "modules\$id"
    if (-not (Test-Path -LiteralPath (Join-Path $moduleFolder "mod.ltx") -PathType Leaf)) {
        throw "The build of $id wrote no $moduleFolder\mod.ltx."
    }
    $built.Add($moduleFolder)
}

# A build stages under modules\.new and leaves the folder behind: what ships is the modules alone.
Get-ChildItem -LiteralPath (Join-Path $Out "modules") -Force |
    Where-Object { $_.Name.StartsWith(".") } |
    Remove-Item -Recurse -Force

if ($List) {
    foreach ($moduleFolder in $built) {
        & python (Join-Path $repositoryRoot "tools\remote\remote_config.py") official-add $moduleFolder
        if ($LASTEXITCODE -ne 0) {
            throw "The digest of $moduleFolder could not be listed."
        }
    }
}
Write-Host "Official modules built: $($built.Count) into $Out\modules"
