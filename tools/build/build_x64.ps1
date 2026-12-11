[CmdletBinding()]
param(
    [ValidateSet("Debug", "Mixed", "Release", "ReleaseMasterGold")]
    [string]$Configuration = "Release",
    [switch]$Clean,
    # CI job: unity builds let a forgotten #include compile because a batch neighbour pulled it
    # in; this catches those before a batch reorder does.
    [switch]$NoUnity
)

$ErrorActionPreference = "Stop"
$repositoryRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$outputDirectory = Join-Path $repositoryRoot "bin\x64\$Configuration"
$configurePreset = if ($Configuration -eq "ReleaseMasterGold") {
    "windows-x64-master-gold"
} else {
    "windows-x64"
}
$buildDirectory = if ($Configuration -eq "ReleaseMasterGold") {
    Join-Path $repositoryRoot "build\ninja-x64-master-gold"
} else {
    Join-Path $repositoryRoot "build\ninja-x64"
}

function Apply-RequiredPatch {
    param(
        [Parameter(Mandatory)]
        [string]$Repository,
        [Parameter(Mandatory)]
        [string]$Patch,
        [string]$AppliedFile,
        [string[]]$AppliedMarkers = @()
    )

    & git -C $Repository apply --reverse --check --ignore-space-change --ignore-whitespace $Patch 2>$null
    if ($LASTEXITCODE -eq 0) {
        return
    }

    if ($AppliedFile -and $AppliedMarkers.Count -gt 0) {
        $appliedPath = Join-Path $Repository $AppliedFile
        if (Test-Path -LiteralPath $appliedPath) {
            $appliedSource = [System.IO.File]::ReadAllText($appliedPath)
            $hasAllMarkers = $true
            foreach ($marker in $AppliedMarkers) {
                if ($appliedSource.IndexOf($marker, [System.StringComparison]::Ordinal) -lt 0) {
                    $hasAllMarkers = $false
                    break
                }
            }
            if ($hasAllMarkers) {
                return
            }
        }
    }

    & git -C $Repository apply --check --ignore-space-change --ignore-whitespace $Patch
    if ($LASTEXITCODE -ne 0) {
        throw "Required patch cannot be applied: $Patch"
    }

    & git -C $Repository apply --whitespace=nowarn $Patch
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to apply required patch: $Patch"
    }
}

