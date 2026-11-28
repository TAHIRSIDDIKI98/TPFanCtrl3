<#
.SYNOPSIS
    Builds, tests, verifies static CRT hygiene, and packages TPFanCtrl3 Release Candidate ZIP + SHA-256 checksums.
.EXAMPLE
    .\packaging\Build-ReleaseCandidate.ps1 -Version "3.0.0-rc1" -Arch x64
#>
[CmdletBinding()]
param(
    [string]$Version = "3.0.0-rc1",
    [ValidateSet("x64", "ARM64")]
    [string]$Arch = "x64",
    [switch]$SkipTests
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Push-Location $RepoRoot

try {
    # Ensure CMake is reachable if installed in default location
    $cmakeDefault = "C:\Program Files\CMake\bin"
    if (-not (Get-Command cmake -ErrorAction SilentlyContinue) -and (Test-Path $cmakeDefault)) {
        $env:PATH = "$cmakeDefault;$env:PATH"
    }

    if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
        throw "CMake >= 3.25 was not found on PATH. Install CMake or run from Developer PowerShell."
    }

    $preset = if ($Arch -eq "ARM64") { "arm64-release" } else { "x64-release" }
    $buildDir = Join-Path $RepoRoot "build\$($Arch.ToLower())"
    $exePath = Join-Path $buildDir "Release\TPFanCtrl3.exe"

    Write-Host "==> Configuring CMake preset '$preset' (C++26 /MT)..." -ForegroundColor Cyan
    & cmake --preset $preset
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)." }

    Write-Host "==> Building Release ($Arch) cleanly..." -ForegroundColor Cyan
    & cmake --build --preset $preset --clean-first
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed ($LASTEXITCODE)." }

    if (-not $SkipTests -and $Arch -eq "x64") {
        Write-Host "==> Running ctest suite..." -ForegroundColor Cyan
        & ctest --test-dir $buildDir -C Release --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "ctest failed ($LASTEXITCODE)." }
    }

    if (-not (Test-Path $exePath)) {
        throw "Expected binary not found: $exePath"
    }

    # Verify static /MT CRT linkage if dumpbin is available
    $dumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
    if (-not $dumpbin) {
        $dumpbin = Get-ChildItem "C:\Program Files*\Microsoft Visual Studio" -Recurse -Filter "dumpbin.exe" -ErrorAction SilentlyContinue |
                   Where-Object { $_.FullName -match "Hostx64\\x64" } |
                   Select-Object -First 1 -ExpandProperty FullName
    }

    if ($dumpbin) {
        Write-Host "==> Verifying /MT static CRT via dumpbin..." -ForegroundColor Cyan
        $deps = & $dumpbin /dependents $exePath | Out-String
        $forbidden = @("VCRUNTIME140.dll", "VCRUNTIME140_1.dll", "MSVCP140.dll", "ucrtbase.dll")
        foreach ($dll in $forbidden) {
            if ($deps -match [regex]::Escape($dll)) {
                throw "Static CRT verification FAILED: $exePath depends on $dll!"
            }
        }
        Write-Host "    PASS: Zero forbidden VC runtime DLLs found." -ForegroundColor Green
    } else {
        Write-Warning "dumpbin.exe not found on PATH; run 'dumpbin /dependents $exePath' manually before releasing."
    }

    $distRoot = Join-Path $RepoRoot "dist"
    $pkgName = "TPFanCtrl3-v$Version-win-$($Arch.ToLower())"
    $stageDir = Join-Path $distRoot $pkgName
    $zipPath = Join-Path $distRoot "$pkgName.zip"
    $hashFile = Join-Path $distRoot "SHA256SUMS.txt"

    if (Test-Path $stageDir) { Remove-Item $stageDir -Recurse -Force }
    if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
    New-Item -ItemType Directory -Path $stageDir -Force | Out-Null

    Copy-Item $exePath (Join-Path $stageDir "TPFanCtrl3.exe")
    Copy-Item (Join-Path $RepoRoot "LICENSE") (Join-Path $stageDir "LICENSE.txt")
    Copy-Item (Join-Path $PSScriptRoot "Install-TPFanCtrl3.ps1") (Join-Path $stageDir "Install-TPFanCtrl3.ps1")
    Copy-Item (Join-Path $PSScriptRoot "Uninstall-TPFanCtrl3.ps1") (Join-Path $stageDir "Uninstall-TPFanCtrl3.ps1")

    @"
TPFanCtrl3 v$Version ($Arch) - Release Candidate Package
=========================================================

Quick Portable Run (No Install Required):
  1. Right-click TPFanCtrl3.exe -> Run as administrator
     (Admin elevation is required for WMI ACPI thermal zones & PawnIO Direct EC.)

Full System Installation (Program Files + Start Menu + Optional Service):
  1. Open an elevated PowerShell window in this folder.
  2. Run:
       powershell -ExecutionPolicy Bypass -File .\Install-TPFanCtrl3.ps1
     (Add -InstallService to register the headless Session-0 Windows Service.)

For HVCI / Core Isolation Direct EC Fan Control & RPM Tachometer:
  Install signed PawnIO 2.2+ and copy LpcThinkpadEC.bin / LpcACPIEC.bin modules
  into C:\Program Files\PawnIO\ before launching TPFanCtrl3.exe.

Uninstall:
  powershell -ExecutionPolicy Bypass -File .\Uninstall-TPFanCtrl3.ps1
"@ | Set-Content -Path (Join-Path $stageDir "INSTALL.txt") -Encoding UTF8

    Compress-Archive -Path "$stageDir\*" -DestinationPath $zipPath -CompressionLevel Optimal

    $exeHash = (Get-FileHash (Join-Path $stageDir "TPFanCtrl3.exe") -Algorithm SHA256).Hash.ToLowerInvariant()
    $zipHash = (Get-FileHash $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    @(
        "$exeHash  $pkgName/TPFanCtrl3.exe"
        "$zipHash  $pkgName.zip"
    ) | Set-Content -Path $hashFile -Encoding ASCII

    Write-Host ""
    Write-Host "Release Candidate packaged successfully:" -ForegroundColor Green
    Write-Host "  Executable : $stageDir\TPFanCtrl3.exe"
    Write-Host "  Archive    : $zipPath"
    Write-Host "  Checksums  : $hashFile"
}
finally {
    Pop-Location
}
