# Run after building the simulator. Uses only loopback and a session-only outbox.
$ErrorActionPreference = 'Stop'
$sim = [Diagnostics.Process]::new()
$sim.StartInfo.FileName = (Resolve-Path "$PSScriptRoot/../.pio/build/simulator/program.exe").Path
$sim.StartInfo.UseShellExecute = $false
$sim.StartInfo.CreateNoWindow = $true
$sim.StartInfo.RedirectStandardInput = $true
$sim.StartInfo.RedirectStandardOutput = $true
$listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)

function Read-TimerFrame([string]$event) {
    for ($i = 0; $i -lt 20; $i++) {
        $line = $reader.ReadLine()
        if (!$line) { throw "Disconnected while waiting for $event" }
        if (($line | ConvertFrom-Json).event -ceq $event) { return $line }
    }
    throw "Missing $event"
}

function Open-TimerSession([bool]$checkNegotiation) {
    $accept = $listener.AcceptTcpClientAsync()
    if (!$accept.Wait(10000)) { throw 'No timer connection' }
    $script:peer = $accept.Result
    $stream = $peer.GetStream()
    $stream.ReadTimeout = 10000
    $script:reader = [IO.StreamReader]::new($stream)
    $script:writer = [IO.StreamWriter]::new($stream, [Text.UTF8Encoding]::new($false))
    $writer.AutoFlush = $true
    if (($reader.ReadLine() | ConvertFrom-Json).event -cne 'online') { throw 'Expected online first' }
    if ($checkNegotiation) {
        $sim.StandardInput.WriteLine('reset')
        Start-Sleep -Milliseconds 500
        if ($peer.Available -ne 0) { throw 'Live frame before capabilities' }
    }
    $writer.WriteLine('{"protocolVersion":1,"event":"capabilities","resultAck":true}')
    $writer.WriteLine('{"protocolVersion":1,"event":"ping","sequence":1}')
}

try {
    $listener.Start()
    $sim.StartInfo.Arguments = "--pipe --server 127.0.0.1 --port $($listener.LocalEndpoint.Port)"
    $started = $sim.Start()
    $output = $sim.StandardOutput.ReadToEndAsync()
    Open-TimerSession $true
    $null = Read-TimerFrame 'pong'
    $writer.WriteLine('{"protocolVersion":1,"event":"match_info","contextId":"probe-1","stage":"Test","requestId":"req1"}')
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    do {
        $status = Read-TimerFrame 'device_status' | ConvertFrom-Json
    } until ($status.requestId -ceq 'req1' -or $sim.HasExited -or $deadline.Elapsed.TotalSeconds -gt 10)
    if ($status.requestId -cne 'req1' -or $status.contextId -cne 'probe-1') { throw 'Context not applied' }
    foreach ($command in @('start','await running','wait 300','hit 1','wait 150','hit 0','await finished','wait 500','confirm')) {
        $sim.StandardInput.WriteLine($command)
    }
    $first = Read-TimerFrame 'end'
    $result = $first | ConvertFrom-Json
    if (!$result.runId -or $result.contextId -cne 'probe-1' -or $result.hits.Count -ne 2) { throw 'Invalid result' }
    $writer.WriteLine('{"protocolVersion":1,"event":"ack","runId":"wrong"}')
    if ((Read-TimerFrame 'end') -cne $first) { throw 'Retry changed the result' }
    $peer.Dispose()
    Open-TimerSession $false
    if ((Read-TimerFrame 'end') -cne $first) { throw 'Reconnect changed the result' }
    $writer.WriteLine((@{protocolVersion=1; event='ack'; runId=$result.runId} | ConvertTo-Json -Compress))
    $sim.StandardInput.WriteLine('await drained')
    $sim.StandardInput.WriteLine('quit')
    if (!$sim.WaitForExit(17000) -or $sim.ExitCode -ne 0) { throw 'Outbox did not drain' }
    if ($output.Result -notmatch 'pending=0 outbox=1') { throw 'No retained result observed' }
    Write-Output 'Negotiation, retry, reconnect and acknowledgement passed.'
} finally {
    $listener.Stop()
    if ($peer) { $peer.Dispose() }
    if ($started -and !$sim.HasExited) { $sim.Kill() }
    $sim.Dispose()
}
