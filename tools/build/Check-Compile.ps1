# Reads single files with the exact flags of the build, makes no code and links nothing: seconds instead of a build. What the files
# need first - the configured tree and their module's precompiled header - is made here when it is missing or stale.
#
#   tools\build\Check-Compile.ps1 -File src\Layers\Vulkan\Deferred\da_upscaler.cpp, src\xrGame\Car.cpp
#   tools\build\Check-Compile.ps1 -Changed            every .cpp that differs from the branch point, and every .cpp that
#                                                     includes a changed header by name, batch by batch as the build
#                                                     compiles them (names that collide in a batch are found too)
#   tools\build\Check-Compile.ps1 -Changed -Since main      against another branch than the first there is of $branches
#   tools\build\Check-Compile.ps1 -Changed -Analyze   clang-tidy reads the same files with the checks of src\.clang-tidy and
#                                                     tells what it finds on the lines that changed; of a -File, on all
#
# A new file is known once its module's CMakeLists.txt lists it. -Define adds definitions, -Remove drops the ones that match.
# Exit code: 0 when files were read and none failed, 1 when one failed, 77 when none was read, which proves nothing.
[CmdletBinding()]
param(
    [string[]]$File = @(),
    [switch]$Changed,
    [string]$Since,
    [string]$Target,
    [string[]]$Define = @(),
    [string[]]$Remove = @(),
    [ValidateSet("Release", "Debug", "Dev")][string]$Configuration = "Dev",
    [int]$MaxUsers = 60,
    [int]$Jobs = 3,
    [switch]$Analyze,
    [switch]$Final
)

# While many trees are worked on at once, compilers wait for the end of a lane's work. (These lines, -Final and the first of
# $branches go away with the lanes.)
$closed = Join-Path $PSScriptRoot "..\..\..\checks.closed"
if (Test-Path -LiteralPath $closed) { Get-Content -LiteralPath $closed; exit 77 }

$ErrorActionPreference = "Stop"
# What a change is held against: the first of these there is that is not the branch at work itself.
$branches = "engine-overhaul", "origin/main", "main"
# The compiler names what it includes in the console's code page, and ninja knows those notes by their bytes: a tree is configured and
# built under one code page. (chcp, because a program without a console has none to set until it starts another.)
chcp.com 65001 | Out-Null
[Console]::OutputEncoding = [Text.Encoding]::UTF8
[Diagnostics.Process]::GetCurrentProcess().PriorityClass = "BelowNormal"
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
$buildDir = Join-Path $repo "build\ninja-x64"
$db = Join-Path $buildDir "compile_commands.json"
$File = @($File | ForEach-Object { $_ -split "," } | ForEach-Object Trim | Where-Object { $_ })

# The commit where the work left its branch.
function Get-BranchPoint {
    $asked = @(if ($Since) { $Since } else { $branches -ne (git -C $repo symbolic-ref --quiet --short HEAD) })
    $branch = $asked | Where-Object { git -C $repo rev-parse --verify --quiet "$_^{commit}" } | Select-Object -First 1
    if (-not $branch) { throw "Nothing to hold the change against, there is no $($asked -join ', no '): -Since names a branch." }
    $point = git -C $repo merge-base HEAD $branch
    if (-not $point) { throw "HEAD and $branch have no commit in common in this checkout: git fetch --unshallow" }
    $point
}

