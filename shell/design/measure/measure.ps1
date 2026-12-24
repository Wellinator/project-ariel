# Opens shell/design/home.html in a headless Edge at 1920 x 1080 and runs measure.mjs (or -Script move.mjs) against it.
# Usage (Windows PowerShell, from the repository root): shell\design\measure\measure.ps1 [-Out FILE] [-Port N] [-Query ?input=pad]
#   [-Script move.mjs]
# The launcher is driven by the pad alone, so the Home is measured with the pad's prompts (?input=pad).
param([string]$Out = "shell\design\measure\home-1920.txt", [int]$Port = 9377, [string]$Query = "?input=pad",
	[string]$Script = "measure.mjs")
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
$edge = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"
$prof = Join-Path $env:TEMP ("ariel-measure-" + [guid]::NewGuid().ToString("N"))
$url = "file:///" + ((Join-Path $root "shell\design\home.html") -replace '\\', '/' -replace ' ', '%20') + $Query
$p = Start-Process $edge -PassThru -ArgumentList @("--headless=new", "--window-size=1920,1080", "--hide-scrollbars",
	"`"--user-data-dir=$prof`"", "--remote-debugging-port=$Port", $url)
try {
	Start-Sleep -Seconds 6
	& node --experimental-websocket "$PSScriptRoot\$Script" $Port (Join-Path $root $Out)
	if ($LASTEXITCODE -ne 0) { throw "$Script failed" }
} finally {
	Get-CimInstance Win32_Process -Filter "Name='msedge.exe'" | Where-Object { $_.CommandLine -match [regex]::Escape($prof) } |
		ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
}
