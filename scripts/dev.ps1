# Project Ariel - enter the development container (Windows / Docker Desktop)
#
#   .\scripts\dev.ps1                      # interactive shell in /work
#   .\scripts\dev.ps1 make -C samples/hello       # run one command and exit
#   .\scripts\dev.ps1 --rebuild            # rebuild the image
#   .\scripts\dev.ps1 --fedora 45 ...      # another Fedora version (match Bazzite)
#
# Arguments are parsed by hand (no param()) so that everything after the
# script's own options is passed to the container untouched (e.g. "make -C samples/hello").
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot "load-env.ps1")
$null = Import-ArielEnv $root

$rebuild = $false
$fedora  = if ($env:ARIEL_FEDORA) { $env:ARIEL_FEDORA } else { "44" }   # from .env or default
$rest    = @($args)
while ($rest.Count -gt 0) {
    if ($rest[0] -eq "--rebuild") { $rebuild = $true; $rest = @($rest | Select-Object -Skip 1) }
    elseif ($rest[0] -eq "--fedora" -and $rest.Count -ge 2) { $fedora = $rest[1]; $rest = @($rest | Select-Object -Skip 2) }
    else { break }
}

$image = "ariel-dev:f$fedora"

$null = & docker image inspect $image 2>$null
if ($rebuild -or $LASTEXITCODE -ne 0) {
    & docker build -t $image --build-arg "FEDORA_VERSION=$fedora" (Join-Path $root "docker")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

$runArgs = @("run", "--rm", "-v", "${root}:/work", "-w", "/work")
if ($rest.Count -gt 0) {
    & docker @runArgs $image @rest
} else {
    & docker @runArgs -it $image bash
}
exit $LASTEXITCODE
