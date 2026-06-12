# Iskur Engine
# Copyright (c) 2025-2026 Tristan Marrec
# SPDX-License-Identifier: MIT

param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",
    [switch]$NoPause
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "common.ps1")

function PauseIfNeeded([string]$Message) {
    if (-not $NoPause) {
        Read-Host $Message | Out-Null
    }
}

function Fail([string]$Message, [int]$Code = 1) {
    Write-Host "ERROR: $Message"
    PauseIfNeeded "Press Enter to close..."
    exit $Code
}

$root = Get-RepoRoot
$engineBuildDir = Join-Path $root 'build\engine'

if (-not (Test-Path (Join-Path $engineBuildDir 'CMakeCache.txt'))) {
    Fail "Solution not generated. Run scripts\generate_solution.bat first." 1
}

cmake --build $engineBuildDir --config $Config --target IskurEngine
if ($LASTEXITCODE -ne 0) {
    Fail "Build failed (engine, $Config)." $LASTEXITCODE
}

cmake --build $engineBuildDir --config $Config --target IskurScenePacker
if ($LASTEXITCODE -ne 0) {
    Fail "Build failed (packer, $Config)." $LASTEXITCODE
}
