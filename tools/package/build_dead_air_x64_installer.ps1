[CmdletBinding()]
param(
    [string]$PortVersion = "1.7.0",
    [string]$ConverterPath = "D:\Games\Dead Air\tools\AXRToolset\bin\converter.exe",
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
    # Where the installer, the archives and the payload trees land. A QA build against a
    # synthetic content set points this elsewhere, so it can never overwrite the release
    # build of the same version.
    [string]$ArtifactDirectory
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "dead_air_x64_compatibility_archive.ps1")

if ($PortVersion -notmatch '^\d+\.\d+\.\d+$') {
    throw "PortVersion must use numeric SemVer format, for example 1.0.1."
}

$repositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$productVersionHeader = Join-Path $repositoryRoot "src\xrCore\ProductVersion.h"
$productVersionSource = [IO.File]::ReadAllText($productVersionHeader)
$productVersionMatch = [regex]::Match(
    $productVersionSource,
    '(?m)^#define\s+DAR_VERSION_STRING\s+"(?<version>\d+\.\d+\.\d+)"\s*$'
)
if (-not $productVersionMatch.Success -or $PortVersion -ne $productVersionMatch.Groups['version'].Value) {
    throw "PortVersion must match the version compiled into the game."
}

$artifactRoot = if ($ArtifactDirectory) { [IO.Path]::GetFullPath($ArtifactDirectory) }
    else { Join-Path $repositoryRoot "artifacts" }
$packageName = "Dead-Air-Refined-$PortVersion"
$outputRoot = Join-Path $artifactRoot "$packageName-installer-files"
$rawOutputRoot = Join-Path $artifactRoot "$packageName-update-files"
$officialModulesRoot = Join-Path $artifactRoot "$packageName-official-modules"
# Inno Setup extracts a dontcopy file under its source name, which the script asks for.
$officialFilesList = Join-Path $officialModulesRoot "official-files.txt"
# The complete payload: the manual install and the fallback every installation can always take.
# The name is the one every client since 1.0 looks for - renaming it would hide every later
# release from the installations already in the field. The pack beside it holds the same files
# compressed for the in-game update (docs/dead-air/AUTO_UPDATE.md, "The update pack").
$archivePath = Join-Path $artifactRoot "$packageName-Update.zip"
$packPath = Join-Path $artifactRoot "$packageName-Update.pack"
$runtimeRoot = Join-Path $repositoryRoot "bin\x64\Release"
$installerSource = Join-Path $repositoryRoot "packaging\dead-air-x64\installer\DeadAir-x64.iss"
$runtimeManifestPath = Join-Path $repositoryRoot "packaging\dead-air-x64\installer\runtime-files.txt"
$launcherSource = Join-Path $repositoryRoot "packaging\dead-air-x64\installer\UninstallLauncher.cpp"
$launcherOutputRoot = Join-Path $repositoryRoot "build\installer"
$launcherOutput = Join-Path $launcherOutputRoot "Uninstall Dead Air x64.exe"
$launcherObject = Join-Path $launcherOutputRoot "UninstallLauncher.obj"
$updaterOutput = Join-Path $launcherOutputRoot "DeadAirUpdater.exe"
$contentFetcherOutput = Join-Path $launcherOutputRoot "DeadAirContent.exe"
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
$maintenanceOutputRoot = Join-Path $launcherOutputRoot "maintenance"
$maintenanceOutput = Join-Path $maintenanceOutputRoot "Dead-Air-Refined-Maintenance.exe"
$compatibilityArchive = Join-Path $launcherOutputRoot "xtra_dead_air_x64.xdb0"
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

function Get-VisualStudioDeveloperPrompt {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw "Visual Studio Installer was not found."
    }

    $visualStudio = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $visualStudio) {
        throw "Visual Studio with the x64 C++ toolchain is required."
    }

    return Join-Path $visualStudio "Common7\Tools\VsDevCmd.bat"
}

