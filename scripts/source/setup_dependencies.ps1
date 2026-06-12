# Iskur Engine
# Copyright (c) 2025-2026 Tristan Marrec
# SPDX-License-Identifier: MIT

param(
    [Parameter(Mandatory = $false)]
    [string]$ManifestPath,

    [Parameter(Mandatory = $false)]
    [string]$CacheDir,

    [switch]$Force
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "common.ps1")

$repoRoot = Get-RepoRoot
if ([string]::IsNullOrWhiteSpace($ManifestPath)) {
    $ManifestPath = Join-Path $repoRoot "third_party\dependencies.json"
}
if ([string]::IsNullOrWhiteSpace($CacheDir)) {
    $CacheDir = Join-Path $repoRoot "build\dependency_cache"
}

function Fail([string]$Message) {
    Write-Host "ERROR: $Message"
    exit 1
}

function Get-DependencyStampPath([string]$Dir) {
    return Join-Path $Dir "ISKUR_DEPENDENCY_VERSION.txt"
}

function Get-StagedValue([string]$Dir, [string]$Key) {
    $stamp = Get-DependencyStampPath -Dir $Dir
    if (-not (Test-Path -LiteralPath $stamp)) { return $null }

    $lines = Get-Content -LiteralPath $stamp -ErrorAction SilentlyContinue
    foreach ($line in $lines) {
        $prefix = "$Key="
        if ($line -like "$prefix*") {
            return $line.Substring($prefix.Length)
        }
    }

    return $null
}

