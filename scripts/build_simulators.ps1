<#
.SYNOPSIS
    Automated Simulator Builder & Installer for Windows (QEMU 11.1.3 & Renode v1.17.0).

.DESCRIPTION
    Compiles and optionally installs QEMU and Renode directly from the in-tree sources on Windows
    using MSYS2 / MinGW-w64 and .NET SDK.

.PARAMETER All
    Build both QEMU and Renode (default).

.PARAMETER Qemu
    Build only QEMU 11.1.3 (.exe).

.PARAMETER Renode
    Build only Renode v1.17.0 (.exe).

.PARAMETER BuildOnly
    Only compile executables in the build folder without installing to system (default).

.PARAMETER Install
    Install compiled executables to the destination folder and update User PATH.

.PARAMETER Clean
    Clean build artifacts before building.

.PARAMETER Jobs
    Number of parallel compilation threads (default: logical CPU count).

.PARAMETER InstallDir
    Target installation directory (default: %LOCALAPPDATA%\Programs\mcu-simulators).

.EXAMPLE
    .\scripts\build_simulators.ps1
    Compiles both simulators in out-of-source build directories.

.EXAMPLE
    .\scripts\build_simulators.ps1 -Qemu -Install
    Compiles QEMU and installs to %LOCALAPPDATA%\Programs\mcu-simulators\qemu.
#>

[CmdletBinding()]
param(
    [switch]$All,
    [switch]$Qemu,
    [switch]$Renode,
    [switch]$BuildOnly,
    [switch]$Install,
    [switch]$Clean,
    [int]$Jobs = 0,
    [string]$InstallDir = "$env:LOCALAPPDATA\Programs\mcu-simulators",
    [string]$QemuTargets = "arm-softmmu,rx-softmmu,riscv32-softmmu,riscv64-softmmu,aarch64-softmmu",
    [switch]$Help
)

if ($Help) {
    Get-Help $MyInvocation.MyCommand.Path -Detailed
    exit 0
}

$ErrorActionPreference = "Stop"

# Auto-detect script & repo directories
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = Split-Path -Parent $ScriptDir

$QemuSrc = Join-Path $RepoRoot "simulators\qemu"
$RenodeSrc = Join-Path $RepoRoot "simulators\renode"

# Defaults
if (-not $Qemu -and -not $Renode) {
    $All = $true
}
if ($All) {
    $Qemu = $true
    $Renode = $true
}

if ($Jobs -le 0) {
    $Jobs = [System.Environment]::ProcessorCount
}

Write-Host "======================================================================" -ForegroundColor Cyan
Write-Host "      MCU SIMULATION ECOSYSTEM - WINDOWS BUILD & INSTALLER            " -ForegroundColor Cyan
Write-Host "======================================================================" -ForegroundColor Cyan
Write-Host "  * QEMU Target:   $(if ($Qemu) { 'ENABLED' } else { 'DISABLED' })" -ForegroundColor $(if ($Qemu) { 'Green' } else { 'DarkGray' })
Write-Host "  * Renode Target: $(if ($Renode) { 'ENABLED' } else { 'DISABLED' })" -ForegroundColor $(if ($Renode) { 'Green' } else { 'DarkGray' })
Write-Host "  * Clean Build:   $(if ($Clean) { 'YES' } else { 'NO' })" -ForegroundColor $(if ($Clean) { 'Yellow' } else { 'DarkGray' })
Write-Host "  * Installation:  $(if ($Install) { "YES ($InstallDir)" } else { 'BUILD ONLY' })" -ForegroundColor $(if ($Install) { 'Green' } else { 'DarkGray' })
Write-Host "  * Parallel Jobs: $Jobs" -ForegroundColor White
Write-Host "----------------------------------------------------------------------" -ForegroundColor Cyan

# -----------------------------------------------------------------------------
# Toolchain Detection (MSYS2 / MinGW-w64 / dotnet)
# -----------------------------------------------------------------------------
$MsysPaths = @(
    "C:\msys64\mingw64\bin",
    "C:\msys64\ucrt64\bin",
    "C:\msys64\usr\bin"
)
foreach ($p in $MsysPaths) {
    if (Test-Path $p -and -not ($env:Path -split ';' -contains $p)) {
        Write-Host "[*] Adding MSYS2 toolchain to PATH: $p" -ForegroundColor DarkGray
        $env:Path = "$p;$env:Path"
    }
}

