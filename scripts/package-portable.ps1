<#
.SYNOPSIS
    Packages a clean, audited, zero-install portable Windows x64 Release bundle and ZIP for Aidiediepaste.

.PARAMETER BuildDir
    Path to the Release CMake build directory containing Aidiediepaste.exe (default: build/local-release,
    falling back to build/windows-x64-release).

.PARAMETER QtDir
    Optional path to the Qt 6 kit root (e.g. C:\Qt\6.12.1\msvc2022_64). If omitted, auto-detected from
    CMakeCache.txt in BuildDir or the QT6_DIR environment variable.

.PARAMETER OutputDir
    Output directory for the staged folder and portable ZIP archive (default: dist).

.PARAMETER Version
    Override release version string. If omitted, parsed from CMakeLists.txt project(... VERSION x.y.z).

.PARAMETER BundleVcRuntime
    Optional switch to also copy app-local MSVC CRT DLLs (msvcp140.dll, vcruntime140.dll, vcruntime140_1.dll)
    from Visual Studio Redist for zero-prerequisite execution on clean Windows installations.
#>
[CmdletBinding()]
param(
    [string]$BuildDir = "",
    [string]$QtDir = "",
    [string]$OutputDir = "dist",
    [string]$Version = "",
    [switch]$BundleVcRuntime
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

# 1. Resolve BuildDir
if ([string]::IsNullOrWhiteSpace($BuildDir)) {
    $candidates = @(
        (Join-Path $RepoRoot "build\local-release"),
        (Join-Path $RepoRoot "build\windows-x64-release")
    )
    foreach ($candidate in $candidates) {
        if (Test-Path (Join-Path $candidate "Aidiediepaste.exe")) {
            $BuildDir = $candidate
            break
        }
    }
    if ([string]::IsNullOrWhiteSpace($BuildDir)) {
        throw "Could not locate Release build directory containing Aidiediepaste.exe. Pass -BuildDir explicitly."
    }
} elseif (-not [System.IO.Path]::IsPathRooted($BuildDir)) {
    $BuildDir = Join-Path $RepoRoot $BuildDir
}
$BuildDir = (Resolve-Path $BuildDir).Path

$ExeSource = Join-Path $BuildDir "Aidiediepaste.exe"
if (-not (Test-Path $ExeSource)) {
    throw "Aidiediepaste.exe not found in '$BuildDir'. Build the Release preset first."
}

# 2. Resolve Version from CMakeLists.txt if not provided
if ([string]::IsNullOrWhiteSpace($Version)) {
    $cmakeContent = Get-Content -Raw (Join-Path $RepoRoot "CMakeLists.txt")
    if ($cmakeContent -match "project\s*\(\s*Aidiediepaste[\s\S]*?VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)") {
        $Version = $Matches[1]
    } else {
        $Version = "0.1.0"
    }
}

# 3. Auto-detect Qt kit root from parameter, CMakeCache.txt, or environment
if ([string]::IsNullOrWhiteSpace($QtDir)) {
    $cachePath = Join-Path $BuildDir "CMakeCache.txt"
    if (Test-Path $cachePath) {
        $cacheLines = Get-Content $cachePath
        $qt6DirLine = $cacheLines | Where-Object { $_ -match "^Qt6_DIR:PATH=(.+)$" } | Select-Object -First 1
        if ($qt6DirLine -and $qt6DirLine -match "^Qt6_DIR:PATH=(.+)$") {
            # Qt6_DIR points to <qt_root>/lib/cmake/Qt6
            $qt6CmakeDir = $Matches[1]
            $QtDir = (Resolve-Path (Join-Path $qt6CmakeDir "..\..\..")).Path
        }
    }
}
if ([string]::IsNullOrWhiteSpace($QtDir) -and -not [string]::IsNullOrWhiteSpace($env:QT6_DIR)) {
    $QtDir = $env:QT6_DIR
}
if ([string]::IsNullOrWhiteSpace($QtDir)) {
    throw "Could not determine Qt 6 kit path. Pass -QtDir or configure via CMake first."
}

$WinDeployQt = Join-Path $QtDir "bin\windeployqt.exe"
if (-not (Test-Path $WinDeployQt)) {
    throw "windeployqt.exe not found at '$WinDeployQt'."
}

# 4. Prepare clean staging directory
if (-not [System.IO.Path]::IsPathRooted($OutputDir)) {
    $OutputDir = Join-Path $RepoRoot $OutputDir
}
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null

$PackageName = "Aidiediepaste-$Version-win64-portable"
$StageDir = Join-Path $OutputDir $PackageName
$ZipPath = Join-Path $OutputDir "$PackageName.zip"

if (Test-Path $StageDir) {
    Remove-Item -Recurse -Force $StageDir
}
if (Test-Path $ZipPath) {
    Remove-Item -Force $ZipPath
}
New-Item -ItemType Directory -Force -Path $StageDir | Out-Null

Copy-Item -Path $ExeSource -Destination (Join-Path $StageDir "Aidiediepaste.exe")

# 5. Deploy required Qt 6 shared libraries and plugins via windeployqt
Write-Host "Running windeployqt from '$WinDeployQt'..."
$deployArgs = @(
    "--release",
    "--no-translations",
    "--no-system-d3d-compiler",
    "--no-opengl-sw",
    "--no-quick-import",
    "--no-compiler-runtime",
    "--dir", $StageDir,
    (Join-Path $StageDir "Aidiediepaste.exe")
)
& $WinDeployQt @deployArgs
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt failed with exit code $LASTEXITCODE."
}

