<#
.SYNOPSIS
    Loads MSVC (vcvars64.bat), CMake, Ninja, LLVM, and vcpkg into the current PowerShell session.
.DESCRIPTION
    Dot-source this script before running Ninja/MSVC CMake presets from PowerShell:
        . .\scripts\dev-env.ps1
#>

$prevErrorActionPreference = $ErrorActionPreference
$ErrorActionPreference = 'Stop'

try {

# Preserve user-configured VCPKG_ROOT (vcvars64.bat sets VCPKG_ROOT to VS's read-only VC\vcpkg).
$userVcpkgRoot = [Environment]::GetEnvironmentVariable('VCPKG_ROOT', 'User')
$preVcpkgRoot = if ($env:VCPKG_ROOT -and ($env:VCPKG_ROOT -notlike '*\Microsoft Visual Studio\*\VC\vcpkg*')) {
    $env:VCPKG_ROOT
} elseif ($userVcpkgRoot) {
    $userVcpkgRoot
} elseif (Test-Path 'C:\Users\david\vcpkg') {
    'C:\Users\david\vcpkg'
} else {
    $null
}

# Locate Visual Studio installation via vswhere, with fallback to VS 2022 Community.
$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1
}
if (-not $vsPath -and (Test-Path 'C:\Program Files\Microsoft Visual Studio\2022\Community')) {
    $vsPath = 'C:\Program Files\Microsoft Visual Studio\2022\Community'
}

if (-not $vsPath) {
    Write-Warning 'Visual Studio with C++ x64 build tools was not found.'
} else {
    $vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
    if (Test-Path $vcvars) {
        $envLines = cmd.exe /c "`"$vcvars`" >nul && set"
        foreach ($line in $envLines) {
            if ($line -match '^([^=]+)=(.*)$') {
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
            }
        }
    } else {
        Write-Warning "vcvars64.bat not found at: $vcvars"
    }
}

# Restore preferred VCPKG_ROOT over vcvars64.bat's bundled VC\vcpkg.
if ($preVcpkgRoot -and (Test-Path $preVcpkgRoot)) {
    $env:VCPKG_ROOT = $preVcpkgRoot
}

# Ensure standalone vcpkg, VS CMake, VS Ninja, and LLVM are on the session PATH (with standalone vcpkg taking precedence).
$toolDirs = @(
    $env:VCPKG_ROOT,
    'C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin',
    'C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja',
    'C:\Program Files\LLVM\bin'
) | Where-Object { $_ -and (Test-Path $_) }

$currentEntries = $env:Path -split ';' | Where-Object { $_ }
$prefixEntries = @()
foreach ($dir in $toolDirs) {
    if ($dir -eq $env:VCPKG_ROOT) {
        # Prepend standalone vcpkg ahead of VS's bundled VC\vcpkg.
        $currentEntries = @($currentEntries | Where-Object { $_.TrimEnd('\') -ine $dir.TrimEnd('\') })
        $prefixEntries += $dir
    } elseif ($currentEntries -notcontains $dir) {
        $currentEntries += $dir
    }
}
$env:Path = ($prefixEntries + $currentEntries) -join ';'

Write-Host 'WOPE dev environment loaded:' -ForegroundColor Cyan
if (Get-Command cmake -ErrorAction SilentlyContinue) {
    Write-Host "  cmake : $((cmake --version | Select-Object -First 1))"
}
if (Get-Command ninja -ErrorAction SilentlyContinue) {
    Write-Host "  ninja : $(ninja --version)"
}
if (Get-Command cl -ErrorAction SilentlyContinue) {
    $clVersion = cmd.exe /c "cl 2>&1" | Select-Object -First 1
    Write-Host "  cl    : $clVersion"
}
if (Get-Command clang -ErrorAction SilentlyContinue) {
    Write-Host "  clang : $((clang --version | Select-Object -First 1))"
}
if (Get-Command vcpkg -ErrorAction SilentlyContinue) {
    Write-Host "  vcpkg : $((vcpkg --version | Select-Object -First 1)) (VCPKG_ROOT=$env:VCPKG_ROOT)"
}
} finally {
    $ErrorActionPreference = $prevErrorActionPreference
}