if (-not $File -and -not $Changed) { throw "-File names what to read, -Changed asks git for it." }
if ($Changed) {
    $base = Get-BranchPoint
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
if (-not $File) { Write-Output "nothing was read: no source differs from $base"; exit 77 }

# The compiler's environment. VsDevCmd.bat starts dozens of programs, a minute on a busy machine: what it sets is kept
# until Visual Studio changes.
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$prompt = & "$PSScriptRoot\developer_prompt.ps1"
$toolset = $prompt -replace '.*='
$stamp = (Get-Item "$vs\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt").LastWriteTime.Ticks
$kept = Join-Path ([IO.Path]::GetTempPath()) "grizzly-vs-env-$toolset-$stamp.txt"
if (-not (Test-Path -LiteralPath $kept)) {
    $before = @{}
    Get-ChildItem env: | ForEach-Object { $before[$_.Name] = $_.Value }
    $set = cmd /d /s /c "chcp 65001 >nul && $prompt >nul 2>nul && set" |
        Where-Object { $_ -match '^([^=]+)=(.*)$' -and $before[$Matches[1]] -cne $Matches[2] } |
        ForEach-Object { if ($_ -match '^PATH=') { $_.Replace($env:PATH, '%PATH%') } else { $_ } }
    [IO.File]::WriteAllLines("$kept.$PID", [string[]]$set)
    Move-Item -LiteralPath "$kept.$PID" -Destination $kept -Force
}
foreach ($line in [IO.File]::ReadAllLines($kept)) {
    if ($line -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2].Replace('%PATH%', $env:PATH) }
}
$tidy = "$vs\VC\Tools\Llvm\x64\bin\clang-tidy.exe"
if ($Analyze -and -not (Test-Path -LiteralPath $tidy)) {
    Write-Output "clang-tidy is not installed: the component 'C++ Clang tools for Windows' of Visual Studio"
    exit 1
}

# File to the lines that differ from the branch point, as pairs of the first and the last.
function Get-ChangedLines {
    $lines = @{}
    foreach ($row in (git -C $repo -c core.quotepath=off diff -U0 --diff-filter=d $base -- src)) {
        if ($row -match '^\+\+\+ b/(.+?)\s*$') {
            $ranges = [Collections.Generic.List[int[]]]::new()
            $lines[[IO.Path]::GetFullPath((Join-Path $repo $Matches[1])).ToLowerInvariant()] = $ranges
        } elseif ($row -match '^@@ -\S+ \+(\d+)(?:,(\d+))? @@') {
            $count = if ($null -ne $Matches[2]) { [int]$Matches[2] } else { 1 }
            if ($count) { $ranges.Add(@([int]$Matches[1], ([int]$Matches[1] + $count - 1))) }
        }
    }
    foreach ($new in (git -C $repo -c core.quotepath=off ls-files --others --exclude-standard -- src)) {
        $lines[[IO.Path]::GetFullPath((Join-Path $repo $new)).ToLowerInvariant()] = [Collections.Generic.List[int[]]]@(, @(1, [int]::MaxValue))
    }
    $lines
}

# What clang-tidy said, once each: on the lines asked for, or everywhere.
function Select-Findings([string[]]$said, $lines) {
    $said | Select-Object -Unique | Where-Object {
        if ($_ -notmatch '^(.+?):(\d+):\d+: (?:warning|error): .* \[[\w.,-]+\]$') { return $false }
        if ($null -eq $lines) { return $true }
        $at = [int]$Matches[2]
        [bool]($lines[[IO.Path]::GetFullPath($Matches[1]).ToLowerInvariant()] | Where-Object { $_ -and $at -ge $_[0] -and $at -le $_[1] })
    }
}

# One ninja at a time, and none beside a measurement.
. (Join-Path $PSScriptRoot "..\qa\stand\StandLocks.ps1")
function Invoke-Locked([scriptblock]$what) {
    $lock = Enter-Lock "ninja" "Check-Compile $repo"
    try { & $what } finally { Exit-Lock $lock }
}

# The compilers of every tree together are as many as the processor has threads: each takes one of these places first.
$places = [Environment]::ProcessorCount
$takePlace = {
    param([int]$count)
    $seats = [Threading.Mutex[]](1..$count | ForEach-Object { [Threading.Mutex]::new($false, "Global\grizzly_compiler_$_") })
    try { $seats[[Threading.WaitHandle]::WaitAny($seats)] }
    catch { $seats[([Threading.AbandonedMutexException]($_.Exception.InnerException ?? $_.Exception)).MutexIndex] }
}

