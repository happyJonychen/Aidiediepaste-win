# Qt 6.12.1 & Runtime Licensing Audit (V1 Complete — Windows x64)

- **Audit Date**: 2026-12-31 (V0.10.0 Release)
- **Pinned Qt Kit**: Qt 6.12.1 (`msvc2022_64`, shared libraries `BUILD_SHARED_LIBS=yes`)
- **Primary SBOM Source**: `qtbase-6.12.1.cdx.json` (CycloneDX 1.6, `qtbase@5af1a37e31a869cd6eb8a73d82e2c71a450e6634`) & `config_qtbase.summary`
- **Distribution Channel**: Portable Windows x64 ZIP (GitHub Releases / direct download)
- **Project License**: Apache-2.0 (commercial-safe open source)

## 1. Direct Qt CMake Targets & Shipped Binaries

| CMake Target / Plugin | Shipped File | Qt SBOM Entity | Concluded Open-Source License | Compliance Mechanism |
| :--- | :--- | :--- | :--- | :--- |
| `Qt6::Core` | `Qt6Core.dll` | `QT_MODULE` | `LGPL-3.0-only` (multi-licensed with GPL-2.0/3.0 & Commercial) | Dynamically linked DLL; relinkable by user |
| `Qt6::Gui` | `Qt6Gui.dll` | `QT_MODULE` | `LGPL-3.0-only` (multi-licensed with GPL-2.0/3.0 & Commercial) | Dynamically linked DLL; relinkable by user |
| `Qt6::Widgets` | `Qt6Widgets.dll` | `QT_MODULE` | `LGPL-3.0-only` (multi-licensed with GPL-2.0/3.0 & Commercial) | Dynamically linked DLL; relinkable by user |
| `Qt6::EntryPointPrivate` | Linked into `Aidiediepaste.exe` | `QT_MODULE` | `BSD-3-Clause` (also Commercial) | Permissive BSD-3-Clause (static link permitted) |
| `QWindowsIntegrationPlugin` | `platforms/qwindows.dll` | `QT_PLUGIN` | `LGPL-3.0-only` (multi-licensed with GPL-2.0/3.0 & Commercial) | Dynamically loaded runtime plugin |
| `QModernWindowsStylePlugin` | `styles/qmodernwindowsstyle.dll` | `QT_PLUGIN` | `LGPL-3.0-only` (multi-licensed with GPL-2.0/3.0 & Commercial) | Dynamically loaded runtime plugin |
| `QJpegPlugin` | `imageformats/qjpeg.dll` | `QT_PLUGIN` | `LGPL-3.0-only` (multi-licensed with GPL-2.0/3.0 & Commercial) | Dynamically loaded runtime plugin (JPEG save) |

> **Not linked or deployed in V1**: `Qt6::Svg`, `Qt6::Network`, `Qt6::Concurrent`, `Qt6::OpenGL`, all other `imageformats/*.dll` (`qgif`, `qico`, `qsvg`, `qtiff`, `qwebp`, etc.), `iconengines/*.dll`, `generic/*.dll`, `tls/*.dll`, and all GPLv3-only Qt add-ons. All toolbar icons are self-drawn via `QPainter`.

## 2. App-Local Microsoft Visual C++ Runtime DLLs (PE Import Verified)

Verified directly via `dumpbin /dependents` across `Aidiediepaste.exe` and all 6 shipped Qt binaries:

| Shipped File | Imported By | Source & Redistribution Terms |
| :--- | :--- | :--- |
| `msvcp140.dll` | `Aidiediepaste.exe`, `Qt6Core`, `Qt6Gui`, `Qt6Widgets`, `qwindows`, `qmodernwindowsstyle` | Visual Studio `Redist\MSVC\<ver>\x64\Microsoft.VC*.CRT` (unmodified Microsoft Distributable Code per Visual Studio License Terms / `REDIST.TXT`) |
| `msvcp140_1.dll` | `Qt6Core`, `Qt6Gui`, `Qt6Widgets` | Same as above |
| `msvcp140_2.dll` | `Qt6Gui` | Same as above |
| `vcruntime140.dll` | All 7 app & Qt binaries | Same as above |
| `vcruntime140_1.dll` | `Aidiediepaste.exe`, `Qt6Core`, `Qt6Gui`, `Qt6Widgets`, `qwindows` | Same as above |

