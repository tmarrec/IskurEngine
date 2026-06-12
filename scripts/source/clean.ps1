# Iskur Engine
# Copyright (c) 2025-2026 Tristan Marrec
# SPDX-License-Identifier: MIT

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "common.ps1")

$repoRoot = Get-RepoRoot

$targets = @(
    "bin",
    "build",
    "data\scenes",
    "third_party\Streamline-2.11.1",
    "third_party\Agility-1.619.3"
)

$errors = 0

foreach ($relativePath in $targets) {
    $fullPath = Join-Path $repoRoot $relativePath
    if (Test-Path $fullPath) {
        try {
            Remove-Item -Path $fullPath -Recurse -Force
            Write-Host "Removed: $relativePath"
        } catch {
            $errors += 1
            Write-Host "ERROR: Failed to remove '$relativePath': $($_.Exception.Message)"
        }
    } else {
        Write-Host "Skipped (not found): $relativePath"
    }
}

if ($errors -gt 0) {
    exit 1
}

Write-Host "Clean completed."