function Test-StagedDependency($Dependency, [string]$DestinationPath) {
    if (-not (Test-Path -LiteralPath $DestinationPath)) {
        return $false
    }

    $name = Get-StagedValue -Dir $DestinationPath -Key "name"
    $version = Get-StagedValue -Dir $DestinationPath -Key "version"
    $url = Get-StagedValue -Dir $DestinationPath -Key "url"
    $sha256 = Get-StagedValue -Dir $DestinationPath -Key "sha256"

    return ($name -eq $Dependency.name) -and `
        ($version -eq $Dependency.version) -and `
        ($url -eq $Dependency.url) -and `
        ($sha256 -eq $Dependency.sha256)
}

function Get-Sha256([string]$Path) {
    return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash.ToLowerInvariant()
}

function Verify-ArchiveHash($Dependency, [string]$ArchivePath) {
    $actualHash = Get-Sha256 -Path $ArchivePath
    $expectedHash = [string]$Dependency.sha256
    if ($actualHash -ne $expectedHash) {
        Fail ("SHA-256 mismatch for {0}. Expected {1}, got {2}." -f $Dependency.name, $expectedHash, $actualHash)
    }
}

function Clear-DirectoryIfPresent([string]$Path, [bool]$BestEffort = $false) {
    if (Test-Path -LiteralPath $Path) {
        Get-ChildItem -LiteralPath $Path -Recurse -Force | ForEach-Object {
            $_.Attributes = "Normal"
        }
        try {
            Remove-Item -LiteralPath $Path -Recurse -Force
        }
        catch {
            if (-not $BestEffort) {
                throw
            }
            Start-Sleep -Milliseconds 500
            try {
                Remove-Item -LiteralPath $Path -Recurse -Force
            }
            catch {
                return
            }
        }
    }
}

function Stage-Dependency($Dependency) {
    $destinationPath = Join-Path $repoRoot ([string]$Dependency.destination)
    if (Test-StagedDependency -Dependency $Dependency -DestinationPath $destinationPath) {
        Write-Host ("{0} {1} already staged. Skipping." -f $Dependency.name, $Dependency.version)
        return
    }

    if (Test-Path -LiteralPath $destinationPath) {
        $stamp = Get-DependencyStampPath -Dir $destinationPath
        if (-not (Test-Path -LiteralPath $stamp) -and (-not $Force)) {
            Write-Host ("{0} already exists without a dependency stamp. Leaving it in place. Use -Force to overwrite." -f $Dependency.destination)
            return
        }

        if (-not $Force) {
            Fail ("{0} is staged for a different dependency version. Use -Force to overwrite." -f $Dependency.destination)
        }
    }

    New-Item -ItemType Directory -Force -Path $CacheDir | Out-Null

    $archivePath = Join-Path $CacheDir ([string]$Dependency.archive)
    if (Test-Path -LiteralPath $archivePath) {
        Verify-ArchiveHash -Dependency $Dependency -ArchivePath $archivePath
    }
    else {
        Write-Host ("Downloading {0} {1}..." -f $Dependency.name, $Dependency.version)
        Download-FileWithProgress -SourceUrl ([string]$Dependency.url) -DestinationPath $archivePath -Activity ("Downloading {0}" -f $Dependency.name) | Out-Null
        Verify-ArchiveHash -Dependency $Dependency -ArchivePath $archivePath
    }

    $stageRoot = Join-Path $CacheDir ("stage-" + [System.Guid]::NewGuid().ToString("N"))
    $finalStagePath = Join-Path $CacheDir ("ready-" + [System.Guid]::NewGuid().ToString("N"))

    try {
        New-Item -ItemType Directory -Force -Path $stageRoot | Out-Null
        Write-Host ("Extracting {0}..." -f $Dependency.name)
        Expand-Archive -LiteralPath $archivePath -DestinationPath $stageRoot -Force

        $sourceRoot = $stageRoot
        if ([bool]$Dependency.stripRootDirectory) {
            $rootEntries = @(Get-ChildItem -LiteralPath $stageRoot -Force)
            if (($rootEntries.Count -ne 1) -or (-not $rootEntries[0].PSIsContainer)) {
                Fail ("{0} archive did not contain a single root directory to strip." -f $Dependency.name)
            }
            $sourceRoot = $rootEntries[0].FullName
        }

        New-Item -ItemType Directory -Force -Path $finalStagePath | Out-Null
        $sourceItems = @(Get-ChildItem -LiteralPath $sourceRoot -Force)
        if ($sourceItems.Count -gt 0) {
            Copy-Item -LiteralPath $sourceItems.FullName -Destination $finalStagePath -Recurse -Force
        }

        $stamp = Get-DependencyStampPath -Dir $finalStagePath
        $stampLines = @(
            "name=$($Dependency.name)",
            "version=$($Dependency.version)",
            "url=$($Dependency.url)",
            "sha256=$($Dependency.sha256)",
            "timestamp=$(Get-Date -Format o)"
        )
        Set-Content -Path $stamp -Value $stampLines -Encoding UTF8

        $destinationParent = Split-Path -Parent $destinationPath
        New-Item -ItemType Directory -Force -Path $destinationParent | Out-Null
        if (Test-Path -LiteralPath $destinationPath) {
            try {
                Clear-DirectoryIfPresent -Path $destinationPath
                Move-Item -LiteralPath $finalStagePath -Destination $destinationPath -Force
            }
            catch {
                Write-Warning ("Could not replace {0}. Merging staged files into the existing directory." -f $Dependency.destination)
                New-Item -ItemType Directory -Force -Path $destinationPath | Out-Null
                $stagedItems = @(Get-ChildItem -LiteralPath $finalStagePath -Force)
                if ($stagedItems.Count -gt 0) {
                    Copy-Item -LiteralPath $stagedItems.FullName -Destination $destinationPath -Recurse -Force
                }
                Clear-DirectoryIfPresent -Path $finalStagePath -BestEffort $true
            }
        }
        else {
            New-Item -ItemType Directory -Force -Path $destinationPath | Out-Null
            $stagedItems = @(Get-ChildItem -LiteralPath $finalStagePath -Force)
            if ($stagedItems.Count -gt 0) {
                Copy-Item -LiteralPath $stagedItems.FullName -Destination $destinationPath -Recurse -Force
            }
            Clear-DirectoryIfPresent -Path $finalStagePath -BestEffort $true
        }
        Write-Host ("Staged {0} {1}." -f $Dependency.name, $Dependency.version)
    }
    finally {
        Clear-DirectoryIfPresent -Path $stageRoot -BestEffort $true
        Clear-DirectoryIfPresent -Path $finalStagePath -BestEffort $true
    }
}

if (-not (Test-Path -LiteralPath $ManifestPath)) {
    Fail "Missing dependency manifest: $ManifestPath"
}

$manifest = Get-Content -LiteralPath $ManifestPath -Raw | ConvertFrom-Json
foreach ($dependency in $manifest.dependencies) {
    Stage-Dependency -Dependency $dependency
}

Write-Host "Dependency setup completed."
