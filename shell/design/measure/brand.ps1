# Captures a reference page of this folder in a headless Edge at 1920 x 1080, scale 1, into
# <page>-1920.png, a reference of shell/ui_layout_test: brand.html (the prototype's wordmark in white
# on black, the default), prompt.html (the pad's button prompt: its layers alone, then in the themes),
# pill.html, backdrop.html (the backdrop's stack), blur.html (its blur alone), shafts.html, dust.html, mask.html
# (the Library grid's window mask) or boot.html (the boot's lockup, the ink in red, the moon in green).
# Usage (Windows PowerShell, from the repository root): shell\design\measure\brand.ps1 [-Page prompt] [-Out FILE]
param([string]$Page = "brand", [string]$Out = "")
if (-not $Out) { $Out = "shell\design\measure\$Page-1920.png" }
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
$edge = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"
$prof = Join-Path $env:TEMP ("ariel-brand-" + [guid]::NewGuid().ToString("N"))
$shot = Join-Path $env:TEMP ("ariel-brand-" + [guid]::NewGuid().ToString("N") + ".png")
$url = "file:///" + ((Join-Path $PSScriptRoot "$Page.html") -replace '\\', '/' -replace ' ', '%20')
# without --force-device-scale-factor the display's scaling applies (home-1920.txt saw 0.915)
Start-Process $edge -Wait -ArgumentList @("--headless=new", "--window-size=1920,1080", "--hide-scrollbars",
	"--force-device-scale-factor=1", "`"--user-data-dir=$prof`"", "--virtual-time-budget=2000", "`"--screenshot=$shot`"", $url)
if (-not (Test-Path $shot)) { throw "no screenshot" }
Copy-Item $shot (Join-Path $root $Out) -Force
Remove-Item $shot
Write-Output "wrote $Out"
