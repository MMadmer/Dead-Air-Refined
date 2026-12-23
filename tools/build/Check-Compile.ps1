# Compiles single files with the exact flags of the build and links nothing: seconds instead of a build. What the files
# need first - the configured tree and their module's precompiled header - is made here when it is missing or stale.
#
#   tools\build\Check-Compile.ps1 -File src\Layers\Vulkan\Deferred\da_upscaler.cpp, src\xrGame\Car.cpp
#   tools\build\Check-Compile.ps1 -Changed            every .cpp that differs from the branch point, and every .cpp that
#                                                     includes a changed header by name
#   tools\build\Check-Compile.ps1 -Changed -Since main
#
# A new file is known once its module's CMakeLists.txt lists it. -Define adds definitions, -Remove drops the ones that match.
[CmdletBinding()]
param(
    [string[]]$File = @(),
    [switch]$Changed,
    [string]$Since = "engine-overhaul",
    [string]$Target,
    [string[]]$Define = @(),
    [string[]]$Remove = @(),
    [ValidateSet("Release", "Debug", "Dev")][string]$Configuration = "Dev",
    [int]$MaxUsers = 80,
    [int]$Jobs = 3
)

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [Text.Encoding]::UTF8
[Diagnostics.Process]::GetCurrentProcess().PriorityClass = "BelowNormal"
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
$buildDir = Join-Path $repo "build\ninja-x64"
$db = Join-Path $buildDir "compile_commands.json"
$File = @($File | ForEach-Object { $_ -split "," } | ForEach-Object Trim | Where-Object { $_ })

if ($Changed) {
    $base = git -C $repo merge-base HEAD $Since
    $names = @(git -C $repo diff --name-only --diff-filter=d $base -- src) + @(git -C $repo ls-files --others --exclude-standard -- src) | Select-Object -Unique
    $File += $names | Where-Object { $_ -match '\.(cpp|c)$' }
    $headers = @($names | Where-Object { $_ -match '\.(h|hpp|inl|ipp)$' } | ForEach-Object { [regex]::Escape((Split-Path $_ -Leaf)) })
    if ($headers) {
        $pattern = '^\s*#\s*include\s+["<]([^">]*[\\/])?(' + ($headers -join '|') + ')[">]'
        $File += git -C $repo grep -lE $pattern -- 'src/*.cpp'
    }
    $File = @($File | Select-Object -Unique)
    # Of a header that half the engine includes a spread of its users is enough.
    $own = @($File | Where-Object { $_ -in $names }); $users = @($File | Where-Object { $_ -notin $names })
    if ($users.Count -gt $MaxUsers) {
        Write-Output "$($users.Count) files include the changed headers: $MaxUsers of them are checked"
        $step = $users.Count / $MaxUsers
        $users = @(0..($MaxUsers - 1) | ForEach-Object { $users[[int][Math]::Floor($_ * $step)] })
    }
    $File = $own + $users
}
if (-not $File) { Write-Output "nothing to check"; exit 0 }

