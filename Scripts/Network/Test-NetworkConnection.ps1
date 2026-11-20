[CmdletBinding()]
param(
    [string]$EngineRoot = 'C:/Program Files/Epic Games/UE_5.8',
    [ValidateRange(1024, 65533)][int]$Port = 17777,
    [ValidateRange(15, 300)][int]$TimeoutSeconds = 90,
    [switch]$Readiness,
    [switch]$Authority,
    [switch]$PlayerCharacter
)

# Real listen-server + client processes. Requires a built editor and generated map.
# NullRHI verifies connections/replication only, not rendering or input feel.
$ErrorActionPreference = 'Stop'
if ($PlayerCharacter -and ($Readiness -or $Authority))
{
    throw '-PlayerCharacter supports connection tests only.'
}
if ($Readiness -and $Authority)
{
    throw 'Choose either -Readiness or -Authority.'
}
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$projectFile = Join-Path $repoRoot 'CH4/CH4.uproject'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$mapFile = Join-Path $repoRoot 'CH4/Content/Project/Tests/Network/L_NetworkTest.umap'
$testMap = '/Game/Project/Tests/Network/L_NetworkTest'
if ($PlayerCharacter)
{
    $testMap = '/Game/Stick_On/TestMaps/Player_Test/L_TestPlayer?game=/Game/Project/Tests/Network/BP_NetworkPlayerTestGameMode.BP_NetworkPlayerTestGameMode_C'
    $mapFile = Join-Path $repoRoot 'CH4/Content/Stick_On/TestMaps/Player_Test/L_TestPlayer.umap'
}
if (-not (Test-Path $editor) -or -not (Test-Path $mapFile))
{
    throw 'Editor or network test map missing. Build CH4Editor and generate the map first.'
}
$runId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
$resultDir = Join-Path $repoRoot "CH4/Saved/Automation/NetworkConnection/$runId"
New-Item -ItemType Directory -Path $resultDir -Force | Out-Null
$ownedProcesses = [System.Collections.Generic.List[System.Diagnostics.Process]]::new()
$results = [System.Collections.Generic.List[object]]::new()

function Start-Peer([string]$Label, [string]$Url, [int]$ListenPort, [string[]]$Options = @())
{
    $logFile = Join-Path $resultDir "$Label.log"
    $arguments = @(
        ('"{0}"' -f $projectFile), ('"{0}"' -f $Url), '-game', '-nullrhi',
        '-nosound', '-unattended', '-nop4', '-nosplash', '-NoVSync',
        '-nosteam', '-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL',
        '-log', '-forcelogflush', ('-abslog="{0}"' -f $logFile), "-port=$ListenPort"
    )
    if ($Url -notmatch '\?Name=(PeerA|PeerB|Overflow)')
    {
        throw 'Missing test peer identity.'
    }
    $peerName = $Matches[1]
    $arguments += "-NetworkTestPeer=$peerName"
    $arguments += $Options
    $process = Start-Process -FilePath $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
    $ownedProcesses.Add($process)
    return [pscustomobject]@{ Label = $Label; Process = $process; Log = $logFile; Name = $peerName }
}

