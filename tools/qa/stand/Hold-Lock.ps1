# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# Holds a lock of the stand for a program that is no PowerShell: says "held" when it has it and lets go when its input ends.
param([Parameter(Mandatory)][ValidateSet('ninja', 'stand')][string]$Name, [string]$Tag = 'tools/check.py')

. "$PSScriptRoot\StandLocks.ps1"
$lock = Enter-Lock $Name $Tag
try {
    [Console]::Out.WriteLine('held')
    [Console]::Out.Flush()
    $null = [Console]::In.ReadToEnd()
}
finally { Exit-Lock $lock }