function Build-NativeHelpers {
    New-Item -ItemType Directory -Path $launcherOutputRoot -Force | Out-Null
    $developerPrompt = Get-VisualStudioDeveloperPrompt
    $command =
        'call "' + $developerPrompt + '" -arch=x64 -host_arch=x64 && ' +
        'cl.exe /nologo /O2 /EHsc /std:c++23 /utf-8 /MT /W4 /WX /DUNICODE /D_UNICODE ' +
        '/Fo:"' + $launcherObject + '" /Fe:"' + $launcherOutput + '" "' + $launcherSource + '" ' +
        '/link /SUBSYSTEM:WINDOWS shell32.lib user32.lib'
    & cmd.exe /d /s /c $command
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $launcherOutput)) {
        throw "The uninstaller launcher build failed."
    }

    & (Join-Path $PSScriptRoot "build_updater.ps1") -Out $updaterOutput

    # The installer's content fetcher IS the updater - the mode comes from the command line. A
    # byte copy rather than a second link keeps one binary and removes any possibility of the
    # two drifting apart.
    Copy-Item -LiteralPath $updaterOutput -Destination $contentFetcherOutput -Force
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
    $modules = Join-Path $officialModulesRoot "modules"
    $files = @(Get-ChildItem -LiteralPath $modules -Recurse -File |
        ForEach-Object { "modules\" + $_.FullName.Substring($modules.Length + 1) } |
        Sort-Object)
    [IO.File]::WriteAllLines($officialFilesList, [string[]]$files)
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
        "/DLauncherPath=$launcherOutput",
        "/DCompatibilityArchive=$compatibilityArchive",
        "/DUpdaterPath=$updaterOutput",
        "/DOfficialFilesList=$officialFilesList",
        "/DMaintenanceOnly=1",
        $installerSource
    )
    & $innoCompiler @arguments
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $maintenanceOutput -PathType Leaf)) {
        throw "The maintenance installer build failed."
    }
}

function New-UpdateArchive {
    if ($SkipArchive) {
        return
    }

    Assert-PathInside -Parent $artifactRoot -Child $rawOutputRoot
    Assert-PathInside -Parent $artifactRoot -Child $archivePath
    if (Test-Path -LiteralPath $rawOutputRoot) {
        Remove-Item -LiteralPath $rawOutputRoot -Recurse -Force
    }
    if (Test-Path -LiteralPath $archivePath) {
        Remove-Item -LiteralPath $archivePath -Force
    }
    New-Item -ItemType Directory -Path $rawOutputRoot -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $rawOutputRoot "database") -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $rawOutputRoot ".dead-air-x64") -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $rawOutputRoot "appdata\savedgames") -Force | Out-Null

    foreach ($file in $manifestFiles) {
        Copy-Item -LiteralPath (Join-Path $runtimeRoot $file) -Destination $rawOutputRoot
    }
    Copy-Item -LiteralPath $compatibilityArchive -Destination (Join-Path $rawOutputRoot "database\xtra_dead_air_x64.xdb0")
    Copy-Item -LiteralPath $launcherOutput -Destination (Join-Path $rawOutputRoot "Uninstall Dead Air Refined.exe")
    Copy-Item -LiteralPath $updaterOutput -Destination (Join-Path $rawOutputRoot "DeadAirUpdater.exe")
    Copy-Item -LiteralPath $maintenanceOutput -Destination (Join-Path $rawOutputRoot ".dead-air-x64\Dead-Air-Refined-Maintenance.exe")
    Copy-Item -LiteralPath $runtimeManifestPath -Destination (Join-Path $rawOutputRoot ".dead-air-x64\runtime-files.txt")
    # The trust root travels with the payload. Without it a manual extraction produces an
    # installation that cannot say what content it should have, comes up in recovery, and cannot
    # even repair itself - the repair needs a manifest to repair against.
    Copy-Item -LiteralPath $contentManifestStaged -Destination (Join-Path $rawOutputRoot ".dead-air-x64\content-manifest.txt")
    # The official modules travel as files of the game: the update's manifest names every one of
    # them, so a file a new version of a module dropped goes with the update.
    Copy-Item -LiteralPath (Join-Path $officialModulesRoot "modules") -Destination (Join-Path $rawOutputRoot "modules") -Recurse

    $manifest = [Collections.Generic.List[string]]::new()
    $manifest.Add("schema=dead-air-refined.update/1")
    $manifest.Add("version=$PortVersion")
    Get-ChildItem -LiteralPath $rawOutputRoot -Recurse -File |
        Sort-Object { $_.FullName.Substring($rawOutputRoot.Length + 1) } |
        ForEach-Object {
            $relative = $_.FullName.Substring($rawOutputRoot.Length + 1).Replace('\', '/')
            $hash = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
            $manifest.Add("$hash`t$($_.Length)`t$relative")
        }
    [IO.File]::WriteAllText(
        (Join-Path $rawOutputRoot "update-manifest.txt"),
        [string]::Join("`n", $manifest) + "`n",
        [Text.UTF8Encoding]::new($false)
    )

    $sevenZip = (Get-Command 7z.exe -ErrorAction Stop).Source
    Push-Location $rawOutputRoot
    try {
        & $sevenZip a -tzip -mx=9 $archivePath "*"
        if ($LASTEXITCODE -ne 0) {
            throw "7-Zip failed with exit code $LASTEXITCODE."
        }
    }
    finally {
        Pop-Location
    }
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
        WorkRoot = $launcherOutputRoot
    }
    New-DeadAirCompatibilityArchive @arguments
}

