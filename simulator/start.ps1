param (
    [string]$Server = "127.0.0.1",
    [ValidateRange(1, 65535)][int]$Port = 53421,
    [string]$DeviceId = "sim-lane-1",
    [string]$Name = "SIM Lane 1",
    [string]$Outbox,
    [string]$Script,
    [switch]$NoBuild,
    [string]$PlatformIo
)

$ErrorActionPreference = "Stop"
$firmwareDirectory = Split-Path $PSScriptRoot -Parent
if (-not $NoBuild) {
    if (-not $PlatformIo) {
        $command = Get-Command pio -ErrorAction SilentlyContinue
        if ($command) {
            $PlatformIo = $command.Source
        } else {
            foreach ($core in @($env:PLATFORMIO_CORE_DIR, "$env:USERPROFILE\.platformio", "E:\Tools\.platformio")) {
                if ($core -and (Test-Path -LiteralPath "$core\penv\Scripts\pio.exe")) {
                    $PlatformIo = "$core\penv\Scripts\pio.exe"
                    $env:PLATFORMIO_CORE_DIR = $core
                    break
                }
            }
        }
    }
    if (-not $PlatformIo) {
        throw "PlatformIO not found. Install PlatformIO or pass -PlatformIo <pio.exe>."
    }
    & $PlatformIo run --project-dir $firmwareDirectory -e simulator
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}

$executable = Join-Path $firmwareDirectory ".pio\build\simulator\program.exe"
if (-not (Test-Path -LiteralPath $executable)) {
    throw "Simulator executable not found. Run without -NoBuild first."
}
$simulatorArguments = @("--server", $Server, "--port", "$Port", "--id", $DeviceId, "--name", $Name)
if ($Outbox) {
    $simulatorArguments += @("--outbox", $Outbox)
}
if ($Script) {
    $simulatorArguments += @("--script", $Script)
}
& $executable @simulatorArguments
exit $LASTEXITCODE
