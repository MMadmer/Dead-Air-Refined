[CmdletBinding()]
param(
    [string]$ConverterPath = (& "$PSScriptRoot\..\place.ps1" converter),
    [switch]$CompatibilityArchiveOnly,
    [switch]$SkipArchive,
    # A folder with the Update.zip files of the releases before this one and the packs published
    # beside them. The pack of this release holds patches from the newest $PackBases of them and
    # names the patches the older packs hold, so any version finds its way here. Without it the
    # pack holds whole files alone: correct for a first release.
    [string]$PreviousReleases,
    [int]$PackBases = 3,
    # The content manifest for this release, produced by dead_air_x64_content_bundles.ps1. It
    # ships inside the Setup payload and is the trust root every later check measures against,
    # so there is no default: content is never optional. (Only a release needs it: the
    # compatibility archive alone is built before it is read.)
    [string]$ContentManifest,
    # The files of Dead Air itself (tools\package\game_files.py list).
    [string]$GameFiles = (Join-Path $PSScriptRoot "..\..\packaging\dead-air-x64\content\game-files.txt"),
    # Where the installer, the archives and the payload trees land. A QA build against a
    # synthetic content set points this elsewhere, so it can never overwrite the release
    # build of the same version. Such a build is no release: it needs no profile and leaves no record.
    [string]$ArtifactDirectory
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "dead_air_x64_compatibility_archive.ps1")

$repositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$productVersionHeader = Join-Path $repositoryRoot "src\xrCore\ProductVersion.h"
$productVersionSource = [IO.File]::ReadAllText($productVersionHeader)
$productVersionMatch = [regex]::Match(
    $productVersionSource,
    '(?m)^#define\s+DAR_VERSION_STRING\s+"(?<version>\d+\.\d+\.\d+)"\s*$'
)
if (-not $productVersionMatch.Success) {
    throw "DAR_VERSION_STRING was not found in $productVersionHeader."
}
$PortVersion = $productVersionMatch.Groups['version'].Value

$artifactRoot = if ($ArtifactDirectory) { [IO.Path]::GetFullPath($ArtifactDirectory) }
    else { Join-Path $repositoryRoot "artifacts" }
$packageName = "Dead-Air-Refined-$PortVersion"
$outputRoot = Join-Path $artifactRoot "$packageName-installer-files"
$payloadRoot = Join-Path $artifactRoot "$packageName-update-files"
$officialModulesRoot = Join-Path $artifactRoot "$packageName-official-modules"
# The complete payload: the manual install and the fallback every installation can always take.
# The name is the one every client since 1.0 looks for - renaming it would hide every later
# release from the installations already in the field. The pack beside it holds the same files
# compressed for the in-game update (docs/dead-air/AUTO_UPDATE.md, "The update pack").
$archivePath = Join-Path $artifactRoot "$packageName-Update.zip"
$packPath = Join-Path $artifactRoot "$packageName-Update.pack"
$runtimeRoot = Join-Path $repositoryRoot "bin\x64\Release"
$installerSource = Join-Path $repositoryRoot "packaging\dead-air-x64\installer\DeadAir-x64.iss"
$runtimeManifestPath = Join-Path $repositoryRoot "packaging\dead-air-x64\installer\runtime-files.txt"
$releaseTool = Join-Path $PSScriptRoot "release.py"
$workRoot = Join-Path $repositoryRoot "build\installer"
# The programs of an installation that run without the game's files (packaging\dead-air-x64\installer\CMakeLists.txt).
$launcher = Join-Path $runtimeRoot "Uninstall Dead Air Refined.exe"
$updater = Join-Path $runtimeRoot "DeadAirUpdater.exe"
$contentFetcher = Join-Path $workRoot "DeadAirContent.exe"
$listsRoot = Join-Path $workRoot "lists"
# The wizard's liveness probe must open the very mutex the fetcher creates. The name lives in
# one place - ContentPaths.h - and is read from there, never retyped: the Setup first published
# for 1.4.0 carried a hand-copied spelling that did not match and reported every real download
# as interrupted ten seconds in.
$contentPathsHeader = Join-Path $repositoryRoot "src\xrContentSync\ContentPaths.h"
$contentMutexMatch = [regex]::Match([IO.File]::ReadAllText($contentPathsHeader),
    '(?m)FetchMutexName\[\]\s*=\s*L"(?<name>(?:[^"\\]|\\.)+)"')
