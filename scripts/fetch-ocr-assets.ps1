<#
.SYNOPSIS
    Downloads and SHA-256 verifies offline RapidOCR assets for Aidiediepaste (Windows x64):
      - Microsoft.ML.OnnxRuntime 1.20.1 (MIT) from official Microsoft NuGet feed:
          include\onnxruntime_c_api.h
          bin\onnxruntime.dll
          licenses\ONNXRUNTIME-LICENSE.txt
          licenses\ONNXRUNTIME-ThirdPartyNotices.txt
      - PP-OCRv4 mobile ONNX models (Apache-2.0) from SWHL/RapidOCR on HuggingFace
        with automatic ModelScope mirror fallback:
          ocr\ch_PP-OCRv4_det_infer.onnx
          ocr\ch_PP-OCRv4_rec_infer.onnx

.PARAMETER OutputDir
    Target cache directory (default: <repo_root>\third_party\ocr-cache).

.PARAMETER Force
    Re-download and re-extract assets even if already present and hash-verified.
#>
[CmdletBinding()]
param(
    [string]$OutputDir = "",
    [switch]$Force
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# Ensure TLS 1.2+ on Windows PowerShell 5.1
try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
} catch {
}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if ([string]::IsNullOrWhiteSpace($OutputDir)) {
    $OutputDir = Join-Path $RepoRoot "third_party\ocr-cache"
} elseif (-not [System.IO.Path]::IsPathRooted($OutputDir)) {
    $OutputDir = Join-Path $RepoRoot $OutputDir
}

$OrtVersion = "1.20.1"
$OrtNugetUrl = "https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/$OrtVersion/microsoft.ml.onnxruntime.$OrtVersion.nupkg"

# Pinned SHA-256 checksums (lowercase hex). Verified on every run (fail-closed).
$ExpectedOrtNupkgSha256 = "9c32108e9a1c78b090a95c2a219f244dd5f067d4caf68fb0f967103f3f20839c"
$ExpectedOrtDllSha256   = "4cb41e89b8bf30578e1dd95e9c40292d61974a4bfcd666409302c4f0c5aa8ce0"
$ExpectedDetModelSha256 = "d2a7720d45a54257208b1e13e36a8479894cb74155a5efe29462512d42f49da9"
$ExpectedRecModelSha256 = "48fc40f24f6d2a207a2b1091d3437eb3cc3eb6b676dc3ef9c37384005483683b"

$DetModelUrls = @(
    "https://huggingface.co/SWHL/RapidOCR/resolve/main/PP-OCRv4/ch_PP-OCRv4_det_infer.onnx",
    "https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/master/onnx/PP-OCRv4/det/ch_PP-OCRv4_det_infer.onnx"
)
$RecModelUrls = @(
    "https://huggingface.co/SWHL/RapidOCR/resolve/main/PP-OCRv4/ch_PP-OCRv4_rec_infer.onnx",
    "https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/master/onnx/PP-OCRv4/rec/ch_PP-OCRv4_rec_infer.onnx"
)

