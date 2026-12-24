<#
.SYNOPSIS
Builds DeadAirUpdater.exe, the program that applies an update and fetches content outside the game.

It stands alone: the installer runs it out of its temporary folder and the updater runs it from the
update cache, where none of the game's libraries are. So everything in it is compiled here against
the static CRT: the network module and the content system's shared core (src\xrNet, src\xrContentSync,
which depend on nothing but the standard library and the OS by design), the pieces of zlib and minizip that read an archive and
the Zstandard decoder.
#>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Out)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$work = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($Out))) "updater"
$sync = "AssetClient", "ContentChunks", "ContentCommit", "ContentDownload", "ContentManifest", "ContentResolver", "ContentState",
    "ImagePatch", "RangeStore", "UpdateJournal", "UpdatePack" | ForEach-Object { "src\xrContentSync\$_.cpp" }
$net = "Client", "CryptoCng", "Encoding", "Hash", "Url", "WinHttpTransport" | ForEach-Object { "src\xrNet\$_.cpp" }
$zlib = "adler32.c", "crc32.c", "inflate.c", "inffast.c", "inftrees.c", "zutil.c", "contrib\minizip\ioapi.c",
    "contrib\minizip\iowin32.c", "contrib\minizip\unzip.c" | ForEach-Object { "Externals\zlib\$_" }
$zstd = Get-ChildItem -Path (Join-Path $root "Externals\zstd\common"), (Join-Path $root "Externals\zstd\decompress") -Filter *.c |
    ForEach-Object { $_.FullName.Substring($root.Length + 1) }

# Third-party C is compiled without /WX: its warnings are not ours to fix, and the files are pinned.
$own = "/O2 /EHsc /std:c++23 /utf-8 /W4 /WX /DZLIB_WINAPI /I src /I Externals\zlib /I Externals\zstd"
$system = "/D_WIN32_WINNT=0x0A00 /DNOMINMAX /DWIN32_LEAN_AND_MEAN"
$groups = [ordered]@{
    zlib = "/O2 /W3 /TC /DZLIB_WINAPI /D_CRT_SECURE_NO_WARNINGS /I Externals\zlib", $zlib
    zstd = "/O2 /W3 /TC /DZSTD_DISABLE_ASM=1 /DZSTD_LEGACY_SUPPORT=0 /DXXH_NAMESPACE=ZSTD_ /D_CRT_SECURE_NO_WARNINGS /I Externals\zstd", $zstd
    net = "$own $system", $net
    sync = "$own $system", $sync
    main = $own, @("packaging\dead-air-x64\installer\DeadAirUpdater.cpp")
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio with the x64 C++ toolchain is required." }

# A script rather than one command line, which has a limit of 8191 characters.
$lines = @("@echo off", "call `"$vs\Common7\Tools\VsDevCmd.bat`" -arch=x64 -host_arch=x64 >nul", "cd /d `"$root`"")
foreach ($name in $groups.Keys) {
    $folder = Join-Path $work $name
    if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $options, $sources = $groups[$name]
    $list = Join-Path $folder "sources.rsp"
    [IO.File]::WriteAllLines($list, [string[]]($sources | ForEach-Object { "`"$_`"" }))
    $lines += "cl.exe /nologo /c /MP /MT /DUNICODE /D_UNICODE $options /Fo`"$folder\\`" @`"$list`" || exit /b 1"
}
$objects = ($groups.Keys | ForEach-Object { "`"$work\$_\*.obj`"" }) -join " "
$lines += "link.exe /nologo /OUT:`"$Out`" /SUBSYSTEM:WINDOWS $objects bcrypt.lib shell32.lib user32.lib winhttp.lib || exit /b 1"
$lines += "dumpbin.exe /nologo /dependents `"$Out`""
$script = Join-Path $work "build.cmd"
[IO.File]::WriteAllLines($script, [string[]]$lines)
$output = & $script
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $Out)) {
    throw "The updater did not build:`n$($output -join "`n")"
}

# Checked rather than assumed: a program that needs the CRT the game ships dies in a temporary folder
# before it can write a result, which the wizard can only report as "interrupted".
$crt = @($output | Where-Object { $_ -match '(?i)\b(vcruntime|msvcp|concrt|vccorlib)[0-9_a-z]*\.dll' } | ForEach-Object Trim)
if ($crt) { throw "DeadAirUpdater.exe imports the dynamic CRT ($($crt -join ', ')); it must link the static one." }
Remove-Item -LiteralPath $work -Recurse -Force