if (-not $contentMutexMatch.Success) {
    throw "FetchMutexName was not found in $contentPathsHeader."
}
$contentMutexName = $contentMutexMatch.Groups['name'].Value -replace '\\\\', '\'
$maintenanceOutputRoot = Join-Path $workRoot "maintenance"
$maintenanceOutput = Join-Path $maintenanceOutputRoot "Dead-Air-Refined-Maintenance.exe"
$compatibilityArchive = Join-Path $workRoot "xtra_dead_air_x64.xdb0"
$innoRoot = Join-Path $repositoryRoot "tools\third_party\inno-setup"
$innoCompilerRoot = Join-Path $innoRoot "compiler"
$innoCompiler = Join-Path $innoCompilerRoot "ISCC.exe"
$innoBootstrap = Join-Path $innoRoot "innosetup-7.0.2-x64.exe"
$innoBootstrapUrl =
    "https://github.com/jrsoftware/issrc/releases/download/is-7_0_2/innosetup-7.0.2-x64.exe"
$innoBootstrapSha256 = "5AD54CA3DEF786F8F4212552E54CC6D8D61329E2D24A1CFEE0571D42C2684FF1"
function Assert-PathInside {
    param(
        [Parameter(Mandatory)]
        [string]$Parent,
        [Parameter(Mandatory)]
        [string]$Child
    )

    $resolvedParent = [IO.Path]::GetFullPath($Parent).TrimEnd("\") + "\"
    $resolvedChild = [IO.Path]::GetFullPath($Child)
    if (-not $resolvedChild.StartsWith($resolvedParent, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to modify a path outside $resolvedParent : $resolvedChild"
    }
}

function Initialize-InnoSetupCompiler {
    if (Test-Path -LiteralPath $innoCompiler) {
        return
    }

    New-Item -ItemType Directory -Path $innoRoot -Force | Out-Null
    if (-not (Test-Path -LiteralPath $innoBootstrap)) {
        Invoke-WebRequest -Uri $innoBootstrapUrl -OutFile $innoBootstrap
    }

    $bootstrapHash = (Get-FileHash -LiteralPath $innoBootstrap -Algorithm SHA256).Hash
    if ($bootstrapHash -ne $innoBootstrapSha256) {
        throw "The Inno Setup bootstrap hash does not match the pinned official release."
    }

    $signature = Get-AuthenticodeSignature -LiteralPath $innoBootstrap
    if ($signature.Status -ne "Valid" -or $signature.SignerCertificate.Subject -notmatch "Pyrsys B\.V\.") {
        throw "The Inno Setup bootstrap does not have the expected valid Authenticode signature."
    }

    $arguments =
        '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CURRENTUSER /DIR="' +
        $innoCompilerRoot +
        '"'
    $process = Start-Process -FilePath $innoBootstrap -ArgumentList $arguments -WindowStyle Hidden -PassThru -Wait
    if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $innoCompiler)) {
        throw "Inno Setup installation failed with exit code $($process.ExitCode)."
    }
}

function Invoke-ReleaseTool {
    & python $releaseTool @args | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "tools\package\release.py $($args[0]) failed."
    }
}

# The official modules (docs/dead-air/MOD_UPDATES.md 4.1): built from addons\ by the Grizzly Editor,
# each build's content digest added to remote\official.txt - the list `remote_config.py publish`
# signs and publishes with the release. Their files are managed files of the installation, so a
# file a later version of a module drops is deleted by Setup and by the updater alike.
function Build-OfficialModules {
    New-Item -ItemType Directory -Path $artifactRoot -Force | Out-Null
    Assert-PathInside -Parent $artifactRoot -Child $officialModulesRoot
    if (Test-Path -LiteralPath $officialModulesRoot) {
        Remove-Item -LiteralPath $officialModulesRoot -Recurse -Force
    }
    & (Join-Path $PSScriptRoot "build_official_modules.ps1") -Out $officialModulesRoot -List
}

