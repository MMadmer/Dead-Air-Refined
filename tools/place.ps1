# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# The path of a place of this machine, or of a folder below it (tools\places.py):
#
#   [string]$Rig = (& "$PSScriptRoot\..\place.ps1" rig)
#   [string]$Out = (& "$PSScriptRoot\..\place.ps1" runs 'stand\qa')
param([Parameter(Mandatory)][string]$Name, [string]$Below = '')

$ErrorActionPreference = 'Stop'
# As JSON: what a program prints is read in the console's code page, which has not every letter a folder's name may have.
$says = & python (Join-Path $PSScriptRoot 'places.py') --json $Name @($Below | Where-Object { $_ }) 2>&1
if ($LASTEXITCODE -ne 0) { throw "$says" }
return "$says" | ConvertFrom-Json
