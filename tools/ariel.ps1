# Project Ariel - the old PowerShell entry point, kept so the old commands still work.
# The command line is now tools/ariel.py: `.\ariel` on Windows, `./ariel` on Linux and macOS
# (tools/README.md, tools/PROPOSAL-cli.md). This shim maps the old names and prints the new form.
#
#   check -> status      wait -> status --wait      fetch -> report      postmortem -> logs
#   restore -> desktop   shell -> ssh               poweroff -> off      deploy -> (part of test)
#   test X -Only a,b -NoDeploy -KeepGoing -NoVisual -Lead N   ->   test X a b --no-upload ...
param(
    [Parameter(Position = 0)][string]$Command = "",
    [Parameter(Position = 1)][string]$Phase = "",
    [string]$Target = "",
    [string[]]$Only = @(),
    [switch]$KeepGoing,
    [switch]$NoVisual,
    [switch]$NoDeploy,
    [switch]$NoClipboard,
    [int]$Lead = -1
)

$names = @{ check = "status"; fetch = "report"; postmortem = "logs"; restore = "desktop"
            shell = "ssh"; poweroff = "off"; deploy = "upload" }
$new = @()
switch ($Command.ToLower()) {
    "wait"  { $new = @("status", "--wait") }
    ""      { $new = @() }
    default { $new = @($(if ($names.ContainsKey($Command.ToLower())) { $names[$Command.ToLower()] } else { $Command.ToLower() })) }
}
if ($Phase) { $new += $Phase }
foreach ($o in $Only) { $new += ($o -split ',' | Where-Object { $_ }) }
if ($NoDeploy) { $new += "--no-upload" }
if ($KeepGoing) { $new += "--keep-going" }
if ($NoVisual) { $new += "--no-visual" }
if ($NoClipboard) { $new += "--no-clipboard" }
if ($Lead -ge 0) { $new += @("--lead", "$Lead") }
if ($Target) { $new += @("--board", $Target) }

Write-Host ("[ariel] now: .\ariel " + ($new -join ' ')) -ForegroundColor DarkGray
$script = Join-Path $PSScriptRoot "ariel.py"
if (Get-Command py -ErrorAction SilentlyContinue) { & py -3 $script @new } else { & python $script @new }
exit $LASTEXITCODE