# What Setup keeps in order: the files of the runtime and of the official modules. (Inno Setup extracts a file it does not
# install under its own name, which the script asks for.)
function New-FileLists {
    if (Test-Path -LiteralPath $listsRoot) {
        Remove-Item -LiteralPath $listsRoot -Recurse -Force
    }
    New-Item -ItemType Directory -Path $listsRoot -Force | Out-Null
    $modules = Join-Path $officialModulesRoot "modules"
    [string[]]$files = Get-ChildItem -LiteralPath $modules -Recurse -File |
        ForEach-Object { "modules\" + $_.FullName.Substring($modules.Length + 1) }
    [Array]::Sort($files, [StringComparer]::Ordinal)
    [IO.File]::WriteAllLines((Join-Path $listsRoot "official-files.txt"), $files)
    Copy-Item -LiteralPath $runtimeManifestPath -Destination $listsRoot
    Invoke-ReleaseTool stamp (Join-Path $listsRoot "official-files.txt") (Join-Path $listsRoot "runtime-files.txt")
}

function Build-MaintenanceInstaller {
    if (Test-Path -LiteralPath $maintenanceOutputRoot) {
        Remove-Item -LiteralPath $maintenanceOutputRoot -Recurse -Force
    }
    New-Item -ItemType Directory -Path $maintenanceOutputRoot -Force | Out-Null
    $arguments = @(
        "/DRepoRoot=$repositoryRoot",
        "/DPortVersion=$PortVersion",
        "/DOutputDirectory=$maintenanceOutputRoot",
        "/DListsRoot=$listsRoot",
        "/DMaintenanceOnly=1",
        $installerSource
    )
    & $innoCompiler @arguments
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $maintenanceOutput -PathType Leaf)) {
        throw "The maintenance installer build failed."
    }
}

# The files of the installation, once: Setup, the manual archive and the update pack are made from this folder.
function New-Payload {
    Assert-PathInside -Parent $artifactRoot -Child $payloadRoot
    if (Test-Path -LiteralPath $payloadRoot) {
        Remove-Item -LiteralPath $payloadRoot -Recurse -Force
    }
    foreach ($folder in "database", ".dead-air-x64", "appdata\savedgames") {
        New-Item -ItemType Directory -Path (Join-Path $payloadRoot $folder) -Force | Out-Null
    }

    foreach ($file in $manifestFiles) {
        Copy-Item -LiteralPath (Join-Path $runtimeRoot $file) -Destination $payloadRoot
    }
    Copy-Item -LiteralPath $launcher, $updater -Destination $payloadRoot
    Copy-Item -LiteralPath $compatibilityArchive -Destination (Join-Path $payloadRoot "database\xtra_dead_air_x64.xdb0")
    Copy-Item -LiteralPath $maintenanceOutput -Destination (Join-Path $payloadRoot ".dead-air-x64\Dead-Air-Refined-Maintenance.exe")
    Copy-Item -LiteralPath $runtimeManifestPath -Destination (Join-Path $payloadRoot ".dead-air-x64\runtime-files.txt")
    # The trust root travels with the payload. Without it a manual extraction produces an
    # installation that cannot say what content it should have, comes up in recovery, and cannot
    # even repair itself - the repair needs a manifest to repair against.
    Copy-Item -LiteralPath $contentManifestStaged -Destination (Join-Path $payloadRoot ".dead-air-x64\content-manifest.txt")
    # The official modules travel as files of the game: the update's manifest names every one of
    # them, so a file a new version of a module dropped goes with the update.
    Copy-Item -LiteralPath (Join-Path $officialModulesRoot "modules") -Destination (Join-Path $payloadRoot "modules") -Recurse
    Invoke-ReleaseTool payload $payloadRoot
}

function New-UpdateArchive {
    if ($SkipArchive) {
        return
    }
    Assert-PathInside -Parent $artifactRoot -Child $archivePath
    Invoke-ReleaseTool zip $payloadRoot $archivePath
}

