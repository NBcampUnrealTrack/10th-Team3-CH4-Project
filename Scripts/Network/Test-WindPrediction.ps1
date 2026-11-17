[CmdletBinding()]
param(
    [string]$EngineRoot = 'C:/Program Files/Epic Games/UE_5.8',
    [int]$Port = 24835,
    [int]$PacketLag = 60,
    [int]$PacketLoss = 0,
    [int]$TimeoutSeconds = 100
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = Join-Path $repo 'CH4/CH4.uproject'
$report = Join-Path $repo ('CH4/Saved/Automation/WindPrediction/' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $report -Force | Out-Null
$peers = [System.Collections.Generic.List[object]]::new()
function Start-Peer($Label, $Url) {
    $log = Join-Path $report "$Label.log"
    $arguments = @("`"$project`"", "`"$Url`"", '-game', '-nullrhi', '-nosound', '-unattended', '-nop4', '-nosteam',
        '-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL',
        '-ExecCmds="t.MaxFPS 60,p.NetShowCorrections 1"', "-PktLag=$PacketLag", "-PktLoss=$PacketLoss",
        "-port=$Port", "-abslog=`"$log`"", '-forcelogflush')
    $process = Start-Process $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
    $peer = [pscustomobject]@{ Process=$process; Log=$log }
    $peers.Add($peer)
    return $peer
}
function Read-Log($Peer) {
    if (!(Test-Path -LiteralPath $Peer.Log)) { return '' }
    $stream = [IO.File]::Open($Peer.Log, 'Open', 'Read', 'ReadWrite')
    $reader = [IO.StreamReader]::new($stream)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Wait-For([scriptblock]$Condition, $Description) {
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    do {
        foreach ($runningPeer in $peers) {
            if ($runningPeer.Process.HasExited) { throw "Process exited: $($runningPeer.Log)" }
            if ((Read-Log $runningPeer) -match 'Fatal error:|Assertion failed:|Ensure condition failed:|Network checksum mismatch') {
                throw "Runtime failure: $($runningPeer.Log)"
            }
        }
        if (& $Condition) { return }
        Start-Sleep -Milliseconds 250
    } while ([DateTime]::UtcNow -lt $deadline)
    throw "Timeout: $Description"
}
function Get-Samples([string]$Log) {
    foreach ($match in [regex]::Matches($Log, 'WIND_TEST Sample Role=(\w+) Time=([\d.]+) X=(-?[\d.]+) Y=(-?[\d.]+) Z=(-?[\d.]+) Wind=(-?[\d.]+) Predicted=(\d)')) {
        [pscustomobject]@{ Role=$match.Groups[1].Value; Time=[double]::Parse($match.Groups[2].Value, [Globalization.CultureInfo]::InvariantCulture)
            X=[double]::Parse($match.Groups[3].Value, [Globalization.CultureInfo]::InvariantCulture)
            Z=[double]::Parse($match.Groups[5].Value, [Globalization.CultureInfo]::InvariantCulture)
            Wind=[double]::Parse($match.Groups[6].Value, [Globalization.CultureInfo]::InvariantCulture)
            Predicted=[int]$match.Groups[7].Value }
    }
}
try {
    $hostPeer = Start-Peer 'host' '/Engine/Maps/Entry?listen?game=/Script/CH4.SOWindTestGameMode'
    Wait-For { (Read-Log $hostPeer) -match 'WIND_TEST Ready' } 'host fixture ready'
    $clientPeer = Start-Peer 'client' "127.0.0.1:$Port"
    foreach ($peer in $peers) {
        Wait-For { (Read-Log $peer) -match 'WIND_TEST Complete' } '18-second wind sequence'
    }
    $hostLog = Read-Log $hostPeer
    $clientLog = Read-Log $clientPeer
    foreach ($peerLog in @($hostLog, $clientLog)) {
        $samples = @(Get-Samples $peerLog)
        if ($samples.Count -lt 50) { throw 'Too few movement samples' }
        if (@($samples | Where-Object { $_.Time -gt 1 -and $_.Predicted -ne 1 }).Count) { throw 'Predicted source missing' }
        foreach ($window in @(@(2,3,60), @(4.3,5,300), @(8.3,9,0), @(16.3,17,300), @(17.5,18,60))) {
            $observed = @($samples | Where-Object { $_.Time -ge $window[0] -and $_.Time -lt $window[1] })
            if (!$observed.Count -or @($observed | Where-Object { [Math]::Abs($_.Wind - $window[2]) -gt 0.1 }).Count) {
                throw "Wrong wind in interval $($window[0])-$($window[1]); expected $($window[2])"
            }
        }
        $first = $samples | Where-Object { $_.Time -ge 1 } | Select-Object -First 1
        $last = $samples | Where-Object { $_.Time -lt 3 } | Select-Object -Last 1
        $speed = ($last.X - $first.X) / ($last.Time - $first.Time)
        if ([Math]::Abs($speed - 60) -gt 5) { throw "Base drift is not continuous: $speed cm/s" }
        if (!@($samples | Where-Object { $_.Time -ge 6.6 -and $_.Time -lt 7.5 -and $_.Z -gt 130 }).Count) { throw 'Jump under wind not observed' }
    }
    if ($hostLog -notmatch 'WIND_TEST ForcedCorrection') { throw 'Forced correction missing' }
    $corrections = [regex]::Matches($clientLog, '\*\*\* Client: Error for ')
    if ($corrections.Count -lt 1) { throw 'Saved-move correction path not exercised' }
    # Possession, the deliberately unsynchronized hold-state toggles, and the forced
    # teleport require reconciliation. Wind itself must not cause recurring corrections.
    $lastSampleTime = 0.0
    $windCorrections = 0
    $forcedCorrectionObserved = $false
    foreach ($line in ($clientLog -split "`n")) {
        if ($line -match 'WIND_TEST Sample Role=Client Time=([\d.]+)') {
            $lastSampleTime = [double]::Parse($Matches[1], [Globalization.CultureInfo]::InvariantCulture)
        }
        if ($line -match '\*\*\* Client: Error for .* is ([\d.]+) LocDiff') {
            $errorSize = [double]::Parse($Matches[1], [Globalization.CultureInfo]::InvariantCulture)
            if ($lastSampleTime -ge 12 -and $lastSampleTime -lt 13.5 -and $errorSize -gt 30) { $forcedCorrectionObserved = $true }
            if ($errorSize -gt 1 -and (($lastSampleTime -ge 1 -and $lastSampleTime -lt 7.5) -or
                ($lastSampleTime -ge 10 -and $lastSampleTime -lt 12) -or $lastSampleTime -ge 14)) { $windCorrections++ }
        }
    }
    if (!$forcedCorrectionObserved) { throw 'Forced position correction was not received by client' }
    if ($windCorrections -gt 0) { throw "Wind caused position corrections outside transition windows: $windCorrections" }
    $result = [pscustomobject]@{ Status='PASS'; PacketLagPerPeerMs=$PacketLag; PacketLossPercent=$PacketLoss
        ClientCorrections=$corrections.Count; WindCorrections=$windCorrections
        Scope='Base/gust drift, stop, holding immunity, jump, forced correction/replay, source continuity' }
    $result | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $report 'results.json')
    Write-Output ($result | ConvertTo-Json -Compress)
    Write-Output "Report: $report"
} catch {
    [pscustomobject]@{ Status='FAIL'; Error=$_.Exception.Message } | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $report 'results.json')
    throw
} finally {
    foreach ($peer in $peers) {
        if (!$peer.Process.HasExited) { Stop-Process -Id $peer.Process.Id -Force }
    }
}