# -----------------------------------------------------------------------------
# 1. BUILD QEMU 11.1.3 FOR WINDOWS
# -----------------------------------------------------------------------------
if ($Qemu) {
    Write-Host ""
    Write-Host ">>> [1/2] Building QEMU 11.1.3 for Windows..." -ForegroundColor Cyan

    $QemuBuildDir = Join-Path $QemuSrc "build-win"
    
    if ($Clean -and (Test-Path $QemuBuildDir)) {
        Write-Host "[*] Cleaning QEMU build directory: $QemuBuildDir" -ForegroundColor Yellow
        Remove-Item -Recurse -Force $QemuBuildDir
    }

    if (-not (Test-Path $QemuBuildDir)) {
        New-Item -ItemType Directory -Path $QemuBuildDir | Out-Null
    }

    Push-Location $QemuBuildDir
    try {
        if (-not (Test-Path "build.ninja")) {
            Write-Host "[*] Configuring QEMU build with Python/Meson..." -ForegroundColor White
            $ConfigureScript = Join-Path $QemuSrc "configure"
            
            # Check for bash/MSYS2 environment to run configure
            if (Get-Command "bash.exe" -ErrorAction SilentlyContinue) {
                & bash -c "../configure --target-list=$QemuTargets --enable-debug --disable-docs"
            } else {
                Write-Host "[!] MSYS2 bash not found in PATH. Please run from MSYS2 MINGW64 terminal or install MSYS2." -ForegroundColor Red
                exit 1
            }
        }

        Write-Host "[*] Compiling QEMU binaries with Ninja ($Jobs jobs)..." -ForegroundColor White
        & ninja -j $Jobs

        Write-Host " QEMU Windows build successful!" -ForegroundColor Green

        if ($Install) {
            $QemuInstallBin = Join-Path $InstallDir "qemu\bin"
            Write-Host "[*] Installing QEMU to $QemuInstallBin..." -ForegroundColor White
            if (-not (Test-Path $QemuInstallBin)) {
                New-Item -ItemType Directory -Force -Path $QemuInstallBin | Out-Null
            }

            Get-ChildItem -Path . -Filter "qemu-system-*.exe" | ForEach-Object {
                Copy-Item -Force $_.FullName $QemuInstallBin
                Write-Host "  -> Installed: $($_.Name)" -ForegroundColor DarkGreen
            }

            # Optional: Add to user PATH
            $UserPath = [Environment]::GetEnvironmentVariable("Path", "User")
            if ($UserPath -notlike "*$QemuInstallBin*") {
                Write-Host "[*] Adding $QemuInstallBin to User PATH..." -ForegroundColor Yellow
                [Environment]::SetEnvironmentVariable("Path", "$UserPath;$QemuInstallBin", "User")
            }
            Write-Host " QEMU successfully installed and registered in User PATH!" -ForegroundColor Green
        }
    } finally {
        Pop-Location
    }
}

# -----------------------------------------------------------------------------
# 2. BUILD RENODE v1.17.0 FOR WINDOWS
# -----------------------------------------------------------------------------
if ($Renode) {
    Write-Host ""
    Write-Host ">>> [2/2] Building Renode v1.17.0 for Windows..." -ForegroundColor Cyan

    Push-Location $RenodeSrc
    try {
        if ($Clean) {
            Write-Host "[*] Cleaning Renode build output..." -ForegroundColor Yellow
            if (Test-Path "output") { Remove-Item -Recurse -Force "output" }
            if (Test-Path "bin") { Remove-Item -Recurse -Force "bin" }
        }

        # Check for build.bat or run build.sh via MSYS2 bash
        if (Test-Path "build.bat") {
            Write-Host "[*] Executing build.bat --skip-fetch..." -ForegroundColor White
            & .\build.bat --skip-fetch
        } elseif (Get-Command "bash.exe" -ErrorAction SilentlyContinue) {
            Write-Host "[*] Executing ./build.sh --skip-fetch via MSYS2 bash..." -ForegroundColor White
            & bash -c "./build.sh --skip-fetch"
        } else {
            Write-Host "[!] Unable to locate build.bat or bash.exe for Renode build." -ForegroundColor Red
            exit 1
        }

        Write-Host " Renode Windows build successful!" -ForegroundColor Green

        if ($Install) {
            $RenodeInstallDir = Join-Path $InstallDir "renode"
            Write-Host "[*] Installing Renode to $RenodeInstallDir..." -ForegroundColor White
            if (-not (Test-Path $RenodeInstallDir)) {
                New-Item -ItemType Directory -Force -Path $RenodeInstallDir | Out-Null
            }

            $ReleaseDir = Join-Path $RenodeSrc "output\bin\Release"
            if (Test-Path $ReleaseDir) {
                Copy-Item -Recurse -Force "$ReleaseDir\*" $RenodeInstallDir
            }

            $UserPath = [Environment]::GetEnvironmentVariable("Path", "User")
            if ($UserPath -notlike "*$RenodeInstallDir*") {
                Write-Host "[*] Adding $RenodeInstallDir to User PATH..." -ForegroundColor Yellow
                [Environment]::SetEnvironmentVariable("Path", "$UserPath;$RenodeInstallDir", "User")
            }
            Write-Host " Renode successfully installed and registered in User PATH!" -ForegroundColor Green
        }
    } finally {
        Pop-Location
    }
}

Write-Host ""
Write-Host "======================================================================" -ForegroundColor Green
Write-Host " BUILD & INSTALLATION PIPELINE COMPLETED SUCCESSFULLY!                " -ForegroundColor Green
Write-Host "======================================================================" -ForegroundColor Green
