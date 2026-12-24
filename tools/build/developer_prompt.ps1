# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# Prints the batch command that opens the x64 environment of the compiler this program is built with: the toolset that
# tools\build\toolset.txt names, on this machine and on the runners alike. For a line of cmd:
#
#   $prompt = & "$PSScriptRoot\developer_prompt.ps1"
#   cmd /d /s /c "$prompt >nul && cl.exe ..."
$ErrorActionPreference = "Stop"
$toolset = (Get-Content -LiteralPath (Join-Path $PSScriptRoot "toolset.txt") -TotalCount 1).Trim()
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path -LiteralPath $vswhere)) { throw "Visual Studio is not installed." }

$studio = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $studio) { throw "Visual Studio has no x64 C++ toolchain: the workload 'Desktop development with C++'." }
if (-not (Test-Path "$studio\VC\Tools\MSVC\$toolset*\bin\Hostx64\x64\cl.exe")) {
    throw "Visual Studio in $studio has no MSVC toolset ${toolset}: tools\build\toolset.txt names the one this program is built with."
}
"call `"$studio\Common7\Tools\VsDevCmd.bat`" -arch=x64 -host_arch=x64 -vcvars_ver=$toolset"