function New-UpdatePack {
    if ($SkipArchive) {
        return
    }
    $older = @()
    if ($PreviousReleases) {
        $older = @(Get-ChildItem -LiteralPath $PreviousReleases -File |
            Where-Object { $_.Name -match '^Dead-Air-Refined-(\d+\.\d+\.\d+)-Update\.zip$' -and [version]$Matches[1] -lt [version]$PortVersion } |
            Sort-Object { [version]($_.Name -replace '^Dead-Air-Refined-|-Update\.zip$') } -Descending)
        if (-not $older) {
            throw "PreviousReleases holds no Update.zip older than ${PortVersion}: $PreviousReleases"
        }
    }
    $arguments = @((Join-Path $PSScriptRoot "update_pack.py"), "--tool", (Join-Path $runtimeRoot "GrizzlyDelta.exe"),
        "engine", "--archive", $archivePath, "--out", $packPath)
    foreach ($archive in $older | Select-Object -First $PackBases) {
        $arguments += "--base", $archive.FullName
    }
    foreach ($archive in $older) {
        $pack = [IO.Path]::ChangeExtension($archive.FullName, ".pack")
        if (Test-Path -LiteralPath $pack) {
            $arguments += "--older-pack", $pack
        }
    }
    & python @arguments | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "The update pack was not built."
    }
}

function Build-CompatibilityArchive {
    $arguments = @{
        RepositoryRoot = $repositoryRoot
        ConverterPath = $ConverterPath
        WorkRoot = $workRoot
        Release = -not $CompatibilityArchiveOnly -and -not $ArtifactDirectory
    }
    New-DeadAirCompatibilityArchive @arguments
}

if ($CompatibilityArchiveOnly) {
    Build-CompatibilityArchive
    Get-Item -LiteralPath $compatibilityArchive
    return
}

$ownPrograms = "xrEngine.exe", "xrVoxel.dll", "DeadAirUpdater.exe", "Uninstall Dead Air Refined.exe" |
    ForEach-Object { Join-Path $runtimeRoot $_ }
foreach ($program in $ownPrograms) {
    if (-not (Test-Path -LiteralPath $program -PathType Leaf)) {
        throw "There is no ${program}: run tools\build\build_x64.ps1 -Clean first."
    }
}

$manifestFiles = Get-Content -LiteralPath $runtimeManifestPath |
    ForEach-Object Trim |
    Where-Object { $_ }
# (The build's own tools and the tests land in the same folder: what is held to the list are the game and its libraries.)
$actualRuntimeFiles = Get-ChildItem -LiteralPath $runtimeRoot -File |
    Where-Object { $_.Extension -eq ".dll" -or $_.Name -in "xrEngine.exe", "ThirdPartyLicenses.txt" } |
    ForEach-Object Name
$manifestDifference = Compare-Object $manifestFiles $actualRuntimeFiles
if ($manifestDifference) {
    throw "runtime-files.txt does not match the x64 Release output:`n$($manifestDifference | Out-String)"
}

Invoke-ReleaseTool programs $updater $launcher
if (-not $ArtifactDirectory) {
    Invoke-ReleaseTool profile
}

# The content manifest is the trust root: it ships inside every payload and everything afterwards
# measures the installation against it. No default and no fallback - a build that cannot find it
# must fail here rather than produce a release that installs no content.
if (-not $ContentManifest) {
    throw "ContentManifest is required for a release build (dead_air_x64_content_bundles.ps1 produces it)."
}
if (-not (Test-Path -LiteralPath $ContentManifest -PathType Leaf)) {
    throw "The content manifest was not found: $ContentManifest. Build the content bundles first."
}
$contentManifestStaged = Join-Path $workRoot "content-manifest.txt"
New-Item -ItemType Directory -Path $workRoot -Force | Out-Null
Copy-Item -LiteralPath $ContentManifest -Destination $contentManifestStaged -Force

# Sized from the manifest itself so it cannot go stale: the sum of every declared bundle, plus a
# tenth for the filesystem's own overhead. Bundles are committed by rename within one volume, so
# the peak is one copy rather than two.
$contentBytes = 0
$inBundles = $false
foreach ($line in [IO.File]::ReadAllLines($contentManifestStaged)) {
    if ($line -eq "[bundles]") { $inBundles = $true; continue }
    if ($line -like "[[]*[]]") { $inBundles = $false; continue }
    if (-not $inBundles -or -not $line.Trim()) { continue }
    $fields = $line -split "`t"
    if ($fields.Count -ge 2) { $contentBytes += [int64]$fields[1] }
}
if ($contentBytes -le 0) {
    throw "The content manifest declares no bundles: $ContentManifest"
}
$contentBytes = [int64]($contentBytes * 1.1)

