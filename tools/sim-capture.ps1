# Requires a USB test build with WATCH206_FRAME_TEST=ON. No flashing.
param(
    [Parameter(Mandatory)][ValidatePattern('^COM[0-9]+$')][string]$Port,
    [ValidateRange(3,12)][int]$Pairs=5
)
$ErrorActionPreference = 'Stop'
$out = New-Item -Type Directory -Force "$PSScriptRoot/../build/traces"
$log = Join-Path $out.FullName ("board-"+(Get-Date -Format yyyyMMdd-HHmmss-fff)+".log")
$serial = [System.IO.Ports.SerialPort]::new($Port,115200)
$serial.ReadTimeout = 3000
$serial.WriteTimeout = 1000
$serial.NewLine = [char]10
try {
    $serial.Open()
    for ($id=1; $id -le 2*$Pairs; $id++) {
        $serial.WriteLine("@$id FRAMETEST")
        $timer = [Diagnostics.Stopwatch]::StartNew()
        do {
            if ($timer.ElapsedMilliseconds -gt 4500) {throw "Missing FRAMETEST reply for $id"}
            $line = $serial.ReadLine().Trim()
            if (!$line.StartsWith("!$id ")) {continue}
            if ($line -like "!$id ERR *") {throw $line}
            if ($line -match "^!$id (FRAME [0-9]+|OK [0-9]+ [0-9]+ [0-9]+ [0-9]+)$") {
                Add-Content -LiteralPath $log -Encoding ascii -Value $line
                if ($line -like "!$id OK *") {Write-Output $line; break}
            }
        } while ($true)
    }
    Write-Output $log
} finally {
    $serial.Dispose()
}