function Remove-BuildDirectory {
    param(
        [Parameter(Mandatory)]
        [string]$Path
    )

    $fullPath = [System.IO.Path]::GetFullPath($Path)
    $repositoryPrefix = $repositoryRoot.TrimEnd("\") + "\"
    if (-not $fullPath.StartsWith($repositoryPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to remove a directory outside the repository: $Path"
    }

    if (Test-Path -LiteralPath $fullPath) {
        Remove-Item -LiteralPath $fullPath -Recurse -Force
    }
}

if (-not (Test-Path -LiteralPath $vswhere)) {
    throw "Visual Studio Installer could not be found."
}

# A fresh clone has no submodule content, and the patch step below reads several of them.
# "git submodule status" prefixes every uninitialized entry with "-", including nested ones,
# so a checkout that is merely on a different commit is left alone.
function Initialize-Submodules {
    if (-not (Test-Path -LiteralPath (Join-Path $repositoryRoot ".git"))) {
        return
    }

    $status = & git -C $repositoryRoot submodule status --recursive 2>$null
    if ($LASTEXITCODE -ne 0) {
        throw "Submodule state could not be read. Is git installed and is this a git checkout?"
    }

    if (-not ($status | Where-Object { $_ -match '^-' })) {
        return
    }

    Write-Host "Initializing submodules..."
    & git -C $repositoryRoot submodule update --init --recursive
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to initialize submodules. Run: git submodule update --init --recursive"
    }
}

Initialize-Submodules

foreach ($submodule in @("Externals\SDL", "Externals\DirectXMath", "Externals\DirectXTex", "Externals\mimalloc",
                         "Externals\LuaJIT", "Externals\luabind", "Externals\xrLuaFix", "Externals\xrLuaFix\lua-marshal")) {
    if (-not (Test-Path -LiteralPath (Join-Path $repositoryRoot "$submodule\.git"))) {
        throw "Required submodules are missing. Run: git submodule update --init --recursive"
    }
}

Apply-RequiredPatch `
    -Repository (Join-Path $repositoryRoot "Externals\LuaJIT") `
    -Patch (Join-Path $repositoryRoot "patches\luajit-dead-air.patch")
Apply-RequiredPatch `
    -Repository (Join-Path $repositoryRoot "Externals\xrLuaFix\lua-marshal") `
    -Patch (Join-Path $repositoryRoot "patches\lua-marshal-decode-error.patch") `
    -AppliedFile "lmarshal.c" `
    -AppliedMarkers @(
        "static void mar_encode_source_callback(",
        "portable callback source is too long",
        "__persist must return a function or Lua source string",
        "cannot decode persisted Lua function: %s"
    )
Apply-RequiredPatch `
    -Repository (Join-Path $repositoryRoot "Externals\luabind") `
    -Patch (Join-Path $repositoryRoot "patches\luabind-adopt-raw-pointer.patch") `
    -AppliedFile "luabind\pointer_traits.hpp" `
    -AppliedMarkers @(
        "void release_ownership(T*&)"
    )
Apply-RequiredPatch `
    -Repository (Join-Path $repositoryRoot "Externals\luabind") `
    -Patch (Join-Path $repositoryRoot "patches\luabind-instance-finalizers.patch") `
    -AppliedFile "src\object_rep.cpp" `
    -AppliedMarkers @(
        "LUABIND_API void instance_needs_no_finalizer(",
        "char dependency_set_key;"
    )
Apply-RequiredPatch `
    -Repository (Join-Path $repositoryRoot "Externals\luabind") `
    -Patch (Join-Path $repositoryRoot "patches\luabind-fast-index.patch") `
    -AppliedFile "src\object_rep.cpp" `
    -AppliedMarkers @(
        "luaJIT_udata_fastindex(&get_instance_value, &set_instance_value, &property_tag);",
        "luaJIT_udata_instance(L, index)"
    )
Apply-RequiredPatch `
    -Repository (Join-Path $repositoryRoot "Externals\DirectXTex") `
    -Patch (Join-Path $repositoryRoot "patches\directxtex-cmake4-shader-command.patch") `
    -AppliedFile "CMakeLists.txt" `
    -AppliedMarkers @(
        "cmd /c .\\CompileShaders.cmd",
        "cmd /c .\\hlsl.cmd"
    )

if ($Clean) {
    Remove-BuildDirectory -Path $buildDirectory
    Remove-BuildDirectory -Path $outputDirectory
}

$visualStudio = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $visualStudio) {
    throw "A Visual Studio installation with the x64 C++ toolchain is required."
}

$developerPrompt = Join-Path $visualStudio "Common7\Tools\VsDevCmd.bat"
$presetSuffix = switch ($Configuration) {
    "Debug" { "debug" }
    "Mixed" { "mixed" }
    "Release" { "release" }
    "ReleaseMasterGold" { "release-master-gold" }
}
$unityFlag = if ($NoUnity) { " -DCMAKE_UNITY_BUILD=OFF" } else { "" }
$command = "call `"$developerPrompt`" -arch=x64 -host_arch=x64 && cmake --preset $configurePreset$unityFlag && cmake --build --preset windows-x64-$presetSuffix"

Push-Location $repositoryRoot
try {
    & cmd.exe /d /s /c $command
    if ($LASTEXITCODE -ne 0) {
        throw "CMake x64 build failed with exit code $LASTEXITCODE."
    }
}
finally {
    Pop-Location
}