# 6. Prune unused runtime plugins/DLLs not used in Milestone 2
# Keep ONLY audited imageformats\qjpeg.dll (required for Save to JPEG); prune all other imageformats.
$imageFormatsDir = Join-Path $StageDir "imageformats"
if (Test-Path $imageFormatsDir) {
    Get-ChildItem -Path $imageFormatsDir -File | Where-Object { $_.Name -ne "qjpeg.dll" } | Remove-Item -Force
}
$unusedSubdirs = @("iconengines", "generic", "networkinformation", "tls", "translations")
foreach ($subdir in $unusedSubdirs) {
    $targetSubdir = Join-Path $StageDir $subdir
    if (Test-Path $targetSubdir) {
        Remove-Item -Recurse -Force $targetSubdir
    }
}
$unusedDlls = @("Qt6Svg.dll", "Qt6Network.dll", "d3dcompiler_47.dll", "opengl32sw.dll")
foreach ($dll in $unusedDlls) {
    $targetDll = Join-Path $StageDir $dll
    if (Test-Path $targetDll) {
        Remove-Item -Force $targetDll
    }
}

# Optional app-local MSVC CRT deployment
if ($BundleVcRuntime) {
    $vcToolsRedistDir = $env:VCToolsRedistDir
    if ([string]::IsNullOrWhiteSpace($vcToolsRedistDir) -or -not (Test-Path $vcToolsRedistDir)) {
        throw "-BundleVcRuntime requires VCToolsRedistDir (run from Visual Studio x64 Developer shell)."
    }
    $crtDir = Get-ChildItem -Path (Join-Path $vcToolsRedistDir "x64") -Directory |
        Where-Object { $_.Name -match "^Microsoft\.VC\d+\.CRT$" } |
        Sort-Object Name -Descending |
        Select-Object -First 1
    if ($null -eq $crtDir) {
        throw "Could not find Microsoft.VC*.CRT under '$vcToolsRedistDir\x64'."
    }
    foreach ($crtDll in @("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll")) {
        $src = Join-Path $crtDir.FullName $crtDll
        if (Test-Path $src) {
            Copy-Item -Path $src -Destination (Join-Path $StageDir $crtDll)
        }
    }
}

# 7. Enforce strict audited binary allowlist (prevents unaudited Qt modules/plugins from shipping)
$allowedBinaries = @(
    "Aidiediepaste.exe",
    "Qt6Core.dll",
    "Qt6Gui.dll",
    "Qt6Widgets.dll",
    "platforms\qwindows.dll",
    "styles\qmodernwindowsstyle.dll",
    "imageformats\qjpeg.dll"
)
if ($BundleVcRuntime) {
    $allowedBinaries += @("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll")
}

$stagedBinaries = Get-ChildItem -Path $StageDir -Recurse -File |
    Where-Object { $_.Extension -in @(".exe", ".dll") } |
    ForEach-Object { $_.FullName.Substring($StageDir.Length + 1) }

$unexpected = @($stagedBinaries | Where-Object { $allowedBinaries -notcontains $_ })
if ($unexpected.Count -gt 0) {
    throw "Unaudited binaries detected in staged bundle: $($unexpected -join ', '). Audit their Qt 6.12.1 SBOM licenses before adding to allowlist."
}

$requiredBinaries = @(
    "Aidiediepaste.exe",
    "Qt6Core.dll",
    "Qt6Gui.dll",
    "Qt6Widgets.dll",
    "platforms\qwindows.dll",
    "imageformats\qjpeg.dll"
)
$missing = @($requiredBinaries | Where-Object { $stagedBinaries -notcontains $_ })
if ($missing.Count -gt 0) {
    throw "Required runtime binaries missing from staged bundle: $($missing -join ', ')."
}

# 8. Copy LICENSE and audited THIRD_PARTY_LICENSES/
Copy-Item -Path (Join-Path $RepoRoot "LICENSE") -Destination (Join-Path $StageDir "LICENSE")
$LicensesDest = Join-Path $StageDir "THIRD_PARTY_LICENSES"
New-Item -ItemType Directory -Force -Path $LicensesDest | Out-Null
Copy-Item -Path (Join-Path $RepoRoot "third_party_licenses\*") -Destination $LicensesDest -Recurse

# 9. Create portable ZIP archive
Write-Host "Creating portable ZIP '$ZipPath'..."
Compress-Archive -Path $StageDir -DestinationPath $ZipPath -CompressionLevel Optimal -Force

# 10. Print summary
Write-Host ""
Write-Host "Portable bundle staged successfully: $StageDir"
Write-Host "Portable ZIP created:                $ZipPath"
Write-Host ""
Get-ChildItem -Path $StageDir -Recurse -File |
    Select-Object @{ Name = "RelativePath"; Expression = { $_.FullName.Substring($StageDir.Length + 1) } },
                  @{ Name = "SizeKB"; Expression = { [math]::Round($_.Length / 1KB, 1) } } |
    Format-Table -AutoSize
