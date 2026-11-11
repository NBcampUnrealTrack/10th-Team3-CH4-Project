[CmdletBinding()]
param(
    [string]$EngineRoot = 'C:/Program Files/Epic Games/UE_5.8',
    [string]$PackagedExecutable = '',
    [int]$Port = 24811,
    [int]$TimeoutSeconds = 100
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = Join-Path $repo 'CH4/CH4.uproject'
$executable = $editor
$runtime = 'Editor'
if ($PackagedExecutable)
{
    $executable = (Resolve-Path -LiteralPath $PackagedExecutable).Path
    $runtime = 'Packaged'
}
$report = Join-Path $repo ('CH4/Saved/Automation/Showcase/' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $report -Force | Out-Null
$peers = [System.Collections.Generic.List[object]]::new()

function Start-Peer($Label, $Url)
{
    $log = Join-Path $report "$Label.log"
    $arguments = @("`"$Url`"", '-game', '-nullrhi', '-nosound', '-unattended', '-nop4',
        '-nosteam', '-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL', '-ExecCmds="t.MaxFPS 30"',
        '-ShowcaseFlowSmoke', "-port=$Port", "-abslog=`"$log`"", '-forcelogflush')
    if (!$PackagedExecutable)
    {
        $arguments = @("`"$project`"") + $arguments
    }
    $process = Start-Process $executable -ArgumentList $arguments -WindowStyle Hidden -PassThru
    $peer = [pscustomobject]@{ Process=$process; Log=$log }
    $peers.Add($peer)
    return $peer
}

function Read-Log($Peer)
{
    if (!(Test-Path $Peer.Log)) { return '' }
    $stream = [System.IO.File]::Open($Peer.Log, 'Open', 'Read', 'ReadWrite')
    $reader = [System.IO.StreamReader]::new($stream)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}

function Wait-For([scriptblock]$Condition, $Description)
{
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    do
    {
        foreach ($peer in $peers)
        {
            if ($peer.Process.HasExited) { throw "Process exited: $($peer.Log)" }
            if ((Read-Log $peer) -match 'Fatal error:|Assertion failed:|Ensure condition failed:|Accessed None|Network checksum mismatch')
            {
                throw "Runtime failure: $($peer.Log)"
            }
        }
        if (& $Condition) { return }
        Start-Sleep -Milliseconds 250
    } while ([DateTime]::UtcNow -lt $deadline)
    throw "Timeout: $Description"
}

function Get-PlankLength($Match)
{
    $squaredLength = 0.0
    foreach ($axis in @('X', 'Y', 'Z'))
    {
        $coordinates = @(0.0, 0.0)
        for ($index = 0; $index -lt 2; $index++)
        {
            $coordinate = [regex]::Match($Match.Groups[$index + 1].Value, "$axis=(-?[\d.]+)")
            if ($coordinate.Success)
            {
                $coordinates[$index] = [double]::Parse($coordinate.Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture)
            }
        }
        $squaredLength += [Math]::Pow($coordinates[1] - $coordinates[0], 2)
    }
    return [Math]::Sqrt($squaredLength)
}

try
{
    $hostPeer = Start-Peer 'host' '/Game/Stick_On/TestMaps/Network/L_CoopShowcase?listen'
    Wait-For { (Read-Log $hostPeer) -match 'Players=1 Pawns=1 OwnerChain=1' } 'host ready'
    $clientPeer = Start-Peer 'client' "127.0.0.1:$Port"
    foreach ($peer in $peers)
    {
        Wait-For { (Read-Log $peer) -match 'SHOWCASE Snapshot .*Match=2 Phase=ClearResult' } 'fail / retry / client flare / clear result'
    }
    Wait-For { (Read-Log $clientPeer) -match 'SHOWCASE ResultMenuRestored' } 'result cursor after Esc menu close'
    $hostLog = Read-Log $hostPeer
    $clientLog = Read-Log $clientPeer
    foreach ($peerLog in @($hostLog, $clientLog))
    {
        foreach ($phase in @('Match=1 Phase=InProgress', 'Match=1 Phase=FailResult', 'Match=2 Phase=InProgress', 'Match=2 Phase=ClearCinematic', 'Match=2 Phase=ClearResult'))
        {
            if ($peerLog -notmatch [regex]::Escape($phase)) { throw "Missing phase: $phase" }
        }
        if ($peerLog -notmatch 'NET_GAMEPLAY Bound .*Inventory=1 Interaction=1 GrabPoint=1 HUD=1') { throw 'Missing component/HUD binding' }
        if ($peerLog -notmatch '1 Pocket: Bond Q=1 R=100 Lock=None') { throw 'Initial inventory not observed' }
        $planks = [regex]::Matches($peerLog, 'NET_GAMEPLAY Material .*State=Free Leader=None Joints=0 End0=1 Joined=0 Pos=V\(([^)]*)\) End1=1 Joined=0 Pos=V\(([^)]*)\)')
        if ($planks.Count -lt 6) { throw 'Missing initial/restored plank diagnostics' }
        $initialLength = Get-PlankLength $planks[0]
        foreach ($plank in ($planks | Select-Object -Last 3))
        {
            if ([Math]::Abs((Get-PlankLength $plank) - $initialLength) -gt 0.5)
            {
                throw 'Plank dimensions changed during retry'
            }
        }
    }
    if ([regex]::Matches($hostLog, 'SHOWCASE StartingItems .*Requested=1 Added=1').Count -ne 4) { throw 'Expected actual starting items for 2 players in 2 matches' }
    if ($hostLog -notmatch 'SHOWCASE Reset Fixtures=12') { throw 'Fixture reset was not performed' }
    if ($hostLog -notmatch 'SHOWCASE Flare .*Success=1 Match=2') { throw 'Server did not accept the flare' }
    $hostResult = [regex]::Matches($hostLog, 'SHOWCASE Snapshot Role=Host Match=2 Phase=ClearResult .*Clear=([\d.]+) Alive=2') | Select-Object -Last 1
    $clientResult = [regex]::Matches($clientLog, 'SHOWCASE Snapshot Role=Client Match=2 Phase=ClearResult .*Clear=([\d.]+) Alive=2') | Select-Object -Last 1
    if (!$hostResult -or !$clientResult -or [Math]::Abs([double]$hostResult.Groups[1].Value - [double]$clientResult.Groups[1].Value) -gt 0.1) { throw 'Clear results did not converge' }
    $result = [pscustomobject]@{ Status='PASS'; Runtime=$runtime; Scope='NULL OSS: readiness, actual starting inventory, failure, retry/reset, client flare RPC, replicated clear result'; PlankDimensionsPreserved=$true; ResultMenuCursorRestored=$true; SteamAndManualPlay='NOT TESTED'; ClearTime=[double]$clientResult.Groups[1].Value }
    $result | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $report 'results.json')
    Write-Output "PASS: $report"
}
catch
{
    [pscustomobject]@{ Status='FAIL'; Error=$_.Exception.Message } | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $report 'results.json')
    throw
}
finally
{
    foreach ($peer in $peers)
    {
        if (!$peer.Process.HasExited) { Stop-Process -Id $peer.Process.Id -Force }
    }
}
