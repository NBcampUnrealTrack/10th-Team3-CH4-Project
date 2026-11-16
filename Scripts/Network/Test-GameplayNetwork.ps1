[CmdletBinding()]
param(
    [string]$EngineRoot = 'C:/Program Files/Epic Games/UE_5.8',
    [int]$Port = 24777,
    [int]$TimeoutSeconds = 80,
    [ValidateSet('HostInventory', 'ClientInventory', 'PickupRace', 'HostSupport', 'ClientSupport')]
    [string[]]$Scenarios = @('HostInventory', 'ClientInventory', 'PickupRace', 'HostSupport', 'ClientSupport')
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = Join-Path $repo 'CH4/CH4.uproject'
$report = Join-Path $repo ('CH4/Saved/Automation/GameplayNetwork/' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $report -Force | Out-Null
$peers = [System.Collections.Generic.List[object]]::new()
$results = [System.Collections.Generic.List[object]]::new()
function Start-Peer($Label, $Url, $Options)
{
    $log = Join-Path $report "$Label.log"
    $arguments = @("`"$project`"", "`"$Url`"", '-game', '-nullrhi', '-nosound', '-unattended', '-nop4',
        '-nosteam', '-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL', '-ExecCmds="t.MaxFPS 60"',
        "-port=$Port", "-abslog=`"$log`"", '-forcelogflush') + $Options
    $process = Start-Process $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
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
        foreach ($runningPeer in $peers)
        {
            if ($runningPeer.Process.HasExited) { throw "Process exited: $($runningPeer.Log)" }
            if ((Read-Log $runningPeer) -match 'Fatal error:|Assertion failed:|Ensure condition failed:|Accessed None|Network checksum mismatch|NET_GAMEPLAY FixturePosition failed')
            {
                throw "Engine/runtime failure: $($runningPeer.Log)"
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
try
{
    foreach ($scenario in $Scenarios)
    {
        Write-Output "RUN: $scenario"
        $hostOptions = @('-NetworkTestPeer=PeerA')
        $clientOptions = @('-NetworkTestPeer=PeerB')
        $isJoin = $scenario -in @('HostSupport', 'ClientSupport')
        if ($isJoin)
        {
            $supportRole = if ($scenario -eq 'HostSupport') { 'Host' } else { 'Client' }
            $hostOptions += @('-NetworkGameplayJoinSmoke', "-NetworkGameplaySupport=$supportRole")
            $clientOptions += @('-NetworkGameplayJoinSmoke', "-NetworkGameplaySupport=$supportRole")
        }
        else
        {
            if ($scenario -ne 'ClientInventory') { $hostOptions += '-NetworkGameplaySmoke' }
            if ($scenario -ne 'HostInventory') { $clientOptions += '-NetworkGameplaySmoke' }
        }
        $hostPeer = Start-Peer "$scenario-host" '/Game/Project/Tests/Network/L_NetworkGameplay?listen' $hostOptions
        Wait-For { (Read-Log $hostPeer) -match 'Players=1 Pawns=1 OwnerChain=1' } 'host initialized'
        $clientPeer = Start-Peer "$scenario-client" "127.0.0.1:$Port" $clientOptions
        foreach ($peer in @($hostPeer, $clientPeer))
        {
            Wait-For { (Read-Log $peer) -match 'NET_GAMEPLAY Bound .*Inventory=1 Interaction=1 GrabPoint=1 HUD=1' } 'real components and HUD bound'
            Wait-For { (Read-Log $peer) -match 'MATCH_NET .*Phase=InProgress .*Ready=2 Required=2' } 'match start replicated'
        }
        if ($isJoin)
        {
            foreach ($peer in @($hostPeer, $clientPeer))
            {
                Wait-For { (Read-Log $peer) -match 'NET_GAMEPLAY JoinSmokeFinished' } 'carry/support/cancel/join sequence complete'
                $peerLog = Read-Log $peer
                foreach ($state in @('Carried', 'Supported', 'Cantilever'))
                {
                    if ($peerLog -notmatch "NET_GAMEPLAY Material .*State=$state ") { throw "Missing observed material state: $state" }
                }
                if ($peerLog -notmatch 'NET_GAMEPLAY Material .*State=Cantilever .*Joints=1') { throw 'Completed joint not replicated' }
                $finalTotals = [regex]::Matches($peerLog, 'NET_GAMEPLAY Totals View=\w+ BondQ=(\d+) BondR=(\d+) Locks=(\d+)') | Select-Object -Last 1
                if (!$finalTotals -or $finalTotals.Value -notmatch 'BondQ=6 BondR=575 Locks=0') { throw 'Join cost/lock cleanup did not converge' }
            }
            $joiningPeer = if ($scenario -eq 'HostSupport') { $clientPeer } else { $hostPeer }
            $joiningLog = Read-Log $joiningPeer
            $cancelled = [regex]::Match($joiningLog, '(?s)NET_GAMEPLAY Request Player=\d+ Action=Cancel(?<after>.*?)NET_GAMEPLAY Request Player=\d+ Action=Begin')
            if (!$cancelled.Success -or $cancelled.Groups['after'].Value -notmatch 'Bond Q=1 R=100 Lock=None') { throw 'Cancel consumed material or retained lock' }
            if ($joiningLog -notmatch 'Bond Q=1 R=100 Lock=Work' -or $joiningLog -notmatch 'Bond Q=1 R=75 Lock=None') { throw 'Missing work lock or completed consumption' }
            $results.Add([pscustomobject]@{Scenario=$scenario; Status='PASS'; BondQuantity=6; BondRemaining=575; Joints=1})
            Write-Output "PASS: $scenario"
            Stop-Peers
            continue
        }
        $activePeers = if ($scenario -eq 'HostInventory') { @($hostPeer) } elseif ($scenario -eq 'ClientInventory') { @($clientPeer) } else { @($hostPeer, $clientPeer) }
        foreach ($peer in $activePeers)
        {
            Wait-For { (Read-Log $peer) -match 'NET_GAMEPLAY SmokeFinished' } 'inventory request sequence complete'
        }
        $hostLog = Read-Log $hostPeer
        $clientLog = Read-Log $clientPeer
        $serverPockets = [regex]::Matches($hostLog, 'NET_GAMEPLAY Snapshot View=Server Player=(\d+) 1 Pocket: Bond Q=1 R=100 Lock=None')
        $serverBags = [regex]::Matches($hostLog, 'NET_GAMEPLAY Snapshot View=Server Player=(\d+) 3 Bag: Bond Q=1 R=100 Lock=None')
        if (!$serverPockets.Count -or !$serverBags.Count) { throw 'Pickup or transfer never reached server state' }
        if ($scenario -ne 'PickupRace')
        {
            $activeLog = Read-Log $activePeers[0]
            if ($activeLog -notmatch '3 Bag: Bond Q=1 R=100 Lock=None' -or $activeLog -notmatch 'NET_GAMEPLAY Drop Source=2')
            {
                throw 'Owning peer did not observe backpack transfer/drop'
            }
            $lastPocket = [regex]::Matches($activeLog, 'NET_GAMEPLAY Snapshot View=\w+ Player=\d+ 1 Pocket: [^\r\n]+') | Select-Object -Last 1
            if (!$lastPocket -or $lastPocket.Value -notmatch 'Bond Q=1 R=100 Lock=None') { throw 'Repick did not restore pocket contents' }
        }
        $totals = [regex]::Matches($hostLog, 'NET_GAMEPLAY Totals View=Server BondQ=(\d+) BondR=(\d+) Locks=(\d+)')
        if (!$totals.Count) { throw 'Missing authoritative totals' }
        foreach ($total in $totals)
        {
            if ($total.Groups[1].Value -ne '6' -or $total.Groups[2].Value -ne '600') { throw "Conservation failure: $($total.Value)" }
        }
        if ($totals[$totals.Count - 1].Groups[3].Value -ne '0') { throw 'Slot lock remains after request sequence' }
        if ($clientLog -notmatch 'NET_GAMEPLAY Totals View=Client BondQ=6 BondR=600 Locks=0') { throw 'Client never observed conserved total' }
        $results.Add([pscustomobject]@{Scenario=$scenario; Status='PASS'; BondQuantity=6; BondRemaining=600})
        Write-Output "PASS: $scenario"
        Stop-Peers
    }
}
catch
{
    $results.Add([pscustomobject]@{Scenario='Runner'; Status='FAIL'; Error=$_.Exception.Message})
    throw
}
finally
{
    Stop-Peers
    $results | ConvertTo-Json | Set-Content (Join-Path $report 'results.json') -Encoding UTF8
    Write-Output "Report: $report"
}