function Get-LowerSha256([string]$Path) {
    return (Get-FileHash -Path $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Assert-Sha256([string]$Path, [string]$Expected, [string]$Label) {
    $actual = Get-LowerSha256 $Path
    if ($Expected -eq "PENDING_VERIFY") {
        Write-Host "[SHA256-DISCOVERY] $Label = $actual"
        return $actual
    }
    if ($actual -ne $Expected.ToLowerInvariant()) {
        throw "SHA-256 mismatch for $Label ('$Path'). Expected '$Expected', got '$actual'."
    }
    Write-Host "[OK] Verified SHA-256 for $Label ($actual)"
    return $actual
}

function Invoke-DownloadWithFallback([string[]]$Urls, [string]$Destination, [string]$Label) {
    $parent = Split-Path -Parent $Destination
    if (-not (Test-Path $parent)) {
        New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    $tmpPath = "$Destination.download"
    if (Test-Path $tmpPath) {
        Remove-Item -Force $tmpPath
    }

    $lastError = $null
    foreach ($url in $Urls) {
        try {
            Write-Host "Downloading $Label from $url ..."
            $ProgressPreference = 'SilentlyContinue'
            Invoke-WebRequest -Uri $url -OutFile $tmpPath -UseBasicParsing -MaximumRedirection 10
            if ((Test-Path $tmpPath) -and ((Get-Item $tmpPath).Length -gt 0)) {
                Move-Item -Force -Path $tmpPath -Destination $Destination
                return
            }
        } catch {
            $lastError = $_
            Write-Warning "Download failed from ${url}: $($_.Exception.Message)"
            if (Test-Path $tmpPath) {
                Remove-Item -Force $tmpPath
            }
        }
    }
    throw "All download sources failed for $Label. Last error: $lastError"
}

$IncludeDir  = Join-Path $OutputDir "include"
$BinDir      = Join-Path $OutputDir "bin"
$OcrDir      = Join-Path $OutputDir "ocr"
$LicensesDir = Join-Path $OutputDir "licenses"
$TmpDir      = Join-Path $OutputDir "_tmp"

New-Item -ItemType Directory -Force -Path $IncludeDir, $BinDir, $OcrDir, $LicensesDir | Out-Null

$HeaderPath     = Join-Path $IncludeDir "onnxruntime_c_api.h"
$OrtDllPath     = Join-Path $BinDir "onnxruntime.dll"
$OrtLicensePath = Join-Path $LicensesDir "ONNXRUNTIME-LICENSE.txt"
$OrtNoticesPath = Join-Path $LicensesDir "ONNXRUNTIME-ThirdPartyNotices.txt"
$DetModelPath   = Join-Path $OcrDir "ch_PP-OCRv4_det_infer.onnx"
$RecModelPath   = Join-Path $OcrDir "ch_PP-OCRv4_rec_infer.onnx"

# 1. Fetch & extract Microsoft.ML.OnnxRuntime NuGet package
$needOrt = $Force.IsPresent -or
           (-not (Test-Path $HeaderPath)) -or
           (-not (Test-Path $OrtDllPath)) -or
           ($ExpectedOrtDllSha256 -eq "PENDING_VERIFY") -or
           ((Get-LowerSha256 $OrtDllPath) -ne $ExpectedOrtDllSha256)

if ($needOrt) {
    if (Test-Path $TmpDir) { Remove-Item -Recurse -Force $TmpDir }
    New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null

    $nupkgPath = Join-Path $TmpDir "microsoft.ml.onnxruntime.$OrtVersion.nupkg"
    Invoke-DownloadWithFallback -Urls @($OrtNugetUrl) -Destination $nupkgPath -Label "Microsoft.ML.OnnxRuntime $OrtVersion NuGet"
    [void](Assert-Sha256 -Path $nupkgPath -Expected $ExpectedOrtNupkgSha256 -Label "microsoft.ml.onnxruntime.$OrtVersion.nupkg")

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [System.IO.Compression.ZipFile]::OpenRead($nupkgPath)
    try {
        $extractMap = @{
            "build/native/include/onnxruntime_c_api.h"   = $HeaderPath
            "runtimes/win-x64/native/onnxruntime.dll"    = $OrtDllPath
            "LICENSE"                                    = $OrtLicensePath
            "ThirdPartyNotices.txt"                      = $OrtNoticesPath
        }
        foreach ($entryPath in $extractMap.Keys) {
            $entry = $zip.Entries | Where-Object { $_.FullName -ieq $entryPath } | Select-Object -First 1
            if ($null -eq $entry) {
                throw "Expected entry '$entryPath' not found inside Microsoft.ML.OnnxRuntime $OrtVersion NuGet package."
            }
            $dest = $extractMap[$entryPath]
            [System.IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $dest, $true)
            Write-Host "Extracted $entryPath -> $dest"
        }
    } finally {
        $zip.Dispose()
    }

    Remove-Item -Recurse -Force $TmpDir
}
[void](Assert-Sha256 -Path $OrtDllPath -Expected $ExpectedOrtDllSha256 -Label "onnxruntime.dll")

# 2. Fetch PP-OCRv4 detection model
$needDet = $Force.IsPresent -or
           (-not (Test-Path $DetModelPath)) -or
           ($ExpectedDetModelSha256 -eq "PENDING_VERIFY") -or
           ((Get-LowerSha256 $DetModelPath) -ne $ExpectedDetModelSha256)
if ($needDet) {
    Invoke-DownloadWithFallback -Urls $DetModelUrls -Destination $DetModelPath -Label "ch_PP-OCRv4_det_infer.onnx"
}
[void](Assert-Sha256 -Path $DetModelPath -Expected $ExpectedDetModelSha256 -Label "ch_PP-OCRv4_det_infer.onnx")

# 3. Fetch PP-OCRv4 recognition model
$needRec = $Force.IsPresent -or
           (-not (Test-Path $RecModelPath)) -or
           ($ExpectedRecModelSha256 -eq "PENDING_VERIFY") -or
           ((Get-LowerSha256 $RecModelPath) -ne $ExpectedRecModelSha256)
if ($needRec) {
    Invoke-DownloadWithFallback -Urls $RecModelUrls -Destination $RecModelPath -Label "ch_PP-OCRv4_rec_infer.onnx"
}
[void](Assert-Sha256 -Path $RecModelPath -Expected $ExpectedRecModelSha256 -Label "ch_PP-OCRv4_rec_infer.onnx")

Write-Host ""
Write-Host "All offline RapidOCR assets are ready under '$OutputDir':"
Get-ChildItem -Path $OutputDir -Recurse -File |
    Select-Object @{ Name = "RelativePath"; Expression = { $_.FullName.Substring($OutputDir.Length + 1) } },
                  @{ Name = "SizeKB"; Expression = { [math]::Round($_.Length / 1KB, 1) } } |
    Format-Table -AutoSize
