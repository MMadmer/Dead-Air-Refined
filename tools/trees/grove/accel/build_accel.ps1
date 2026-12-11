# Builds grove_accel.dll (The Grove's shade on every core) into build\trees with the x64 MSVC toolchain.
#   pwsh -NoProfile -File tools\trees\grove\accel\build_accel.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$repo = Resolve-Path (Join-Path $here '..\..\..\..')
$out = Join-Path $repo 'build\trees'
New-Item -ItemType Directory -Force $out | Out-Null
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'A Visual Studio installation with the x64 C++ toolchain is required.' }
$prompt = Join-Path $vs 'Common7\Tools\VsDevCmd.bat'
$src = Join-Path $here 'grove_accel.cpp'
$dll = Join-Path $out 'grove_accel.dll'
$obj = Join-Path $out 'grove_accel.obj'
$cmd = "call `"$prompt`" -arch=x64 -host_arch=x64 >nul && cl /nologo /O2 /Oi /fp:precise /std:c++17 /EHsc /MT /LD `"$src`" /Fo`"$obj`" /Fe`"$dll`" /link /NOLOGO >nul"
& cmd.exe /d /s /c $cmd
if ($LASTEXITCODE -ne 0) { throw "grove_accel.dll failed to build ($LASTEXITCODE)." }
Remove-Item (Join-Path $out 'grove_accel.obj'), (Join-Path $out 'grove_accel.lib'), (Join-Path $out 'grove_accel.exp') -ErrorAction SilentlyContinue
"built $dll"
