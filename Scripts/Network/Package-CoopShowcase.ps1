[CmdletBinding()]
param([string]$EngineRoot = 'C:/Program Files/Epic Games/UE_5.8')
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$project = Join-Path $repo 'CH4/CH4.uproject'
$archive = Join-Path $repo ('CH4/Saved/Packages/CoopShowcase/' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
$uat = Join-Path $EngineRoot 'Engine/Build/BatchFiles/RunUAT.bat'
& $uat BuildCookRun "-project=$project" -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -iostore -archive "-archivedirectory=$archive" '-map=/Game/Project/Tests/Network/L_NetworkMenu+/Game/Stick_On/TestMaps/Network/L_CoopShowcase' -unattended -utf8output -nocompileeditor
if ($LASTEXITCODE -ne 0) { throw "Packaging failed: $LASTEXITCODE" }
$manifest = [ordered]@{
    PackagedAt=(Get-Date -Format o)
    Head=(& git -C $repo rev-parse HEAD)
    WorkingTreeChangesIncluded=$true
    Map='/Game/Stick_On/TestMaps/Network/L_CoopShowcase'
    Instruction='Copy this entire Windows package to both PCs. Do not mix DLLs or Content from another build.'
}
$manifest | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $archive 'ShowcaseBuild.json')
Write-Output "PACKAGE: $archive"
