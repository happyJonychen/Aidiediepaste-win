<#
.SYNOPSIS
    Packages a clean, audited, zero-install portable Windows x64 Release bundle, ZIP, and SHA256SUMS.txt for Aidiediepaste.

.PARAMETER BuildDir
    Path to the Release CMake build directory containing Aidiediepaste.exe (default: build/local-release,
    falling back to build/windows-x64-release).

.PARAMETER QtDir
    Optional path to the Qt 6 kit root (e.g. C:\Qt\6.12.1\msvc2022_64). If omitted, auto-detected from
    CMakeCache.txt in BuildDir or the QT_ROOT_DIR / QT6_DIR environment variables.

.PARAMETER OutputDir
    Output directory for the staged folder, portable ZIP archive, and SHA256SUMS.txt (default: dist).

.PARAMETER Version
    Override release version string (optional leading 'v' is stripped, e.g. 'v1.0.0' -> '1.0.0').
    If omitted, parsed from CMakeLists.txt project(... VERSION x.y.z).

.PARAMETER SkipVcRuntime
    Skip bundling app-local MSVC CRT DLLs (by default all 5 required CRT DLLs from Visual Studio Redist
    are bundled for zero-prerequisite execution on clean Windows 10 1903+ / Windows 11 machines).

.PARAMETER OcrAssetsDir
    Path to fetched offline RapidOCR assets directory (default: <repo_root>\third_party\ocr-cache,
    populated via scripts\fetch-ocr-assets.ps1).

.PARAMETER BundleVcRuntime
    Deprecated backward-compatible switch (CRT bundling is now enabled by default unless -SkipVcRuntime is set).
