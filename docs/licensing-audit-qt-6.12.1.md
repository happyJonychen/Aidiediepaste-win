# Qt 6.12.1 & Runtime Licensing Audit (V1 Complete — Windows x64)

- **Audit Date**: 2026-12-17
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

## 4. Compliance Verification Checklist
- [x] CMake enforces `TYPE == SHARED_LIBRARY` on `Qt6::Core`, `Qt6::Gui`, `Qt6::Widgets`.
- [x] `scripts/package-portable.ps1` enforces a strict fail-closed allowlist of deployed Qt & MSVC CRT DLLs/plugins.
- [x] CI and Release workflows verify PE DLL closure (`dumpbin /dependents`) and `SHA256SUMS.txt` integrity automatically.
- [x] `LICENSE` (Apache-2.0) and `THIRD_PARTY_LICENSES/` (`README.txt`, `LGPL-3.0-only.txt`, `GPL-3.0-only.txt`, `QT_BUNDLED_NOTICES.txt`) are bundled in every portable release.
- [x] About dialog explicitly states Qt LGPLv3 usage, relinking freedom, and links to Qt 6.12.1 corresponding source.
- [x] Zero GPL-only, AGPL, SSPL, Business Source License, or non-commercial dependencies.
