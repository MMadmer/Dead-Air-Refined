# One line per stand run: FPS, busy GPU clock/power, VRAM peak, the mean of every [gpu] field, and
# the distinct [preset] lines (tools\qa\stand\StandRunStats.ps1).
#
#   tools\qa\stand\Show-StandRuns.ps1 core-g0-pedro-a core-g0-pedro-b
[CmdletBinding(PositionalBinding = $false)]
param(
    [Parameter(Mandatory, ValueFromRemainingArguments)][string[]]$Names,
    [string]$Dir = (& "$PSScriptRoot\..\..\place.ps1" runs 'stand\qa')
)
. (Join-Path $PSScriptRoot 'StandRunStats.ps1')
$all = foreach ($n in $Names | ForEach-Object { $_ -split ',' } | Where-Object { $_ }) { Get-StandRunStats (Join-Path $Dir $n) }
$all | ForEach-Object { Format-StandRunStats $_ }
$all | Where-Object preset | ForEach-Object preset | Sort-Object -Unique | ForEach-Object { "[preset] $_" }