Push-Location $repo
try {
    Invoke-Locked {
        # (Not Get-ChildItem -Recurse -Include with a file among its paths: it walks through the whole tree.)
        $lists = @(git -C $repo ls-files -- CMakeLists.txt cmake '*CMakeLists.txt' '*.cmake') | ForEach-Object { Get-Item -LiteralPath (Join-Path $repo $_) -ErrorAction SilentlyContinue }
        # (A suite of tests is found by its name: no list says that there is a new one.)
        $known = if (Test-Path -LiteralPath $db) { [IO.File]::ReadAllText($db) } else { "" }
        $new = Get-ChildItem -Path (Join-Path $repo "src\tests") -Filter *_tests.cpp -ErrorAction SilentlyContinue | Where-Object { -not $known.Contains($_.Name) }
        if (-not $known -or $new -or ($lists | Where-Object { $_.LastWriteTime -gt (Get-Item $db).LastWriteTime })) {
            $said = & (Join-Path $env:ProgramFiles "CMake\bin\cmake.exe") --preset windows-x64 2>&1
            if ($LASTEXITCODE) { $said | Select-Object -Last 20 | Write-Output; exit 1 }
            (Get-Item $db).LastWriteTime = Get-Date
        }
    }

    # File to command: a batch of files is compiled as one, and each of its files takes the batch's command.
    $commands = @{}
    $batches = @{}
    foreach ($e in (Get-Content -LiteralPath $db -Raw | ConvertFrom-Json)) {
        if ($e.command -notmatch "\\$Configuration\\" -or $e.command -notmatch '\s-c\s') { continue }
        if ($Target -and $e.command -notmatch [regex]::Escape("\$Target.dir\")) { continue }
        $files = if ($e.file -match 'unity_\w+\.\w+$') {
            [regex]::Matches([IO.File]::ReadAllText($e.file), '(?m)^#include "([^"]+)"') | ForEach-Object { $_.Groups[1].Value }
        } else { $e.file }
        foreach ($f in $files) {
            $key = [IO.Path]::GetFullPath($f).ToLowerInvariant()
            if (-not $commands.ContainsKey($key)) { $commands[$key] = $e.command; $batches[$key] = $e.file }
        }
    }

    $work = foreach ($f in $File) {
        $full = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($f)) { $f } else { Join-Path $repo $f }))
        $command = $commands[$full.ToLowerInvariant()]
        if (-not $command) { Write-Host "SKIP $f (no module lists it)"; continue }
        if ($Changed) { $full = [IO.Path]::GetFullPath($batches[$full.ToLowerInvariant()]) }
        [pscustomobject]@{ name = $f; full = $full; command = $command }
    }

    if (-not $work) { Write-Output "nothing was read: no module lists these files"; exit 77 }
    $work = @($work | Group-Object full | ForEach-Object { [pscustomobject]@{ name = $_.Group.name -join ', '; full = $_.Name; command = $_.Group[0].command } })

    # The headers that the build generates for a module, and its precompiled one.
    $headers = @($work | ForEach-Object {
        if ($_.command -match '[\\/](\w+)\.dir[\\/]') { "cmake_object_order_depends_target_$($Matches[1])_$($Configuration.ToUpperInvariant())" }
        if ($_.command -match '/Fp"?([^"]+?)\.pch') { [IO.Path]::GetRelativePath($buildDir, [IO.Path]::GetFullPath("$($Matches[1]).obj", $buildDir)) }
    } | Select-Object -Unique)
    if ($headers) {
        Invoke-Locked {
            # One that was made under another code page names no header, and ninja would keep it whatever changes: it is made again.
            $precompiled = @($headers -match 'cmake_pch')
            $listed = if ($precompiled) { ninja -C $buildDir -f "build-$Configuration.ninja" -t deps @precompiled 2>$null }
            foreach ($line in $listed) {
                if ($line -match '^(.+): #deps 0,') { Remove-Item -LiteralPath (Join-Path $buildDir $Matches[1]) -ErrorAction SilentlyContinue }
            }
            $place = & $takePlace $places
            try { $said = ninja -C $buildDir -f "build-$Configuration.ninja" -j $Jobs @headers 2>&1; $broken = $LASTEXITCODE } finally { $place.ReleaseMutex() }
            if ($broken) {
                Write-Output "FAIL what the files need first"
                $said | Where-Object { $_ -match ': (fatal )?error|: warning |ninja: error' } | Select-Object -First 30 | ForEach-Object { Write-Output "  $_" }
                exit 1
            }
        }
    }

    $out = Join-Path ([IO.Path]::GetTempPath()) ("xr-check-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $takeText = $takePlace.ToString()
    $results = $work | ForEach-Object -ThrottleLimit $Jobs -Parallel {
        $one = $_
        $c = [regex]::Replace($one.command, '\s-c\s+("[^"]+"|\S+)\s*$', " /Zs `"$($one.full)`"")
        $c = [regex]::Replace($c, '\s/Fo\S+', '')
        foreach ($r in $using:Remove) { $c = [regex]::Replace($c, "\s$([regex]::Escape($r))(=\S+)?(?=\s)", ' ') }
        $extra = ($using:Define | ForEach-Object { " -D$_" }) -join ''
        $c = $c -replace '(cl\.exe"?)\s', "`$1 $extra "
        if ($using:Analyze) {
            # The precompiled header is the compiler's own: the header it was made of is read again.
            $c = [regex]::Replace($c, '\s("/(Yu|Fp|Fd)[^"]*"|/(Yu|Fp|Fd)("[^"]*"|\S)+)', '')
            $c = [regex]::Replace($c, '\s/(Zs\s.*$|WX(?=\s)|FS(?=\s)|showIncludes(?=\s))', '')
            $c = [regex]::Replace($c, '^.*?cl\.exe"?\s', "`"$using:tidy`" --quiet `"$($one.full)`" `"--config-file=$using:repo\src\.clang-tidy`" -- --driver-mode=cl ")
        }
        $script = Join-Path $using:out ([guid]::NewGuid().ToString("N") + ".cmd")
        [IO.File]::WriteAllText($script, "@chcp 65001 >nul`r`n@cd /d `"$using:buildDir`"`r`n@$c`r`n", [Text.UTF8Encoding]::new($false))
        $place = & ([scriptblock]::Create($using:takeText)) $using:places
        try { $said = & cmd.exe /d /c $script 2>&1 | ForEach-Object { "$_" }; $code = $LASTEXITCODE } finally { $place.ReleaseMutex() }
        [pscustomobject]@{ name = $one.name; code = $code; said = $said }
        Remove-Item -LiteralPath $script -ErrorAction SilentlyContinue
    }
    Remove-Item -LiteralPath $out -Recurse -Force -ErrorAction SilentlyContinue

    if ($Analyze) {
        $lines = if ($Changed) { Get-ChangedLines }
        $found = @(Select-Findings @($results.said) $lines)
        $found | ForEach-Object { Write-Output "  $($_.Replace("$repo\", ''))" }
        $unread = @($results | Where-Object { $_.said -match ': (fatal )?error: ' })
        foreach ($r in $unread) { Write-Output "NOT READ $($r.name): $(@($r.said -match ': (fatal )?error: ')[0].Replace("$repo\", ''))" }
        Write-Output "$(@($results).Count) analyzed, $($found.Count) findings, $($unread.Count) that clang does not read"
        if ($found -or $unread) { exit 1 }
        exit 0
    }

    $failed = @($results | Where-Object code)
    foreach ($r in $failed) {
        Write-Output "FAIL $($r.name)"
        # A warning is an error of its own number (C2220) and says beside it what it is.
        $errors = @($r.said | Where-Object { $_ -match ': (fatal )?error (?!C2220)|: warning ' } | Select-Object -Unique -First 25)
        if (-not $errors) { $errors = $r.said | Select-Object -Last 15 }
        $errors | ForEach-Object { Write-Output "  $($_.Replace("$repo\", ''))" }
    }
    $names = @($File | ForEach-Object { [regex]::Escape((Split-Path $_ -Leaf)) }) -join '|'
    $own = @($results | ForEach-Object { $_.said | Where-Object { $_ -match "[\\/]($names)\(\d+\): warning" } } | Select-Object -Unique)
    $own | Select-Object -First 20 | ForEach-Object { Write-Output "  $($_.Replace("$repo\", ''))" }
    Write-Output "$(@($results).Count) checked, $($failed.Count) failed"
    if ($failed) { exit 1 }
} finally { Pop-Location }