# The files of the game itself, which an installation into an empty folder downloads as well.
$gameFilesStaged = Join-Path $workRoot "game-files.txt"
Copy-Item -LiteralPath $GameFiles -Destination $gameFilesStaged -Force
$gameBytes = [int64]0
foreach ($line in [IO.File]::ReadAllLines($gameFilesStaged)) {
    $fields = $line -split "`t"
    if ($fields.Count -eq 3) { $gameBytes += [int64]$fields[1] }
}
if ($gameBytes -le 0) {
    throw "The list of the game's files names none: $GameFiles"
}
$gameBytes = [int64]($gameBytes * 1.02)

# The installer's fetcher of the content is the updater - the mode comes from the command line -, under the name it is
# extracted by.
Copy-Item -LiteralPath $updater -Destination $contentFetcher -Force
Invoke-ReleaseTool stamp $contentFetcher $contentManifestStaged $gameFilesStaged

Initialize-InnoSetupCompiler
Build-CompatibilityArchive
Build-OfficialModules
New-FileLists
Build-MaintenanceInstaller
New-Payload

Assert-PathInside -Parent $artifactRoot -Child $outputRoot
Assert-PathInside -Parent $artifactRoot -Child $archivePath
if (Test-Path -LiteralPath $outputRoot) {
    Remove-Item -LiteralPath $outputRoot -Recurse -Force
}
if (Test-Path -LiteralPath $archivePath) {
    Remove-Item -LiteralPath $archivePath -Force
}
New-Item -ItemType Directory -Path $outputRoot -Force | Out-Null

$compilerArguments = @(
    "/DRepoRoot=$repositoryRoot",
    "/DPortVersion=$PortVersion",
    "/DOutputDirectory=$outputRoot",
    "/DListsRoot=$listsRoot",
    "/DPayloadRoot=$payloadRoot",
    "/DContentBytes=$contentBytes",
    "/DContentManifestPath=$contentManifestStaged",
    "/DGameBytes=$gameBytes",
    "/DGameFilesPath=$gameFilesStaged",
    "/DContentFetcherPath=$contentFetcher",
    "/DContentMutexName=$contentMutexName",
    $installerSource
)
& $innoCompiler @compilerArguments
if ($LASTEXITCODE -ne 0) {
    throw "Inno Setup compilation failed with exit code $LASTEXITCODE."
}

Copy-Item -LiteralPath (Join-Path $repositoryRoot "packaging\dead-air-x64\README_RU.md") -Destination $outputRoot
New-UpdateArchive
New-UpdatePack

# Published alongside the installers under the name the update client looks for. It is the one
# release asset a client fetches before deciding anything, so it cannot live only inside a
# payload the client has not downloaded yet.
Copy-Item -LiteralPath $contentManifestStaged `
    -Destination (Join-Path $outputRoot "$packageName-content-manifest.txt") -Force

$assets = @(Get-ChildItem -LiteralPath $outputRoot -File)
if (-not $SkipArchive) {
    $assets += Get-Item -LiteralPath $archivePath, $packPath
}
# What the release was made from, and the symbols its crash reports are read with. Neither is published.
if (-not $ArtifactDirectory) {
    Invoke-ReleaseTool symbols @ownPrograms
    Invoke-ReleaseTool record (Join-Path $artifactRoot "$packageName-release.json") @($assets.FullName) --payload $payloadRoot
}

$checksums = $assets |
    Sort-Object Name |
    ForEach-Object {
        "{0} *{1}" -f (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash, $_.Name
    }
$checksums | Set-Content -LiteralPath (Join-Path $outputRoot "SHA256SUMS.txt") -Encoding ASCII

$installerFiles = Get-ChildItem -LiteralPath $outputRoot -File
[pscustomobject]@{
    ProductVersion = $PortVersion
    InstallerDirectory = $outputRoot
    InstallerFiles = $installerFiles.Count
    InstallerSizeGB = [math]::Round(($installerFiles | Measure-Object Length -Sum).Sum / 1GB, 3)
    FullArchive = if ($SkipArchive) { $null } else { $archivePath }
    FullArchiveSizeMB = if ($SkipArchive) { $null } else { [math]::Round((Get-Item $archivePath).Length / 1MB, 1) }
    Pack = if ($SkipArchive) { $null } else { $packPath }
    PackSizeMB = if ($SkipArchive) { $null } else { [math]::Round((Get-Item $packPath).Length / 1MB, 1) }
}