$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
# (Asking for the compiler's environment takes seconds, on a busy machine a minute: what it adds is kept until it changes.)
$dev = "$vs\Common7\Tools\VsDevCmd.bat"
$kept = Join-Path $buildDir "compiler-environment.json"
if (-not (Test-Path -LiteralPath $kept) -or (Get-Item $kept).LastWriteTime -lt (Get-Item $dev).LastWriteTime) {
    $added = [ordered]@{}
    cmd /d /s /c "chcp 65001 >nul && call `"$dev`" -arch=x64 -host_arch=x64 >nul 2>nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$' -and [Environment]::GetEnvironmentVariable($Matches[1]) -cne $Matches[2]) { $added[$Matches[1]] = $Matches[2] }
    }
    $before = $env:PATH -split ";"
    $added["Path"] = @($added["Path"] -split ";" | Where-Object { $_ -and $_ -notin $before }) -join ";"
    New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
    $added | ConvertTo-Json | Set-Content -LiteralPath $kept
}
foreach ($e in (Get-Content -LiteralPath $kept -Raw | ConvertFrom-Json).PSObject.Properties) {
    Set-Item "env:$($e.Name)" $(if ($e.Name -eq "Path") { "$($e.Value);$env:PATH" } else { $e.Value })
}

# One ninja at a time in a tree.
$lock = [Threading.Mutex]::new($false, "Global\grizzly_build_$(Split-Path $repo -Leaf)")
function Invoke-Locked([scriptblock]$what) {
    try { [void]$lock.WaitOne() } catch [Threading.AbandonedMutexException] {}
    try { & $what } finally { $lock.ReleaseMutex() }
}

Push-Location $repo
try {
    Invoke-Locked {
        $lists = Get-ChildItem -Path (Join-Path $repo "CMakeLists.txt"), (Join-Path $repo "cmake"), (Join-Path $repo "src") -Recurse -Include CMakeLists.txt, *.cmake
        # (A suite is found by its name: no list says that there is a new one.)
        $known = if (Test-Path -LiteralPath $db) { Get-Content -LiteralPath $db -Raw } else { "" }
        $new = Get-ChildItem -Path (Join-Path $repo "src\tests") -Filter *_tests.cpp | Where-Object { -not $known.Contains($_.Name) }
        if (-not $known -or $new -or ($lists | Where-Object { $_.LastWriteTime -gt (Get-Item $db).LastWriteTime })) {
            $said = & (Join-Path $env:ProgramFiles "CMake\bin\cmake.exe") --preset windows-x64 2>&1
            if ($LASTEXITCODE) { $said | Select-Object -Last 20 | Write-Output; exit 1 }
            (Get-Item $db).LastWriteTime = Get-Date
        }
    }

    # File to command: a batch of files is compiled as one, and each of its files takes the batch's command.
    $commands = @{}
    foreach ($e in (Get-Content -LiteralPath $db -Raw | ConvertFrom-Json)) {
        if ($e.command -notmatch "\\$Configuration\\" -or $e.command -notmatch '\s-c\s') { continue }
        if ($Target -and $e.command -notmatch [regex]::Escape("\$Target.dir\")) { continue }
        $files = if ($e.file -match 'unity_\w+\.\w+$') {
            [regex]::Matches([IO.File]::ReadAllText($e.file), '(?m)^#include "([^"]+)"') | ForEach-Object { $_.Groups[1].Value }
        } else { $e.file }
        foreach ($f in $files) {
            $key = [IO.Path]::GetFullPath($f).ToLowerInvariant()
            if (-not $commands.ContainsKey($key)) { $commands[$key] = $e.command }
        }
    }

    $work = foreach ($f in $File) {
        $full = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($f)) { $f } else { Join-Path $repo $f }))
        $command = $commands[$full.ToLowerInvariant()]
        if ($command) { [pscustomobject]@{ name = $f; full = $full; command = $command } } else { [Console]::WriteLine("SKIP $f (no module lists it)") }
    }

    # The headers that the build generates for a module, and its precompiled one.
    $headers = @($work | ForEach-Object {
        if ($_.command -match '[\\/](\w+)\.dir[\\/]') { "cmake_object_order_depends_target_$($Matches[1])_$($Configuration.ToUpperInvariant())" }
        if ($_.command -match '/Fp"?([^"]+?)\.pch') { [IO.Path]::GetRelativePath($buildDir, [IO.Path]::GetFullPath("$($Matches[1]).obj", $buildDir)) }
    } | Select-Object -Unique)
    if ($headers) {
        Invoke-Locked {
            $said = ninja -C $buildDir -f "build-$Configuration.ninja" -j $Jobs @headers 2>&1
            if ($LASTEXITCODE) {
                Write-Output "FAIL what the files need first"
                $said | Where-Object { $_ -match ': (fatal )?error|ninja: error' } | Select-Object -First 30 | ForEach-Object { Write-Output "  $_" }
                exit 1
            }
        }
    }

    $out = Join-Path ([IO.Path]::GetTempPath()) ("xr-check-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $results = $work | ForEach-Object -ThrottleLimit $Jobs -Parallel {
        $one = $_
        $object = Join-Path $using:out ([guid]::NewGuid().ToString("N") + ".obj")
        # (The precompiled header is bound to the pdb it was built with: only the object goes elsewhere.)
        $c = [regex]::Replace($one.command, '\s-c\s+("[^"]+"|\S+)\s*$', " -c `"$($one.full)`"")
        $c = [regex]::Replace($c, '/Fo\S+', "/Fo`"$object`"")
        foreach ($r in $using:Remove) { $c = [regex]::Replace($c, "\s$([regex]::Escape($r))(=\S+)?(?=\s)", ' ') }
        $extra = ($using:Define | ForEach-Object { " -D$_" }) -join ''
        $c = $c -replace '(cl\.exe"?)\s', "`$1 $extra "
        $script = "$object.cmd"
        [IO.File]::WriteAllText($script, "@chcp 65001 >nul`r`n@cd /d `"$using:buildDir`"`r`n@$c`r`n", [Text.UTF8Encoding]::new($false))
        $said = & cmd.exe /d /c $script 2>&1 | ForEach-Object { "$_" }
        [pscustomobject]@{ name = $one.name; code = $LASTEXITCODE; said = $said }
        Remove-Item -LiteralPath $object, $script -ErrorAction SilentlyContinue
    }
    Remove-Item -LiteralPath $out -Recurse -Force -ErrorAction SilentlyContinue

    $failed = @($results | Where-Object code)
    foreach ($r in $failed) {
        Write-Output "FAIL $($r.name)"
        $errors = @($r.said | Where-Object { $_ -match ': (fatal )?error' } | Select-Object -Unique -First 25)
        if (-not $errors) { $errors = $r.said | Select-Object -Last 15 }
        $errors | ForEach-Object { Write-Output "  $($_.Replace("$repo\", ''))" }
    }
    $own = @($results | ForEach-Object { $n = Split-Path $_.name -Leaf; $_.said | Where-Object { $_ -match "$([regex]::Escape($n))\(\d+\): warning" } } | Select-Object -Unique)
    $own | Select-Object -First 20 | ForEach-Object { Write-Output "  $($_.Replace("$repo\", ''))" }
    Write-Output "$(@($results).Count) checked, $($failed.Count) failed"
    if ($failed) { exit 1 }
} finally { Pop-Location }
