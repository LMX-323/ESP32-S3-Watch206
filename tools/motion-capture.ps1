# USB only. Requires a WATCH206_FRAME_TEST=ON build. No flashing or arbitrary input.
param(
    [Parameter(Mandatory)][ValidatePattern('^COM[0-9]+$')][string]$Port,
    [ValidateRange(3,12)][int]$Rounds=5,
    [string]$OutputDir="$PSScriptRoot/../build/traces"
)
$ErrorActionPreference='Stop'
$report=Join-Path $PSScriptRoot 'motion-report.py'
$python=(Get-Command python.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$out=New-Item -ItemType Directory -Force -Path $OutputDir
$log=Join-Path $out.FullName ("motion-"+(Get-Date -Format yyyyMMdd-HHmmss-fff)+".log")
$serial=[System.IO.Ports.SerialPort]::new($Port,115200)
$serial.ReadTimeout=500
$serial.WriteTimeout=1000
$serial.NewLine=[char]10
$writer=$null
try {
    $serial.Open()
    $writer=[System.IO.StreamWriter]::new($log,$false,[System.Text.Encoding]::ASCII)
    $writer.WriteLine("WATCH206-MOTION/1 $Rounds")
    Write-Output "Recording $log"
    $id=0
    for ($round=1; $round -le $Rounds; $round++) {
        foreach ($panel in 'APPS','APPS','CONTROL','CONTROL') {
            $id++
            $serial.WriteLine("@$id FRAMETEST $panel")
            $timer=[Diagnostics.Stopwatch]::StartNew()
            while ($true) {
                if ($timer.ElapsedMilliseconds -gt 5000) {throw "Timeout for $panel test $id. Incomplete log: $log"}
                try {$line=$serial.ReadLine().Trim()} catch [System.TimeoutException] {continue}
                if (!$line.StartsWith("!$id ")) {continue}
                # Only retain the frame protocol, even if another client left stale replies.
                if ($line -cnotmatch "^!$id ((TRACE|OK)( [0-9]+){9}|ERR [A-Z_]+( [0-9]+)*)$") {
                    throw "Unexpected response for test $id. Check the test image and serial port."
                }
                $writer.WriteLine($line)
                if ($line -like "!$id ERR *") {throw "Board rejected test: $line"}
                if ($line -like "!$id OK *") {
                    $writer.Flush()
                    Write-Output "Round $round / $Rounds  $panel  $line"
                    break
                }
            }
        }
    }
} catch {
    Write-Error -ErrorAction Continue -Message $_.Exception.Message
    exit 2
} finally {
    if ($null -ne $writer) {$writer.Dispose()}
    $serial.Dispose()
}
& $python $report $log
exit $LASTEXITCODE
