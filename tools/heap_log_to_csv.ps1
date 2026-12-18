<#
.SYNOPSIS
Exports ESP32 serial [HEALTH] heap measurements in bytes as CSV.
.EXAMPLE
.\tools\heap_log_to_csv.ps1 serial.log -OutputPath heap.csv
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$LogPath,
    [string]$OutputPath
)

if ($OutputPath) {
    $paths = $ExecutionContext.SessionState.Path
    if ($paths.GetUnresolvedProviderPathFromPSPath($LogPath) -eq $paths.GetUnresolvedProviderPathFromPSPath($OutputPath)) {
        throw 'The input log and output CSV must be different files.'
    }
}

$sampleNumber = 0
$samples = foreach ($line in Get-Content -LiteralPath $LogPath -Encoding UTF8 -ErrorAction Stop) {
    if ($line -cnotmatch '^\s*(?:(?<timestamp>\d{2}:\d{2}:\d{2}(?:\.\d+)?)\s*>\s*)?\[HEALTH\]\s+(?<payload>.*)') {
        continue
    }

    $timestamp = [string]$Matches['timestamp']
    $values = @{}
    foreach ($field in [regex]::Matches($Matches['payload'], '(?:^|\s)(heap|minHeap|largest)=([0-9]+)(?=\s|$)')) {
        $values[$field.Groups[1].Value] = $field.Groups[2].Value
    }
    if ($values.Count -ne 3) {
        continue
    }

    $sampleNumber++
    [pscustomobject]@{
        sample = $sampleNumber
        timestamp = $timestamp
        heap = $values['heap']
        minHeap = $values['minHeap']
        largest = $values['largest']
    }
}

if (-not $samples) {
    throw 'No complete [HEALTH] samples found.'
}

if ($OutputPath) {
    $samples | Export-Csv -LiteralPath $OutputPath -NoTypeInformation -Encoding UTF8 -ErrorAction Stop
} else {
    $samples | ConvertTo-Csv -NoTypeInformation
}
