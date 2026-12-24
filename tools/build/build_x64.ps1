[CmdletBinding()]
param(
    [ValidateSet("Debug", "Dev", "Release")]
    [string]$Configuration = "Release",
    [switch]$Clean,
    # Targets of the tree in place of the preset's.
    [string[]]$Target,
    # Another preset of the same name for the tree and for its build (windows-x64-asan), in place of the configuration.
    [string]$Preset
)

$ErrorActionPreference = "Stop"
$repositoryRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
$tree = if ($Preset) { $Preset } else { "windows-x64" }
$build = if ($Preset) { $Preset } else { "windows-x64-$($Configuration.ToLowerInvariant())" }
$presets = (Get-Content -LiteralPath (Join-Path $repositoryRoot "CMakePresets.json") -Raw | ConvertFrom-Json).configurePresets
$buildFolder = ($presets | Where-Object { $_.name -eq $tree }).binaryDir
if (-not $buildFolder) {
    throw "CMakePresets.json has no tree $tree."
}
$buildFolder = $buildFolder.Replace('${sourceDir}', $repositoryRoot)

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

# Resources are compiled through cmcldeps, which the CMake of an MSYS2 shell comes without.
$cmake = Get-Command cmake -CommandType Application -All -ErrorAction SilentlyContinue |
    Where-Object { Test-Path -LiteralPath (Join-Path (Split-Path $_.Source) "cmcldeps.exe") } | Select-Object -First 1
if ($cmake) {
    $env:PATH = "$(Split-Path $cmake.Source);$env:PATH"
}

$developerPrompt = & (Join-Path $PSScriptRoot "developer_prompt.ps1")
# (The compiler names what it includes in the console's code page, and ninja knows those notes by their bytes: one code page, always.)
$command = "chcp 65001 >nul && $developerPrompt && cmake --preset $tree && cmake --build --preset $build"
if ($Target) {
    # (A comma that came through -File is a part of the word.)
    $command += " --target $(($Target -join " ") -replace ",", " ")"
}

# A build that cannot begin removes nothing. (Visual Studio's environment may bring both programs.)
if ($Clean) {
    & cmd.exe /d /s /c "$developerPrompt >nul 2>nul && where cmake >nul 2>nul && where ninja >nul 2>nul"
    if ($LASTEXITCODE -ne 0) {
        throw "CMake and Ninja are needed: one of them is neither in PATH nor in Visual Studio."
    }
}

# The tools around a build are Python's. A machine without it only builds: nobody else there would take the lock.
# (Asked by running it: Windows has a program of that name that only offers to install one.)
& cmd.exe /d /c "python -c pass >nul 2>nul"
$python = $LASTEXITCODE -eq 0

$lock = $null
Push-Location $repositoryRoot
try {
    if ($python) {
        # One build at a time, and none beside a measurement.
        . (Join-Path $PSScriptRoot "..\qa\stand\StandLocks.ps1")
        $lock = Enter-Lock "ninja" "build_x64 $repositoryRoot"
    }
    if ($Clean) {
        Remove-BuildDirectory -Path $buildFolder
        if (-not $Preset) {
            Remove-BuildDirectory -Path (Join-Path $repositoryRoot "bin\x64\$Configuration")
        }
    }
    & cmd.exe /d /s /c $command
    if ($LASTEXITCODE -ne 0) {
        throw "CMake x64 build failed with exit code $LASTEXITCODE."
    }
    if ($python) {
        & python (Join-Path $PSScriptRoot "sweep.py") --build $buildFolder
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "The build folder was not swept."
            $global:LASTEXITCODE = 0
        }
    }
}
finally {
    if ($lock) {
        Exit-Lock $lock
    }
    Pop-Location
}