- **Transitive OS Runtime Dependencies**: `dumpbin /dependents` confirms those 5 CRT DLLs depend solely on each other, `KERNEL32.dll`, and Windows 10/11 OS-provided Universal CRT API Sets (`api-ms-win-crt-*.dll` -> `ucrtbase.dll`). `Qt6Core.dll` also imports `icuuc.dll`, which is built into Windows 10 1903+ and Windows 11 (`%SystemRoot%\System32\icuuc.dll`).
- **License Compatibility**: Aidiediepaste is Apache-2.0 (permissive, not an Excluded License under Microsoft's Visual Studio License Terms), and Qt is dynamically linked under LGPLv3 as separate unmodified DLLs.

## 3. Transitive Bundled Third-Party Components in Shipped Qt DLLs

Derived directly from `qtbase-6.12.1.cdx.json` dependency edges for `Core`, `Gui`, `Widgets`, `QWindowsIntegrationPlugin`, `QModernWindowsStylePlugin`, and `QJpegPlugin`:

### Bundled in `Qt6Core.dll`
- `PCRE2` `10.49` — `BSD-3-Clause` (with PCRE2 binary-like package exception) + `sljit` (`BSD-2-Clause`)
- `zlib` `1.4` — `Zlib`
- `double-conversion` `3.4.0` — `BSD-3-Clause`
- `blake2` — `CC0-1.0 OR Apache-2.0`
- `easing` (Robert Penner) — `BSD-3-Clause`
- `md4`, `md5`, `sha3_keccak 3.2`, `siphash`, `tlexpected` — `CC0-1.0`
- `rfc6234` — `BSD-3-Clause`
- `sha1` (Dominik Reichl) — Public Domain (`LicenseRef-SHA1-Public-Domain`)
- `sha3_endian 1.0.0` — `BSD-2-Clause`
- `tika-mimetypes` — `Apache-2.0`
- `tinycbor 7.1` — `MIT`
- `unicode-character-database 36` & `unicode-cldr v48.2` — `Unicode-3.0`

### Bundled in `Qt6Gui.dll`
- `FreeType 2.15.0` & `grayraster` — `FTL` (chosen over `GPL-2.0-only`), plus `freetype-bdf` (`MIT`), `freetype-pcf` (`MIT AND MIT-open-group`), `freetype-zlib` (`Zlib`)
- `HarfBuzz 15.1.0` — `MIT`
- `libpng 1.6.59` — `Libpng AND libpng-2.0`
- `aglfn 1.7` — `BSD-3-Clause`
- `D3D12MemoryAllocator v3.1.0` — `MIT`
- `emoji-segmenter 0.4.0` — `Apache-2.0`
- `icc-srgb-color-profile` — `LicenseRef-ICC-License` (permissive)
- `md4c 0.6.0` — `MIT`
- `opengl-es2-headers` & `opengl-headers` — `MIT`
- `rhi-miniengine-d3d12-mipmap` — `MIT`
- `smooth-scaling-algorithm` — `BSD-2-Clause AND Imlib2`
- `vulkan-xml-spec 1.4.308` — `Apache-2.0 OR MIT`
- `VulkanMemoryAllocator 3.3.0` — `MIT`
- `webgradients` — `MIT`
- `xserverhelper` — `X11 AND HPND`
- `xsvg 0.2.1` — `HPND-sell-variant`
- `zlib 1.4` — `Zlib`

### Bundled in `platforms/qwindows.dll`
- `wintab` — `LicenseRef-Lcs-Telegraphics` (permissive free use/redistribution)

### Bundled in `imageformats/qjpeg.dll`
- `libjpeg-turbo 3.2.1` (`BundledLibjpeg`) — `IJG AND BSD-3-Clause` (permissive, commercial-safe)

## 4. Offline OCR Runtime & PP-OCRv4 Models (Added in V0.5.0-P3)

| Shipped File | Source & Pinned Version | Concluded License | SHA-256 (Verified by `fetch-ocr-assets.ps1`) | Compliance Mechanism |
| :--- | :--- | :--- | :--- | :--- |
| `onnxruntime.dll` | Official Microsoft NuGet `Microsoft.ML.OnnxRuntime 1.20.1` (`win-x64`, `.nupkg` SHA-256 `9c32108e9a1c78b090a95c2a219f244dd5f067d4caf68fb0f967103f3f20839c`) | `MIT` | `4cb41e89b8bf30578e1dd95e9c40292d61974a4bfcd666409302c4f0c5aa8ce0` | Dynamically loaded via `LoadLibraryExW`; `THIRD_PARTY_LICENSES/ONNXRUNTIME-MIT.txt` shipped |
| `ocr/ch_PP-OCRv4_det_infer.onnx` | PaddleOCR PP-OCRv4 Mobile (ONNX via `SWHL/RapidOCR`) | `Apache-2.0` | `d2a7720d45a54257208b1e13e36a8479894cb74155a5efe29462512d42f49da9` | Attribution in `THIRD_PARTY_LICENSES/PADDLEOCR-RAPIDOCR-APACHE-2.0.txt` + `LICENSE` |
| `ocr/ch_PP-OCRv4_rec_infer.onnx` | PaddleOCR PP-OCRv4 Mobile (ONNX via `SWHL/RapidOCR`) | `Apache-2.0` | `48fc40f24f6d2a207a2b1091d3437eb3cc3eb6b676dc3ef9c37384005483683b` | Attribution in `THIRD_PARTY_LICENSES/PADDLEOCR-RAPIDOCR-APACHE-2.0.txt` + `LICENSE` |

- **PE Import Closure (`dumpbin /dependents onnxruntime.dll`)**: Imports strictly `KERNEL32.dll`, `ADVAPI32.dll`, already-bundled MSVC CRT DLLs (`MSVCP140.dll`, `MSVCP140_1.dll`, `VCRUNTIME140.dll`, `VCRUNTIME140_1.dll`), and Windows 10/11 OS API Sets (`api-ms-win-crt-*.dll`, `api-ms-win-core-path-l1-1-0.dll`). Zero OpenCV DLLs, zero `onnxruntime_providers_shared.dll`, and zero unaudited dependencies. Total audited portable binaries: **13**.

## 5. Portable Self-Updater & Translation Dependencies (V0.6.0-P4, V0.8.0-P3 & V0.9.0)

| Component | Version / Source | Concluded License | Shipped Binaries Added | Compliance Mechanism |
| :--- | :--- | :--- | :--- | :--- |
| `miniz` | `3.0.2` (`richgel999/miniz`, release ZIP SHA-256 `ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5`) | `MIT` | **0** (statically compiled into `Aidiediepaste.exe`) | Verbatim notice shipped in `THIRD_PARTY_LICENSES/miniz-LICENSE.txt` and `README.txt` |
| Windows `WinHTTP` (`winhttp.lib`) | Windows OS System32 (`WINHTTP.dll`) | Windows OS System Component | **0** | Built-in OS HTTPS/HTTP client (`WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY` for remote HTTPS; `NO_PROXY` for local loopback Ollama/LM Studio); avoids `Qt6Network.dll` & OpenSSL |
| Windows CNG `BCrypt` (`bcrypt.lib`) | Windows OS System32 (`bcrypt.dll`) | Windows OS System Component | **0** | Built-in OS SHA-256 (`SHA256SUMS.txt` & Youdao `v3` signing), MD5 (Baidu Translate signing), and `BCryptGenRandom` salts |
| Windows DPAPI (`crypt32.lib`) | Windows OS System32 (`CRYPT32.dll`) | Windows OS System Component | **0** | Built-in OS current-user `CryptProtectData` / `CryptUnprotectData` secret encryption for portable `config/settings.ini` (`dpapi:v1:<base64>`) |

> **Zero New Bundled DLLs in V0.8.0 – V0.10.0**: Adding Form A Sidebar Translation, Form B In-Image Overlay Translation, Smart Hybrid Vector Eraser, Custom HSV Color Palette, Pixel Magnifier & Color Picker / Eyedropper, Zero-Cursor-Hijack Scrolling Capture, and Windows DPAPI secret storage links strictly against OS-provided System32 DLLs (`CRYPT32.dll`, `WINHTTP.dll`, `bcrypt.dll`) and pure C++20 / `QPainter` code. Shipped portable binaries remain strictly **13** plus **2** `ocr/*.onnx` models.

## 6. Compliance Verification Checklist
- [x] CMake enforces `TYPE == SHARED_LIBRARY` on `Qt6::Core`, `Qt6::Gui`, `Qt6::Widgets`.
- [x] `scripts/package-portable.ps1` enforces a strict fail-closed allowlist of **13** deployed binaries (`Aidiediepaste.exe`, 6 Qt DLLs/plugins, 5 MSVC CRT DLLs, and `onnxruntime.dll`) plus both PP-OCRv4 ONNX models.
- [x] `scripts/fetch-ocr-assets.ps1` enforces fail-closed SHA-256 verification on ONNX Runtime NuGet, `onnxruntime.dll`, and both PP-OCRv4 models.
- [x] CI and Release workflows verify PE DLL closure (`dumpbin /dependents` across all 13 binaries including `onnxruntime.dll` and `Aidiediepaste.exe`'s OS-only `CRYPT32.dll`/`WINHTTP.dll`/`bcrypt.dll` imports) and `SHA256SUMS.txt` integrity automatically.
- [x] `LICENSE` (Apache-2.0) and `THIRD_PARTY_LICENSES/` (`README.txt`, `LGPL-3.0-only.txt`, `GPL-3.0-only.txt`, `QT_BUNDLED_NOTICES.txt`, `ONNXRUNTIME-MIT.txt`, `PADDLEOCR-RAPIDOCR-APACHE-2.0.txt`, `miniz-LICENSE.txt`) are bundled in every portable release.
- [x] About dialog explicitly states Qt LGPLv3 usage, relinking freedom, and links to Qt 6.12.1 corresponding source.
- [x] Zero GPL-only, AGPL, SSPL, Business Source License, or non-commercial dependencies.
