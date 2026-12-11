# Builds The Grove's native helpers into build\trees: with the x64 MSVC toolchain grove_accel.dll (the add-on's shade on
# every core, grove_accel.py) and grove_grow.exe (the native grower, grow.py); with Go grove_convert.exe (the converter,
# tools\trees\grove\convert, build_grown.py).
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
# AVX for the rays' boxes, eight at once; it brings no fused multiply-add, so no result rounds otherwise.
$flags = '/nologo /O2 /Oi /fp:precise /arch:AVX /std:c++17 /EHsc /MT /W3'
$targets = @(
    @{ Source = 'grove_accel.cpp'; Output = 'grove_accel.dll'; Kind = '/LD' },
    @{ Source = 'grove_grow.cpp'; Output = 'grove_grow.exe'; Kind = '' }
)
foreach ($t in $targets) {
    $src = Join-Path $here $t.Source
    $bin = Join-Path $out $t.Output
    $obj = Join-Path $out ([IO.Path]::ChangeExtension($t.Output, '.obj'))
    $cmd = "set VSLANG=1033 && call `"$prompt`" -arch=x64 -host_arch=x64 >nul && cl $flags $($t.Kind) `"$src`" /Fo`"$obj`" /Fe`"$bin`" /link /NOLOGO"
    $log = & cmd.exe /d /s /c $cmd 2>&1
    if ($LASTEXITCODE -ne 0) {
        $log | Where-Object { $_ -match 'error|warning' } | Select-Object -First 30 | ForEach-Object { Write-Host $_ }
        throw "$($t.Output) failed to build ($LASTEXITCODE)."
    }
    foreach ($ext in '.obj', '.lib', '.exp') {
        Remove-Item ([IO.Path]::ChangeExtension($bin, $ext)) -ErrorAction SilentlyContinue
    }
    "built $bin"
}
$convert = Join-Path $out 'grove_convert.exe'
Push-Location (Join-Path $here '..\convert')
try {
    & go build -trimpath -o $convert .
    if ($LASTEXITCODE -ne 0) { throw "grove_convert.exe failed to build ($LASTEXITCODE)." }
} finally {
    Pop-Location
}
"built $convert"
