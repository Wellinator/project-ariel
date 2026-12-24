# ArielOS build wrapper for Windows (sdk/PROPOSAL-system-image.md, 1A). Needs only Docker.
# The same commands as os/build.sh, which holds the checks:
#
#   os\build.ps1 image      build the builder container (Buildroot checked by its SHA256)
#   os\build.ps1 selftest   the builder's checks, each with its control
#   os\build.ps1 kernel     the toolchain, the kernel (its fragment checked) and the amdgpu firmware
#   os\build.ps1 build      the whole image (kernel + built-in user space, genimage), .img.xz into os\out\
#   os\build.ps1 test       boot copies of the image in QEMU + OVMF, the judgements and controls;
#                           skipped when nothing it exercises changed since its last PASS
#                           (os\build.ps1 test --force runs it)
#   os\build.ps1 shell      a shell in the builder, the volumes mounted, os\ read only at /work/os
#
# Every command runs build.sh through Git Bash, which names the worktree's build volume
# (ariel-os-build for main, ariel-os-build-<branch> otherwise) and holds the checks.
# No command here writes a disk or a device: the only output is a file in os\out\.
param([Parameter(Position = 0)][string]$Command = "",
      [Parameter(Position = 1)][string]$Option = "")
# Not "Stop": Windows PowerShell 5.1 turns a native program's stderr (docker's build progress)
# into a terminating error. Each docker call's exit code is returned instead.
$ErrorActionPreference = "Continue"

$here = $PSScriptRoot
$brVersion = (Select-String -Path "$here\docker\Dockerfile" -Pattern '^ARG BR_VERSION=(.+)$').Matches[0].Groups[1].Value
$image = "ariel-os-builder:$brVersion"

# The checks and the boot test live once, in build.sh, and drive the host's docker CLI, so on
# Windows they run in Git Bash (Git for Windows, already needed to clone the repository). Found
# from git itself: a bare "bash" can resolve to WSL's System32\bash.exe (seen 2026-11-10:
# "execvpe(/bin/bash) failed"), which is not Git Bash and has no docker.
function Invoke-BuildSh([string]$what, [string]$opt = "") {
    $git = Get-Command git -ErrorAction SilentlyContinue
    $bash = $null
    if ($null -ne $git) {
        $d = Split-Path $git.Source
        while ($d -and $null -eq $bash) {
            $b = Join-Path $d "bin\bash.exe"
            if (Test-Path $b) { $bash = $b }
            $d = Split-Path $d
        }
    }
    if ($null -eq $bash) { Write-Error "$what needs Git for Windows' bash"; exit 2 }
    if ($opt) { & $bash "$here/build.sh" $what $opt } else { & $bash "$here/build.sh" $what }
    exit $LASTEXITCODE
}

switch ($Command) {
    "image" {
        docker build -t $image "$here\docker"
        exit $LASTEXITCODE
    }
    "selftest" {
        Invoke-BuildSh selftest
    }
    "kernel" {
        # build.sh kernel, through Git Bash: its stale-tree checks (the fragment, the kernel
        # patches' fingerprint) live there once. This copy had neither (found 2026-11-27).
        Invoke-BuildSh kernel
    }
    "build" {
        # build.sh build, through Git Bash: its kernel checks (the fragment, the initramfs) and the
        # xz archive live there once. This copy had neither (found 2026-11-12).
        Invoke-BuildSh build
    }
    "test" {
        # The QEMU + OVMF boot test (os/image/qemu-test.sh), and its skip (test --force).
        Invoke-BuildSh test $Option
    }
    "shell" {
        # build.sh shell: the worktree's own build volume, the ccache volume, the memory limit.
        Invoke-BuildSh shell
    }
    default {
        Get-Content "$here\build.ps1" -TotalCount 16 | Select-Object -Skip 1
        exit 2
    }
}
