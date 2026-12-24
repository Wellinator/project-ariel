# Project Ariel - load local settings from <repo>/.env (never versioned).
#
# Dot-source it and call Import-ArielEnv <repo root>.
# Format: KEY=VALUE per line; '#' starts a comment; optional surrounding quotes.
# Variables already set in the process environment win over the file, so a
# one-off override is just:  $env:ARIEL_BC_HOST = "10.0.0.7"; .\ariel status
# (used by scripts/dev.ps1; the command line, tools/ariel.py, reads .env the same way)
function Import-ArielEnv([string]$root) {
    $file = Join-Path $root ".env"
    if (-not (Test-Path $file)) { return $false }
    foreach ($line in [System.IO.File]::ReadAllLines($file)) {
        $l = $line.Trim()
        if (-not $l -or $l.StartsWith("#")) { continue }
        if ($l -notmatch '^([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(.*)$') { continue }
        $key = $matches[1]
        $val = $matches[2].Trim()
        if ($val.Length -ge 2 -and (($val[0] -eq '"' -and $val[-1] -eq '"') -or ($val[0] -eq "'" -and $val[-1] -eq "'"))) {
            $val = $val.Substring(1, $val.Length - 2)
        }
        if (-not [Environment]::GetEnvironmentVariable($key, "Process")) {
            [Environment]::SetEnvironmentVariable($key, $val, "Process")
        }
    }
    return $true
}
