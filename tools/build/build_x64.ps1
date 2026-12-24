[CmdletBinding()]
param(
    [ValidateSet("Debug", "Dev", "Release")]
    [string]$Configuration = "Release",
    [switch]$Clean,
    # One target of the tree in place of the preset's.
    [string]$Target
)

$ErrorActionPreference = "Stop"
$repositoryRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$outputDirectory = Join-Path $repositoryRoot "bin\x64\$Configuration"
$buildDirectory = Join-Path $repositoryRoot "build\ninja-x64"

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

# A fresh clone has no submodule content.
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

foreach ($submodule in @("Externals\SDL", "Externals\mimalloc",
                         "Externals\LuaJIT", "Externals\luabind", "Externals\xrLuaFix", "Externals\xrLuaFix\lua-marshal")) {
    if (-not (Test-Path -LiteralPath (Join-Path $repositoryRoot "$submodule\.git"))) {
        throw "Required submodules are missing. Run: git submodule update --init --recursive"
    }
}

if ($Clean) {
    Remove-BuildDirectory -Path $buildDirectory
    Remove-BuildDirectory -Path $outputDirectory
}

$visualStudio = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $visualStudio) {
    throw "A Visual Studio installation with the x64 C++ toolchain is required."
}

# Resources are compiled through cmcldeps, which the CMake of an MSYS2 shell comes without.
$cmake = Get-Command cmake -CommandType Application -All -ErrorAction SilentlyContinue |
    Where-Object { Test-Path -LiteralPath (Join-Path (Split-Path $_.Source) "cmcldeps.exe") } | Select-Object -First 1
if ($cmake) {
    $env:PATH = "$(Split-Path $cmake.Source);$env:PATH"
}

$developerPrompt = Join-Path $visualStudio "Common7\Tools\VsDevCmd.bat"
# (The compiler names what it includes in the console's code page, and ninja knows those notes by their bytes: one code page, always.)
$command = "chcp 65001 >nul && call `"$developerPrompt`" -arch=x64 -host_arch=x64 && cmake --preset windows-x64 && cmake --build --preset windows-x64-$($Configuration.ToLowerInvariant())"
if ($Target) {
    $command += " --target $Target"
}

Push-Location $repositoryRoot
try {
    & cmd.exe /d /s /c $command
    if ($LASTEXITCODE -ne 0) {
        throw "CMake x64 build failed with exit code $LASTEXITCODE."
    }
    if (Get-Command python -CommandType Application -ErrorAction SilentlyContinue) {
        & python (Join-Path $PSScriptRoot "sweep.py")
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "The build folder was not swept."
            $global:LASTEXITCODE = 0
        }
    }
}
finally {
    Pop-Location
}
