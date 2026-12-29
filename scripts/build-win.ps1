# SPDX-License-Identifier: GPL-2.0-or-later
#
# Build the Windows package of the e200/VLE fork from any PowerShell.
#
# This file belongs to the e200 fork and is not an upstream QEMU file.

<#
.SYNOPSIS
Runs "make win" (scripts/win.mak) in the UCRT64 environment of MSYS2.

.DESCRIPTION
The Makefile runs its recipes with the first bash on PATH, and once WSL is
installed that can be the bash.exe of WSL. This script starts the bash of
MSYS2 by its full path as a login shell, which sets PATH for make.

make runs only when it is needed: not when the package of the current commit
is there already and no tracked file has changed since.

.PARAMETER Msys2
The folder MSYS2 is installed in.

.PARAMETER Force
Run make even if the package is up to date.

.PARAMETER MakeArgs
Everything else goes to make, for example WIN_JOBS=4. make always runs then.

.EXAMPLE
.\scripts\build-win.ps1

.EXAMPLE
.\scripts\build-win.ps1 WIN_JOBS=4 WIN_CONFIGURE_ARGS=--enable-slirp
#>
[CmdletBinding(PositionalBinding = $false)]
param(
    [string]$Msys2 = 'C:\msys64',
    [switch]$Force,
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$MakeArgs = @()
)

$top = Split-Path -Parent $PSScriptRoot
$bash = Join-Path $Msys2 'usr\bin\bash.exe'
$git = Join-Path $Msys2 'usr\bin\git.exe'
$make = Join-Path $Msys2 'usr\bin\make.exe'
$stamp = Join-Path $top 'build-win\package.stamp'

foreach ($tool in $bash, $git, $make) {
    if (-not (Test-Path -LiteralPath $tool)) {
        [Console]::Error.WriteLine("build-win: $tool not found. Install " +
            "MSYS2 and the packages listed in scripts/win.mak, or give " +
            "its folder with -Msys2.")
        exit 1
    }
}

# What the package is named after, or nothing if a tracked file has changed.
function Get-SourceState {
    & $git -C $top diff --quiet HEAD
    if ($LASTEXITCODE -ne 0) { return }
    $commit = & $git -C $top rev-parse HEAD
    $branch = & $git -C $top rev-parse --abbrev-ref HEAD
    $tag = & $git -C $top describe --tags --always --exclude 'deb-*'
    "$commit $branch $tag"
}

# The stamp holds the source state and the name of the package made from it.
$state = Get-SourceState
if ($state -and -not $Force -and -not $MakeArgs -and
    (Test-Path -LiteralPath $stamp)) {
    $built, $package = Get-Content -LiteralPath $stamp
    if ($built -eq $state -and $package -and
        (Test-Path -LiteralPath (Join-Path $top $package))) {
        Write-Host "$package is up to date"
        exit 0
    }
}
if (Test-Path -LiteralPath $stamp) { Remove-Item -LiteralPath $stamp }

$settings = @{
    MSYSTEM         = 'UCRT64'
    CHERE_INVOKING  = '1'        # stay in the current folder
    MSYS2_PATH_TYPE = 'minimal'  # leave the PATH of Windows out
}
$saved = @{}
foreach ($name in $settings.Keys) {
    $saved[$name] = [Environment]::GetEnvironmentVariable($name)
    [Environment]::SetEnvironmentVariable($name, $settings[$name])
}
$started = Get-Date
Push-Location -LiteralPath $top
try {
    # Windows PowerShell drops double quotes inside an argument. An empty IFS
    # and no globbing keep the arguments whole without them.
    & $bash -lc 'set -f; IFS=; exec make $@' make win @MakeArgs
    $status = $LASTEXITCODE
} finally {
    Pop-Location
    foreach ($name in $saved.Keys) {
        [Environment]::SetEnvironmentVariable($name, $saved[$name])
    }
}
if ($status -ne 0) { exit $status }

# No stamp for a build with other settings, or if the source changed meanwhile.
if ($state -and -not $MakeArgs -and $state -eq (Get-SourceState)) {
    $package = Get-ChildItem -Path (Join-Path $top 'qemu-e200-*.exe') |
        Where-Object { $_.LastWriteTime -ge $started } |
        Sort-Object LastWriteTime | Select-Object -Last 1
    if ($package) {
        Set-Content -LiteralPath $stamp -Value $state, $package.Name
    }
}
exit 0
