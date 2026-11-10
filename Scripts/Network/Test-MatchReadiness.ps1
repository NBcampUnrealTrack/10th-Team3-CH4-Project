[CmdletBinding()]
param(
    [string]$EngineRoot = 'C:/Program Files/Epic Games/UE_5.8',
    [int]$Port = 22777,
    [int]$TimeoutSeconds = 90
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = Join-Path $repo 'CH4/CH4.uproject'
$report = Join-Path $repo ('CH4/Saved/Automation/MatchReadiness/' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $report -Force | Out-Null
$peers = [System.Collections.Generic.List[object]]::new()
$results = [System.Collections.Generic.List[object]]::new()
function Start-Peer($Label, $Url, $Options = @())
{
    $log = Join-Path $report "$Label.log"
    $arguments = @("`"$project`"", "`"$Url`"", '-game', '-nullrhi', '-nosound', '-unattended', '-nop4',
        '-nosteam', '-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL', '-ExecCmds="t.MaxFPS 60"',
        "-port=$Port", "-abslog=`"$log`"", '-forcelogflush') + $Options
    $process = Start-Process $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
    $peer = [pscustomobject]@{ Process = $process; Log = $log }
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
            if ((Read-Log $peer) -match 'Fatal error:|Assertion failed:|Ensure condition failed:')
            {
                throw "Engine failure: $($peer.Log)"
            }
        }
        if (& $Condition) { return }
        Start-Sleep -Milliseconds 250
    } while ([DateTime]::UtcNow -lt $deadline)
    throw "Timeout: $Description"
}
function Stop-Peers
{
    foreach ($peer in $peers)
    {
        if (!$peer.Process.HasExited) { Stop-Process -Id $peer.Process.Id -Force }
    }
    $peers.Clear()
}
function Latest-Match($Peer)
{
    $snapshots = [regex]::Matches((Read-Log $Peer), 'MATCH_NET[^\r\n]+')
    if ($snapshots.Count) { return $snapshots[$snapshots.Count - 1].Value }
    return ''
}
try
{
    foreach ($scenario in @('A-host', 'B-host', 'DisconnectBeforeReady'))
    {
        Write-Output "RUN: $scenario"
        $hostName = if ($scenario -eq 'B-host') { 'PeerB' } else { 'PeerA' }
        $clientName = if ($hostName -eq 'PeerA') { 'PeerB' } else { 'PeerA' }
        $hostPeer = Start-Peer "$scenario-host" '/Game/Stick_On/TestMaps/Player_Test/L_TestPlayer?listen' @("-NetworkTestPeer=$hostName", '-NetworkTestReadyBurst=10')
        Wait-For { (Read-Log $hostPeer) -match 'Players=1 Pawns=1 OwnerChain=1' } 'host pawn before start'
        if ((Read-Log $hostPeer) -match 'Match 1 started|MATCH_NET .*Phase=InProgress') { throw 'Started with one player' }
        $options = @("-NetworkTestPeer=$clientName", '-NetworkTestReadyDelay=3', '-NetworkTestReadyBurst=10', '-NetworkTestInvalidReady')
        if ($scenario -eq 'DisconnectBeforeReady') { $options += '-NetworkTestDisconnectBeforeReady' }
        $client = Start-Peer "$scenario-client" "127.0.0.1:$Port" $options
        Wait-For { (Read-Log $client) -match 'Players=2 Pawns=2 OwnerChain=1' } 'both pawn ownership chains'
        if ($scenario -eq 'DisconnectBeforeReady')
        {
            Wait-For { (Read-Log $hostPeer) -match 'MATCH_NET .*Players=2' } 'two participants before disconnect'
            Wait-For { (Latest-Match $hostPeer) -match 'Players=1 Ready=0 Required=2' } 'readiness invalidated on disconnect'
            if ((Read-Log $hostPeer) -match 'Match 1 started') { throw 'Started before departing client ready' }
            $replacement = Start-Peer "$scenario-replacement" "127.0.0.1:$Port" @('-NetworkTestPeer=PeerB')
            $client = $replacement
        }
        foreach ($peer in @($hostPeer, $client))
        {
            Wait-For {
                (Read-Log $peer) -match 'MATCH_NET Match=1 Phase=InProgress .*Ready=2 Required=2 Start=([0-9.]+)' -and
                (Read-Log $peer) -match 'PlayerMovementGate Enabled=1 Pawn=BP_SOPlayerCharacter_C'
            } 'replicated match start and unlocked movement'
        }
        $hostLog = Read-Log $hostPeer
        if ([regex]::Matches($hostLog, 'Match 1 started').Count -ne 1) { throw 'Start must occur exactly once' }
        if ([regex]::Matches($hostLog, 'gets \d+ bonds').Count -ne 2) { throw 'Starting-item notification must occur once per player' }
        if ($scenario -ne 'DisconnectBeforeReady' -and [regex]::Matches($hostLog, 'MATCH_READY Rejected').Count -lt 3) { throw 'Invalid ready requests were not rejected' }
        $pattern = 'MATCH_NET Match=1 Phase=InProgress .*Start=([0-9.]+)'
        $hostStart = [regex]::Match($hostLog, $pattern).Groups[1].Value
        $clientStart = [regex]::Match((Read-Log $client), $pattern).Groups[1].Value
        if ($hostStart -ne $clientStart) { throw 'Replicated start times differ' }
        $results.Add([pscustomobject]@{ Scenario=$scenario; Status='PASS'; Start=$hostStart })
        Write-Output "PASS: $scenario"
        Stop-Peers
    }
}
catch
{
    $results.Add([pscustomobject]@{ Scenario='Runner'; Status='FAIL'; Error=$_.Exception.Message })
    throw
}
finally
{
    Stop-Peers
    $results | ConvertTo-Json | Set-Content (Join-Path $report 'results.json') -Encoding UTF8
    Write-Output "Report: $report"
}