function Read-PeerLog($Peer)
{
    if (Test-Path -LiteralPath $Peer.Log)
    {
        $stream = [System.IO.File]::Open($Peer.Log, [System.IO.FileMode]::Open,
            [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
        $reader = [System.IO.StreamReader]::new($stream)
        try
        {
            return $reader.ReadToEnd()
        }
        finally
        {
            $reader.Dispose()
        }
    }
    return ''
}

function Wait-Condition([scriptblock]$Condition, [string]$Description)
{
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    do
    {
        if (& $Condition)
        {
            return
        }
        Start-Sleep -Milliseconds 250
    }
    while ([DateTime]::UtcNow -lt $deadline)
    throw "Timeout: $Description. Logs: $resultDir"
}

function Get-Snapshot($Peer, [string]$Mode, [int]$Count)
{
    $pattern = 'NET_TEST Snapshot Mode=' + $Mode + ' LocalId=(\d+) Players=' + $Count +
        ' Pawns=' + $Count + ' OwnerChain=1 Roster=\[([^\r\n]*)\]'
    $snapshotMatches = [regex]::Matches((Read-PeerLog $Peer), $pattern)
    if ($snapshotMatches.Count -gt 0)
    {
        return $snapshotMatches[$snapshotMatches.Count - 1]
    }
    return $null
}

function Get-Readiness($Peer)
{
    $pattern = 'NET_TEST Readiness Round=([A-Fa-f0-9-]+) Generation=(\d+) Players=(\d+)' +
        ' Ready=(\d+) Started=(\d+) Starts=(\d+) Time=([\d.]+) Mock=1'
    $snapshots = [regex]::Matches((Read-PeerLog $Peer), $pattern)
    if ($snapshots.Count -eq 0)
    {
        return $null
    }
    $latest = $snapshots[$snapshots.Count - 1]
    return [pscustomobject]@{
        Round = $latest.Groups[1].Value; Generation = [int]$latest.Groups[2].Value
        Players = [int]$latest.Groups[3].Value; Ready = [int]$latest.Groups[4].Value
        Started = [int]$latest.Groups[5].Value; Starts = [int]$latest.Groups[6].Value
        Time = $latest.Groups[7].Value
    }
}

function Assert-NoStart($HostPeer, $ClientPeer)
{
    foreach ($peer in @($HostPeer, $ClientPeer))
    {
        $log = Read-PeerLog $peer
        if ($log -match 'NET_TEST MockStart |Started=1|Starts=[1-9]|MovementGate Authority=\d Enabled=1')
        {
            throw "Premature start or movement unlock in $($peer.Label)"
        }
    }
}

function Get-Activation($Peer, [int]$TargetIndex)
{
    $pattern = 'NET_TEST Target Index=' + $TargetIndex + ' Count=(\d+) Activator=(-?\d+) Mock=1'
    $snapshots = [regex]::Matches((Read-PeerLog $Peer), $pattern)
    if ($snapshots.Count -gt 0)
    {
        $latest = $snapshots[$snapshots.Count - 1]
        return [pscustomobject]@{ Count = [int]$latest.Groups[1].Value; Activator = [int]$latest.Groups[2].Value }
    }
    return $null
}

function Assert-HealthyPeers($Peers)
{
    foreach ($peer in $Peers)
    {
        if ($peer.Process.HasExited -or (Read-PeerLog $peer) -match 'Fatal error:|Assertion failed:|Ensure condition failed:')
        {
            throw "Exited process or engine error in $($peer.Label)"
        }
    }
}

function Stop-OwnedPeers
{
    foreach ($process in $ownedProcesses)
    {
        if (-not $process.HasExited)
        {
            $process.Kill()
            $process.WaitForExit(10000) | Out-Null
        }
        $process.Dispose()
    }
    $ownedProcesses.Clear()
}

try
{
    if ($Authority)
    {
        foreach ($winner in @('Host', 'Client', 'Race'))
        {
            Write-Output "RUN: Authority-$winner (MOCK target activation)"
            $options = @('-NetworkTestAuthority', '-NetworkTestReadyDelay=3', "-NetworkTestAuthorityWinner=$winner")
            $listen = Start-Peer "Authority-$winner-host" '/Game/Project/Tests/Network/L_NetworkTest?listen?Name=PeerA' $Port $options
            Wait-Condition { Get-Snapshot $listen 'ListenServer' 1 } 'host owns one pawn'
            $client = Start-Peer "Authority-$winner-client" "127.0.0.1:$Port`?Name=PeerB" ($Port + 1) $options
            Wait-Condition {
                (Read-PeerLog $listen) -match 'NET_TEST AuthorityProbeSent ' -and
                    (Read-PeerLog $client) -match 'NET_TEST AuthorityProbeSent '
            } 'both owners observed actual target destruction and sent their probes'
            $expectedDuplicates = if ($winner -eq 'Race') { 19 } else { 9 }
            Wait-Condition {
                [regex]::Matches((Read-PeerLog $listen), 'NET_TEST Action Player=\d+ Request=100 Result=AlreadyActivated').Count -eq $expectedDuplicates
            } 'all duplicate requests processed'
            Wait-Condition {
                $hostTarget = Get-Activation $listen 0
                $clientTarget = Get-Activation $client 0
                $hostTarget -and $clientTarget -and $hostTarget.Count -eq 1 -and $clientTarget.Count -eq 1 -and
                    $hostTarget.Activator -eq $clientTarget.Activator
            } 'target state replicated to both peers'
            $expectedRejections = @{
                1 = 'NotReady'; 2 = 'StaleInitialization'; 3 = 'StaleInitialization'
                4 = 'InvalidOwnerOrPawn'; 5 = 'InvalidTarget'; 6 = 'InvalidTarget'
                7 = 'OutOfRange'; 8 = 'InvalidTarget'
            }
            Wait-Condition {
                foreach ($peer in @($listen, $client))
                {
                    $log = Read-PeerLog $peer
                    foreach ($index in $expectedRejections.Keys)
                    {
                        if ($log -notmatch "NET_TEST ActionResult Request=$index Result=$($expectedRejections[$index])")
                        {
                            return $false
                        }
                    }
                }
                return $true
            } 'each requesting owner received every expected rejection'
            Start-Sleep -Seconds 2
            Assert-HealthyPeers @($listen, $client)
            $hostLog = Read-PeerLog $listen
            $actions = [regex]::Matches($hostLog,
                'NET_TEST Action Player=(\d+) Request=(\d+) Result=(\w+) Before=(\d+) After=(\d+) Mock=1')
            $accepted = @($actions | Where-Object { $_.Groups[3].Value -eq 'Accepted' })
            if ($accepted.Count -ne 1 -or $actions.Count -ne (17 + $expectedDuplicates))
            {
                throw 'Unexpected action count or more than one accepted mutation.'
            }
            foreach ($action in $actions)
            {
                $before = [int]$action.Groups[4].Value
                $after = [int]$action.Groups[5].Value
                if ($action.Groups[3].Value -eq 'Accepted')
                {
                    if ($before -ne 0 -or $after -ne 1)
                    {
                        throw 'Accepted action did not perform exactly one transition.'
                    }
                }
                elseif ($before -ne $after)
                {
                    throw 'Rejected/duplicate request changed target state.'
                }
            }
            $hostView = Get-Snapshot $listen 'ListenServer' 2
            $clientView = Get-Snapshot $client 'Client' 2
            $actualWinner = (Get-Activation $listen 0).Activator
            $allowedIds = @([int]$hostView.Groups[1].Value, [int]$clientView.Groups[1].Value)
            if ($actualWinner -notin $allowedIds -or
                ($winner -eq 'Host' -and $actualWinner -ne $allowedIds[0]) -or
                ($winner -eq 'Client' -and $actualWinner -ne $allowedIds[1]))
            {
                throw 'Server-derived activator does not match the requesting owner.'
            }
            foreach ($peer in @($listen, $client))
            {
                $log = Read-PeerLog $peer
                if ((Get-Activation $peer 1).Count -ne 0 -or
                    $log -notmatch 'NET_TEST RetiredTargetObserved Mock=1' -or
                    $log -match 'NET_TEST Target Index=\d+ Count=[2-9]')
                {
                    throw 'Missing destruction evidence or unexpected target mutation.'
                }
            }
            if ($hostLog -notmatch 'NET_TEST TargetRetired Index=2 Count=0')
            {
                throw 'Disposable target was not destroyed by the server without activation.'
            }
            $results.Add([pscustomobject]@{
                Scenario = "Authority-$winner"; Status = 'PASS'; Mock = $true
                Accepted = 1; Rejected = 16; Duplicates = $expectedDuplicates; Activator = $actualWinner
            })
            Write-Output "PASS: Authority-$winner ownership, validation, no rejected mutations and replication (MOCK)"
            Stop-OwnedPeers
        }
        return
    }
    if ($Readiness)
    {
        foreach ($scenario in @('Delayed-client', 'Delayed-host', 'Disconnect-before-ready'))
        {
            Write-Output "RUN: $scenario (MOCK initialization)"
            $hostOptions = @('-NetworkTestReadyBurst=10', '-NetworkTestInvalidReady')
            $clientOptions = @('-NetworkTestReadyBurst=10', '-NetworkTestInvalidReady')
            if ($scenario -eq 'Delayed-host')
            {
                $hostOptions += '-NetworkTestReadyDelay=12'
            }
            elseif ($scenario -eq 'Disconnect-before-ready')
            {
                $clientOptions += '-NetworkTestDisconnectBeforeReady'
            }
            else
            {
                $clientOptions += '-NetworkTestReadyDelay=12'
            }
            $listen = Start-Peer "$scenario-host" '/Game/Project/Tests/Network/L_NetworkTest?listen?Name=PeerA' $Port $hostOptions
            Wait-Condition { Get-Snapshot $listen 'ListenServer' 1 } 'host pawn before second participant'
            if ((Get-Readiness $listen).Started -ne 0)
            {
                throw 'A single participant started the fixture.'
            }
            $client = Start-Peer "$scenario-client" "127.0.0.1:$Port`?Name=PeerB" ($Port + 1) $clientOptions
            $peers = @($listen, $client)
            Wait-Condition { Get-Snapshot $client 'Client' 2 } 'two linked pawns on client'
            Wait-Condition {
                $state = Get-Readiness $listen
                $state -and $state.Players -eq 2 -and $state.Ready -eq 1 -and $state.Starts -eq 0
            } 'one ready participant while the other is deliberately unready'
            $before = Get-Readiness $listen
            Assert-NoStart $listen $client
            if ($scenario -eq 'Disconnect-before-ready')
            {
                Wait-Condition {
                    $state = Get-Readiness $listen
                    $state -and $state.Players -eq 1 -and $state.Ready -eq 0 -and
                        $state.Generation -gt $before.Generation
                } 'logout invalidates all prior readiness'
                Assert-NoStart $listen $client
                if ((Read-PeerLog $client) -notmatch 'NET_TEST DisconnectBeforeReady')
                {
                    throw 'Expected a deliberate disconnect through the real connection.'
                }
                $client = Start-Peer "$scenario-replacement" "127.0.0.1:$Port`?Name=PeerB" ($Port + 2) @(
                    '-NetworkTestReadyBurst=10', '-NetworkTestInvalidReady', '-NetworkTestReadyDelay=3'
                )
                $peers += $client
            }
            else
            {
                # Observe a stable waiting interval, not just a transient Ready=1 log line.
                Start-Sleep -Seconds 2
                Assert-NoStart $listen $client
            }
            Wait-Condition {
                $hostState = Get-Readiness $listen
                $clientState = Get-Readiness $client
                $hostState -and $clientState -and $hostState.Started -eq 1 -and $clientState.Started -eq 1 -and
                    $hostState.Ready -eq 2 -and $clientState.Ready -eq 2 -and
                    $hostState.Starts -eq 1 -and $clientState.Starts -eq 1 -and
                    $hostState.Round -eq $clientState.Round -and $hostState.Generation -eq $clientState.Generation -and
                    $hostState.Time -eq $clientState.Time
            } 'single start snapshot converges on host and client'
            Wait-Condition {
                (Read-PeerLog $listen) -match 'NET_TEST MovementGate Authority=1 Enabled=1' -and
                    (Read-PeerLog $client) -match 'NET_TEST MovementGate Authority=0 Enabled=1'
            } 'movement opens on authority and client after mock start'
            # Let the tail of the bounded reliable RPC burst arrive before counting effects.
            Start-Sleep -Seconds 2
            $hostLog = Read-PeerLog $listen
            if ([regex]::Matches($hostLog, 'NET_TEST MockStart ').Count -ne 1 -or
                [regex]::Matches($hostLog, 'ReadyReject Reason=StaleInitialization').Count -lt 4 -or
                [regex]::Matches($hostLog, 'ReadyReject Reason=InvalidOwnerOrPawn').Count -lt 2 -or
                [regex]::Matches($hostLog, 'NET_TEST ReadyDuplicate ').Count -lt 18 -or
                $hostLog -match 'Starts=[2-9]|Ready=[3-9]')
            {
                throw 'Missing rejection/deduplication evidence or multiple starts.'
            }
            foreach ($peer in @($listen, $client))
            {
                if ((Read-PeerLog $peer) -notmatch 'NET_TEST InitialDataSend .*Burst=10')
                {
                    throw "Owning peer did not send its readiness burst: $($peer.Label)"
                }
            }
            Assert-HealthyPeers $peers
            $final = Get-Readiness $listen
            $results.Add([pscustomobject]@{
                Scenario = $scenario; Status = 'PASS'; Mock = $true
                Round = $final.Round; Generation = $final.Generation; Starts = $final.Starts
            })
            Write-Output "PASS: $scenario readiness, rejection, deduplication and replication (MOCK)"
            Stop-OwnedPeers
        }
        return
    }
    # Exchange named participant roles, then race two clients for the one free seat.
    foreach ($scenario in @(
        @{ Name = 'A-host'; HostName = 'PeerA'; ClientName = 'PeerB'; Race = $false },
        @{ Name = 'B-host'; HostName = 'PeerB'; ClientName = 'PeerA'; Race = $false },
        @{ Name = 'Admission-race'; HostName = 'PeerA'; ClientName = 'PeerB'; Race = $true }
    ))
    {
        Write-Output "RUN: $($scenario.Name)"
        $listen = Start-Peer "$($scenario.Name)-host" "${testMap}?listen?Name=$($scenario.HostName)" $Port
        Wait-Condition { Get-Snapshot $listen 'ListenServer' 1 } 'listen host with one possessed pawn'
        $client = Start-Peer "$($scenario.Name)-client" "127.0.0.1:$Port`?Name=$($scenario.ClientName)" ($Port + 1)
        if ($scenario.Race)
        {
            $extra = Start-Peer "$($scenario.Name)-extra" "127.0.0.1:$Port`?Name=Overflow" ($Port + 2)
        }
        Wait-Condition { Get-Snapshot $listen 'ListenServer' 2 } 'server sees two possessed pawns'
        if (-not $scenario.Race)
        {
            Wait-Condition { Get-Snapshot $client 'Client' 2 } 'client sees both pawns and owns its pawn'
            $extra = Start-Peer "$($scenario.Name)-extra" "127.0.0.1:$Port`?Name=Overflow" ($Port + 2)
        }
        Wait-Condition { (Read-PeerLog $listen) -match 'NET_TEST Reject Stage=(PreLogin|Login) Reason=NetworkTestServerFull Controllers=2' } 'third connection rejected'
        Wait-Condition {
            ((Get-Snapshot $client 'Client' 2) -and (Read-PeerLog $extra) -match 'NetworkTestServerFull') -or
            ($scenario.Race -and (Get-Snapshot $extra 'Client' 2) -and (Read-PeerLog $client) -match 'NetworkTestServerFull')
        } 'one admitted client and one rejected client'

        $winner = $client
        if (-not (Get-Snapshot $winner 'Client' 2))
        {
            $winner = $extra
        }
        Wait-Condition {
            $hostView = Get-Snapshot $listen 'ListenServer' 2
            $clientView = Get-Snapshot $winner 'Client' 2
            $hostView -and $clientView -and
                $hostView.Groups[2].Value -eq $clientView.Groups[2].Value -and
                $hostView.Groups[2].Value.Contains(":$($scenario.HostName):Pawn") -and
                $hostView.Groups[2].Value.Contains(":$($winner.Name):Pawn")
        } 'replicated named peers after role exchange'
        if ($PlayerCharacter)
        {
            foreach ($peer in @($listen, $winner))
            {
                Wait-Condition {
                    $log = Read-PeerLog $peer
                    $log -match 'SO_PLAYER InputMappingReady ' -and
                        $log -match 'NET_TEST PlayerMovementGate Enabled=1 Pawn=BP_SOPlayerCharacter_C' -and
                        (Get-Readiness $peer).Starts -eq 1
                } 'team character input and readiness gate'
            }
        }
        $hostSnapshot = Get-Snapshot $listen 'ListenServer' 2
        $clientSnapshot = Get-Snapshot $winner 'Client' 2
        if ($hostSnapshot.Groups[2].Value -ne $clientSnapshot.Groups[2].Value)
        {
            throw 'Host and client roster differ.'
        }
        if ($hostSnapshot.Groups[1].Value -eq $clientSnapshot.Groups[1].Value)
        {
            throw 'Host and client claim the same local player.'
        }
        if (-not $hostSnapshot.Groups[2].Value.Contains("$($hostSnapshot.Groups[1].Value):$($scenario.HostName):Pawn") -or
            -not $clientSnapshot.Groups[2].Value.Contains("$($clientSnapshot.Groups[1].Value):$($winner.Name):Pawn"))
        {
            throw 'Named peer does not own the expected local pawn.'
        }
        $entries = $hostSnapshot.Groups[2].Value -split ','
        $ids = @($entries | ForEach-Object { ($_ -split ':')[0] } | Select-Object -Unique)
        if ($entries.Count -ne 2 -or $ids.Count -ne 2)
        {
            throw 'Roster must contain two distinct players.'
        }
        if ((Read-PeerLog $listen) -match 'Controllers=[3-9]|Players=[3-9]')
        {
            throw 'Server exceeded two participants.'
        }
        if ([regex]::Matches((Read-PeerLog $listen), 'NET_TEST Joined ').Count -ne 2)
        {
            throw 'Expected exactly two successful joins.'
        }
        foreach ($peer in @($listen, $client, $extra))
        {
            if ((Read-PeerLog $peer) -match 'Fatal error:|Assertion failed:|Ensure condition failed:')
            {
                throw "Engine error in $($peer.Label)"
            }
        }
        $results.Add([pscustomobject]@{
            Scenario = $scenario.Name; Status = 'PASS'; Roster = $hostSnapshot.Groups[2].Value
            HostLocalId = $hostSnapshot.Groups[1].Value; ClientLocalId = $clientSnapshot.Groups[1].Value
        })
        Write-Output "PASS: $($scenario.Name) roster, pawn links, ownership and capacity"
        Stop-OwnedPeers
    }
}
catch
{
    $results.Add([pscustomobject]@{ Scenario = 'Runner'; Status = 'FAIL'; Error = $_.Exception.Message })
    throw
}
finally
{
    Stop-OwnedPeers
    $results | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $resultDir 'results.json') -Encoding UTF8
    Write-Output "Report: $resultDir"
}
