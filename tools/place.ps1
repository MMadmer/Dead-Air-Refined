# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# The path of a place of this machine, or of a folder below it (tools\places.py):
#
#   [string]$Rig = (& "$PSScriptRoot\..\place.ps1" rig)
#   [string]$Out = (& "$PSScriptRoot\..\place.ps1" runs 'stand\qa')
param([Parameter(Mandatory)][string]$Name, [string]$Below = '')

$ErrorActionPreference = 'Stop'
$says = & python (Join-Path $PSScriptRoot 'places.py') $Name @($Below ? $Below : @()) 2>&1
if ($LASTEXITCODE -ne 0) { throw "$says" }
return "$says"