if ($CompatibilityArchiveOnly) {
    Build-CompatibilityArchive
    Get-Item -LiteralPath $compatibilityArchive
    return
}

if (-not (Test-Path -LiteralPath (Join-Path $runtimeRoot "xrEngine.exe"))) {
    throw "Build the x64 Release runtime before creating the installer."
}

$manifestFiles = Get-Content -LiteralPath $runtimeManifestPath |
    ForEach-Object Trim |
    Where-Object { $_ }
# Build-time tools land in the same output directory as the runtime but never ship: the delta
# cutter and the archive packer are consumed by the packaging scripts on the release machine only.
$buildOnlyTools = @("GrizzlyDelta.exe", "GrizzlyPack.exe")
$actualRuntimeFiles = Get-ChildItem -LiteralPath $runtimeRoot -File |
    Where-Object { ($_.Extension -in ".exe", ".dll" -or $_.Name -eq "ThirdPartyLicenses.txt") -and $_.Name -notin $buildOnlyTools } |
    Sort-Object Name |
    ForEach-Object Name
$manifestDifference = Compare-Object $manifestFiles $actualRuntimeFiles
if ($manifestDifference) {
    throw "runtime-files.txt does not match the x64 Release output:`n$($manifestDifference | Out-String)"
}

Initialize-InnoSetupCompiler
Build-NativeHelpers
Build-CompatibilityArchive
Build-OfficialModules
Build-MaintenanceInstaller

# The content manifest is the trust root: it ships inside every payload and everything afterwards
# measures the installation against it. No default and no fallback - a build that cannot find it
# must fail here rather than produce a release that installs no content.
if (-not $ContentManifest) {
    throw "ContentManifest is required for a release build (dead_air_x64_content_bundles.ps1 produces it)."
}
if (-not (Test-Path -LiteralPath $ContentManifest -PathType Leaf)) {
    throw "The content manifest was not found: $ContentManifest. Build the content bundles first."
}
$contentManifestStaged = Join-Path $launcherOutputRoot "content-manifest.txt"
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

New-Item -ItemType Directory -Path $artifactRoot -Force | Out-Null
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
    "/DLauncherPath=$launcherOutput",
    "/DCompatibilityArchive=$compatibilityArchive",
    "/DUpdaterPath=$updaterOutput",
    "/DMaintenancePath=$maintenanceOutput",
    "/DContentBytes=$contentBytes",
    "/DContentManifestPath=$contentManifestStaged",
    "/DContentFetcherPath=$contentFetcherOutput",
    "/DContentMutexName=$contentMutexName",
    "/DOfficialModulesRoot=$(Join-Path $officialModulesRoot "modules")",
    "/DOfficialFilesList=$officialFilesList",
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

$checksumFiles = @(Get-ChildItem -LiteralPath $outputRoot -File)
if (-not $SkipArchive) {
    $checksumFiles += Get-Item -LiteralPath $archivePath, $packPath
}
$checksums = $checksumFiles |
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