#>
[CmdletBinding()]
param(
    [string]$BuildDir = "",
    [string]$QtDir = "",
    [string]$OutputDir = "dist",
    [string]$Version = "",
    [string]$OcrAssetsDir = "",
    [switch]$SkipVcRuntime,
    [switch]$BundleVcRuntime
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$IncludeVcRuntime = -not $SkipVcRuntime.IsPresent

function Resolve-VcCrtDirectory {
    # 1. Prefer VCToolsRedistDir when running inside a Visual Studio x64 Developer shell (local or CI).
    $candidateRedistRoots = New-Object System.Collections.Generic.List[string]
    if (-not [string]::IsNullOrWhiteSpace($env:VCToolsRedistDir) -and (Test-Path $env:VCToolsRedistDir)) {
        $candidateRedistRoots.Add($env:VCToolsRedistDir)
    }

    # 2. Fallback to vswhere.exe so regular PowerShell sessions work without running vcvarsall.bat first.
    $vswherePath = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswherePath) {
        $vsInstallPaths = & $vswherePath -latest -products * `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -property installationPath
        foreach ($vsPath in @($vsInstallPaths)) {
            if ([string]::IsNullOrWhiteSpace($vsPath)) { continue }
            $msvcRedistBase = Join-Path $vsPath "VC\Redist\MSVC"
            if (-not (Test-Path $msvcRedistBase)) { continue }

            # Filter strictly to numeric version folders (e.g. 14.52.37025) and sort by [version] descending.
            # Never match Debug_NonRedist, oneCore, or non-version directories.
            $versionDirs = Get-ChildItem -Path $msvcRedistBase -Directory |
                Where-Object { $_.Name -match '^\d+(\.\d+)+$' } |
                Sort-Object { [version]$_.Name } -Descending

            foreach ($verDir in $versionDirs) {
                $candidateRedistRoots.Add($verDir.FullName)
            }
        }
    }

    foreach ($redistRoot in $candidateRedistRoots) {
        $x64Dir = Join-Path $redistRoot "x64"
        if (-not (Test-Path $x64Dir)) { continue }

        $crtDir = Get-ChildItem -Path $x64Dir -Directory |
            Where-Object { $_.Name -match '^Microsoft\.VC(\d+)\.CRT$' } |
            Sort-Object { [int]($_.Name -replace '^Microsoft\.VC(\d+)\.CRT$', '$1') } -Descending |
            Select-Object -First 1

        if ($null -ne $crtDir) {
            return $crtDir.FullName
        }
    }

    throw "Could not locate Microsoft.VC*.CRT under VCToolsRedistDir or Visual Studio Redist\MSVC\<version>\x64. Run from a Visual Studio x64 Developer shell or pass -SkipVcRuntime."
}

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

# 2. Resolve and normalize Version (strip optional leading 'v')
if ([string]::IsNullOrWhiteSpace($Version)) {
    $cmakeContent = Get-Content -Raw (Join-Path $RepoRoot "CMakeLists.txt")
    if ($cmakeContent -match "project\s*\(\s*Aidiediepaste[\s\S]*?VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)") {
        $Version = $Matches[1]
    } else {
        $Version = "0.3.0"
    }
}
$Version = $Version.Trim() -replace '^[vV]', ''
if ($Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+([\-+.][0-9A-Za-z.\-]+)?$') {
    throw "Invalid version string '$Version'. Expected semver format X.Y.Z or vX.Y.Z[-prerelease]."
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
if ([string]::IsNullOrWhiteSpace($QtDir) -and -not [string]::IsNullOrWhiteSpace($env:QT_ROOT_DIR)) {
    $QtDir = $env:QT_ROOT_DIR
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
$ZipFileName = "$PackageName.zip"
$ZipPath = Join-Path $OutputDir $ZipFileName
$Sha256Path = Join-Path $OutputDir "SHA256SUMS.txt"

if (Test-Path $StageDir) {
    Remove-Item -Recurse -Force $StageDir
}
if (Test-Path $ZipPath) {
    Remove-Item -Force $ZipPath
}
if (Test-Path $Sha256Path) {
    Remove-Item -Force $Sha256Path
}
New-Item -ItemType Directory -Force -Path $StageDir | Out-Null

Copy-Item -Path $ExeSource -Destination (Join-Path $StageDir "Aidiediepaste.exe")

# 5. Deploy required Qt 6 shared libraries and plugins via windeployqt
Write-Host "Running windeployqt from '$WinDeployQt'..."
$deployArgs = @(
    "--release",
    "--no-translations",
    "--no-system-d3d-compiler",
    "--no-system-dxc-compiler",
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

# 6. Prune unused runtime plugins/DLLs not used in V1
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
$unusedDlls = @("Qt6Svg.dll", "Qt6Network.dll", "d3dcompiler_47.dll", "dxcompiler.dll", "dxil.dll", "opengl32sw.dll")
foreach ($dll in $unusedDlls) {
    $targetDll = Join-Path $StageDir $dll
    if (Test-Path $targetDll) {
        Remove-Item -Force $targetDll
    }
}

# 7. App-local MSVC CRT deployment (verified via dumpbin /dependents on Aidiediepaste.exe + shipped Qt 6.12.1 DLLs)
$vcCrtDlls = @(
    "msvcp140.dll",
    "msvcp140_1.dll",
    "msvcp140_2.dll",
    "vcruntime140.dll",
    "vcruntime140_1.dll"
)
if ($IncludeVcRuntime) {
    $crtDirPath = Resolve-VcCrtDirectory
    Write-Host "Bundling App-Local MSVC CRT DLLs from '$crtDirPath'..."
    foreach ($crtDll in $vcCrtDlls) {
        $src = Join-Path $crtDirPath $crtDll
        if (-not (Test-Path $src)) {
            throw "Required MSVC CRT redistributable '$crtDll' not found in '$crtDirPath'."
        }
        Copy-Item -Path $src -Destination (Join-Path $StageDir $crtDll)
    }
}

# 7b. Stage audited offline RapidOCR runtime (onnxruntime.dll, MIT) and PP-OCRv4 mobile models (Apache-2.0)
if ([string]::IsNullOrWhiteSpace($OcrAssetsDir)) {
    $OcrAssetsDir = Join-Path $RepoRoot "third_party\ocr-cache"
} elseif (-not [System.IO.Path]::IsPathRooted($OcrAssetsDir)) {
    $OcrAssetsDir = Join-Path $RepoRoot $OcrAssetsDir
}

$ortDllSrc = Join-Path $OcrAssetsDir "bin\onnxruntime.dll"
$detModelSrc = Join-Path $OcrAssetsDir "ocr\ch_PP-OCRv4_det_infer.onnx"
$recModelSrc = Join-Path $OcrAssetsDir "ocr\ch_PP-OCRv4_rec_infer.onnx"
foreach ($requiredAsset in @($ortDllSrc, $detModelSrc, $recModelSrc)) {
    if (-not (Test-Path $requiredAsset)) {
        throw "Required offline RapidOCR asset not found at '$requiredAsset'. Run scripts\fetch-ocr-assets.ps1 first."
    }
}

Write-Host "Bundling offline RapidOCR runtime and PP-OCRv4 models from '$OcrAssetsDir'..."
Copy-Item -Path $ortDllSrc -Destination (Join-Path $StageDir "onnxruntime.dll")
$ocrStageDir = Join-Path $StageDir "ocr"
New-Item -ItemType Directory -Force -Path $ocrStageDir | Out-Null
Copy-Item -Path $detModelSrc -Destination (Join-Path $ocrStageDir "ch_PP-OCRv4_det_infer.onnx")
Copy-Item -Path $recModelSrc -Destination (Join-Path $ocrStageDir "ch_PP-OCRv4_rec_infer.onnx")

# 8. Enforce strict audited binary allowlist (prevents unaudited Qt modules/plugins/DLLs from shipping)
$allowedBinaries = @(
    "Aidiediepaste.exe",
    "Qt6Core.dll",
    "Qt6Gui.dll",
    "Qt6Widgets.dll",
    "onnxruntime.dll",
    "platforms\qwindows.dll",
    "styles\qmodernwindowsstyle.dll",
    "imageformats\qjpeg.dll"
)
$requiredBinaries = @(
    "Aidiediepaste.exe",
    "Qt6Core.dll",
    "Qt6Gui.dll",
    "Qt6Widgets.dll",
    "onnxruntime.dll",
    "platforms\qwindows.dll",
    "imageformats\qjpeg.dll"
)
if ($IncludeVcRuntime) {
    $allowedBinaries += $vcCrtDlls
    $requiredBinaries += $vcCrtDlls
}

$stagedBinaries = Get-ChildItem -Path $StageDir -Recurse -File |
    Where-Object { $_.Extension -in @(".exe", ".dll") } |
    ForEach-Object { $_.FullName.Substring($StageDir.Length + 1) }

$unexpected = @($stagedBinaries | Where-Object { $allowedBinaries -notcontains $_ })
if ($unexpected.Count -gt 0) {
    throw "Unaudited binaries detected in staged bundle: $($unexpected -join ', '). Audit their licenses before adding to allowlist."
}

$missing = @($requiredBinaries | Where-Object { $stagedBinaries -notcontains $_ })
if ($missing.Count -gt 0) {
    throw "Required runtime binaries missing from staged bundle: $($missing -join ', ')."
}

foreach ($relModel in @("ocr\ch_PP-OCRv4_det_infer.onnx", "ocr\ch_PP-OCRv4_rec_infer.onnx")) {
    $fullModel = Join-Path $StageDir $relModel
    if (-not (Test-Path $fullModel) -or (Get-Item $fullModel).Length -le 0) {
        throw "Required offline OCR model missing or empty in staged bundle: $relModel"
    }
}

# 9. Copy LICENSE and audited THIRD_PARTY_LICENSES/
Copy-Item -Path (Join-Path $RepoRoot "LICENSE") -Destination (Join-Path $StageDir "LICENSE")
$LicensesDest = Join-Path $StageDir "THIRD_PARTY_LICENSES"
New-Item -ItemType Directory -Force -Path $LicensesDest | Out-Null
Copy-Item -Path (Join-Path $RepoRoot "third_party_licenses\*") -Destination $LicensesDest -Recurse

# 10. Create portable ZIP archive and SHA256SUMS.txt
Write-Host "Creating portable ZIP '$ZipPath'..."
Compress-Archive -Path $StageDir -DestinationPath $ZipPath -CompressionLevel Optimal -Force

$zipHash = (Get-FileHash -Path $ZipPath -Algorithm SHA256).Hash.ToLowerInvariant()
$sha256Line = "$zipHash  $ZipFileName`n"
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText($Sha256Path, $sha256Line, $utf8NoBom)

# 11. Print summary
Write-Host ""
Write-Host "Portable bundle staged successfully: $StageDir"
Write-Host "Portable ZIP created:                $ZipPath"
Write-Host "SHA256SUMS.txt created:              $Sha256Path"
Write-Host "SHA-256:                             $zipHash"
Write-Host ""
Get-ChildItem -Path $StageDir -Recurse -File |
    Select-Object @{ Name = "RelativePath"; Expression = { $_.FullName.Substring($StageDir.Length + 1) } },
                  @{ Name = "SizeKB"; Expression = { [math]::Round($_.Length / 1KB, 1) } } |
    Format-Table -AutoSize
