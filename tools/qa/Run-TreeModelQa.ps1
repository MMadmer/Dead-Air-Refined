# The check of one tree species on the rig in one command: the cost and the pictures of its models at the working
# tree's overlay, again at a baseline overlay when one is given, and with the season pinned to autumn.
#
#   tools\qa\Run-TreeModelQa.ps1 -Species que_rob -Baseline 'D:\Games\Dead Air\_work\trees-st9\baseline-overlay'
#
# Every run goes through Run-WaterQa.ps1 (scenario tools\qa\water\tree_look.lua); the report is
# tools\qa\trees\tree_model_report.py. The exit code is the report's budget check over the working tree's runs.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Species,
    [string]$Out = "D:\Games\Dead Air\_work\trees-qa",
    # A gamedata overlay (shaders and top-level configs) to compare the working tree with.
    [string]$Baseline = "",
    # Only a rig below a folder named _qa is accepted; the default is Run-WaterQa.ps1's own.
    [string]$Rig = ""
)

$ErrorActionPreference = "Stop"
$waterQa = Join-Path $PSScriptRoot "Run-WaterQa.ps1"
$report = Join-Path $PSScriptRoot "trees\tree_model_report.py"

$rigPath = if ($Rig) { $Rig } else { "D:\Games\Dead Air\_qa\lightdiag" }
$rigFull = [IO.Path]::GetFullPath($rigPath)
if (@($rigFull -split '[\\/]' | Select-Object -SkipLast 1) -notcontains "_qa") {
    throw "The rig '$rigFull' is not below a folder named _qa."
}
if ($Baseline -and -not (Test-Path -LiteralPath $Baseline -PathType Container)) {
    throw "The baseline overlay '$Baseline' is not a folder."
}

# The plan of a run: <metres forward>|<console command>|..., one step per ';'.
# A plan's first step is taken while the level still warms up: the report does not judge it.
$plan = '25;25;25|r__dbg_trees 512;25|r__dbg_trees 0|r__trees 0;0|r__trees 1;60;150'
$seasonPlan = '0|qa_season_pin 285;0|qa_season_pin 285;25|qa_season_pin 285;60|qa_season_pin 285'

$preCommands = @("r__trees_species_pin $Species")

# A run takes about 12 seconds a step and 80 seconds of loading.
function Invoke-TreeRun([string]$Name, [string]$Steps, [string]$Overlay) {
    $run = @{
        Name            = $Name
        Scenario        = "tree_look"
        Save            = "trees"
        KeepShaderCache = $true
        Seconds         = 80 + 12 * ($Steps -split ';').Count
        ExtraArgs       = "-r6"
        Out             = $Out
        PreCommands     = $preCommands
        Globals         = "qa_tree_plan = `"$Steps`""
    }
    if ($Rig) { $run.Rig = $Rig }
    if ($Overlay) { $run.Overlay = $Overlay }
    & $waterQa @run
}

function Invoke-TreeReport([string[]]$Folders, [string[]]$More) {
    & python -I $report @Folders @More | Out-Host
    return $LASTEXITCODE
}

$disabled = Join-Path $rigFull "modules\disabled.ltx"
$hadModules = Test-Path -LiteralPath (Split-Path $disabled)
$hadDisabled = Test-Path -LiteralPath $disabled
$disabledBytes = if ($hadDisabled) { [IO.File]::ReadAllBytes($disabled) }
$work = Join-Path $Out "$Species-work"
$base = Join-Path $Out "$Species-base"
$season = Join-Path $Out "$Species-season"

try {
    # The test module is not part of the game under check.
    New-Item -ItemType Directory -Force -Path (Split-Path $disabled) | Out-Null
    Set-Content -LiteralPath $disabled -Value "test" -Encoding ASCII

    Invoke-TreeRun "$Species-work" $plan ""
    if ($Baseline) { Invoke-TreeRun "$Species-base" $plan $Baseline }
    Invoke-TreeRun "$Species-season" $seasonPlan ""
}
finally {
    if ($hadDisabled) { [IO.File]::WriteAllBytes($disabled, $disabledBytes) }
    else { Remove-Item -LiteralPath $disabled -Force -ErrorAction SilentlyContinue }
    if (-not $hadModules -and -not (Get-ChildItem -LiteralPath (Split-Path $disabled) -Force)) {
        Remove-Item -LiteralPath (Split-Path $disabled) -Force
    }
}

$budget = Invoke-TreeReport @($work, $season) @("--budget")
if ($Baseline) {
    [void](Invoke-TreeReport @($work, $base) @("--sheet", (Join-Path $Out "$Species-compare.png")))
}
[void](Invoke-TreeReport @($season) @("--sheet", (Join-Path $Out "$Species-season.png")))
exit $budget
