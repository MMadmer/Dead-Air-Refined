# Compatibility archive builder for the Dead Air x64 packaging scripts.
# Dot-source this file, then call New-DeadAirCompatibilityArchive.
# The archive is always written as <WorkRoot>\xtra_dead_air_x64.xdb0.
#
# Packing and verification live in dead_air_x64_archive.ps1 and are shared with the content
# bundles. What stays here is what is specific to THIS archive: the core script overrides
# that must shadow the packed Dead Air copies, and the cp1251 text fix-ups. Neither may ever
# run over a content bundle, which is why they are not in the shared builder.
. (Join-Path $PSScriptRoot "dead_air_x64_archive.ps1")
. (Join-Path $PSScriptRoot "dead_air_x64_shaders.ps1")

function New-DeadAirCompatibilityArchive {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]
        [string]$RepositoryRoot,
        [Parameter(Mandatory)]
        [string]$ConverterPath,
        [Parameter(Mandatory)]
        [string]$WorkRoot,
        # A release goes out with the compiled shaders of its own shaders or not at all.
        [switch]$Release
    )

    $ErrorActionPreference = "Stop"

    $compatibilityRoot = Join-Path $RepositoryRoot "packaging\dead-air-x64\compatibility"
    $compatibilityGameRoot = Join-Path $compatibilityRoot "gamedata"
    $compatibilityUserData = Join-Path $compatibilityRoot "xdb_userdata.ltx"
    $compatibilityArchive = Join-Path $WorkRoot "xtra_dead_air_x64.xdb0"
    $compatibilityStageRoot = Join-Path $WorkRoot "compatibility-stage"
    $compatibilityStageGameRoot = Join-Path $compatibilityStageRoot "gamedata"
    $compatibilityVerifyRoot = Join-Path $WorkRoot "compatibility-verify"
    $coreCompatibilityOverrides = @(
        "scripts\ui_load_dialog.script",
        "scripts\ui_save_dialog.script"
    )

    $converter = [IO.Path]::GetFullPath($ConverterPath)
    if (-not (Test-Path -LiteralPath $converter -PathType Leaf)) {
        throw "AXRToolset converter was not found: $converter"
    }

    New-Item -ItemType Directory -Path $WorkRoot -Force | Out-Null
    if (Test-Path -LiteralPath $compatibilityStageRoot) {
        Remove-Item -LiteralPath $compatibilityStageRoot -Recurse -Force
    }
    New-Item -ItemType Directory -Path $compatibilityStageGameRoot -Force | Out-Null
    Get-ChildItem -LiteralPath $compatibilityGameRoot | Copy-Item -Destination $compatibilityStageGameRoot -Recurse

    # The release's compiled shaders (build_shader_pack.ps1). The engine takes from them what was made of the very shaders
    # beside them, so a pack of other shaders does no harm but to the first start, which compiles.
    $shaderPack = Get-ShaderPack -RepositoryRoot $RepositoryRoot
    $wrong = if (-not (Test-Path -LiteralPath (Join-Path $shaderPack "shaders.index"))) {
        "there are no compiled shaders in $shaderPack"
    } else {
        try {
            if ((Invoke-GrizzlyShaders -Mode check -RepositoryRoot $RepositoryRoot) -ne 0) {
                "the compiled shaders in $shaderPack are not of these shaders"
            }
        } catch {
            "the compiled shaders in $shaderPack were not compared with these: $($_.Exception.Message)"
        }
    }
    if ($wrong) {
        if ($Release) {
            throw "$wrong (tools\package\build_shader_pack.ps1)"
        }
        Write-Warning "$wrong (tools\package\build_shader_pack.ps1). The first start compiles what is missing."
    }
    if (Test-Path -LiteralPath $shaderPack) {
        $packTarget = Join-Path $compatibilityStageGameRoot "shaders_cache_pack"
        New-Item -ItemType Directory -Path $packTarget | Out-Null
        Copy-Item -LiteralPath $shaderPack -Destination $packTarget -Recurse
        $packFiles = @(Get-ChildItem -LiteralPath $packTarget -Recurse -File)
        Write-Host ("shader pack: {0} files, {1:N1} MB" -f $packFiles.Count,
            (($packFiles | Measure-Object -Property Length -Sum).Sum / 1MB))
    }

    # These core scripts must shadow the original packed Dead Air copies.
    foreach ($relativePath in $coreCompatibilityOverrides) {
        $sourcePath = Join-Path $RepositoryRoot "res\gamedata\$relativePath"
        $destinationPath = Join-Path $compatibilityStageGameRoot $relativePath
        New-Item -ItemType Directory -Path (Split-Path -Parent $destinationPath) -Force | Out-Null
        Copy-Item -LiteralPath $sourcePath -Destination $destinationPath -Force
    }

    # The engine's own strings (loading stages, engine menu rows). The string table folds them in
    # first, so the game's files override whatever both define, and a language folder holding
    # nothing but this file is not offered as a language.
    $engineTextRoot = Join-Path $RepositoryRoot "res\gamedata\configs\text"
    foreach ($engineText in Get-ChildItem -LiteralPath $engineTextRoot -Recurse -File -Filter "grizzly.xml") {
        $destinationPath = Join-Path $compatibilityStageGameRoot "configs\text\$($engineText.Directory.Name)\grizzly.xml"
        New-Item -ItemType Directory -Path (Split-Path -Parent $destinationPath) -Force | Out-Null
        Copy-Item -LiteralPath $engineText.FullName -Destination $destinationPath -Force
    }

    $utf8 = [Text.UTF8Encoding]::new($false, $true)
    [Text.Encoding]::RegisterProvider([Text.CodePagesEncodingProvider]::Instance)
    $windows1251 = [Text.Encoding]::GetEncoding(
        1251,
        [Text.EncoderExceptionFallback]::new(),
        [Text.DecoderExceptionFallback]::new()
    )
    foreach ($localizedTextName in @("dead_air_x64.xml", "dead_air_x64_mods.xml", "dead_air_1_2_1.xml")) {
        $localizedTextPath =
            Join-Path $compatibilityStageGameRoot "configs\text\rus\$localizedTextName"
        try {
            $localizedText = [IO.File]::ReadAllText($localizedTextPath, $utf8)
        }
        catch [Text.DecoderFallbackException] {
            $localizedText = [IO.File]::ReadAllText($localizedTextPath, $windows1251)
        }
        $localizedText = $localizedText.Replace('encoding="utf-8"', 'encoding="windows-1251"')
        [IO.File]::WriteAllText($localizedTextPath, $localizedText, $windows1251)
    }

    $gravityGunScriptPath =
        Join-Path $compatibilityStageGameRoot "scripts\bind_gr_gun.script"
    try {
        $gravityGunScript = [IO.File]::ReadAllText($gravityGunScriptPath, $utf8)
    }
    catch [Text.DecoderFallbackException] {
        $gravityGunScript = [IO.File]::ReadAllText($gravityGunScriptPath, $windows1251)
    }
    [IO.File]::WriteAllText($gravityGunScriptPath, $gravityGunScript, $windows1251)

    New-XdbArchive `
        -StageRoot $compatibilityStageGameRoot `
        -OutputPath $compatibilityArchive `
        -UserDataPath $compatibilityUserData `
        -ConverterPath $converter `
        -Compress ".gzv" `
        -VerifyRoot $compatibilityVerifyRoot
}
