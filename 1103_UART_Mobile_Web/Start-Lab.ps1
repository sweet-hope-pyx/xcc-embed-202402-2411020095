param(
    [string]$SerialPort = "",
    [int]$Port = 8765
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location -LiteralPath $ProjectRoot

if ($SerialPort) {
    python .\server.py --serial $SerialPort --port $Port
} else {
    python .\server.py --simulate --port $Port
}
