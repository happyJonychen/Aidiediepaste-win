---
trigger: model_decision
description: "Apply when modifying CMakeLists.txt, adding or auditing Qt modules, Qt plugins, or third-party dependencies, configuring deployment/packaging scripts, building portable ZIP releases, or updating license and About notices."
---

# Licensing, Dependencies & Portable Packaging Rules

Aidiediepaste MUST remain **100% open-source and commercially usable** under **Apache-2.0** with zero Qt commercial licensing fees.

## 1. Qt 6 LGPLv3 Compliance (Verify Per Version & Component)
- **Dynamic Linking Only**: Link Qt 6 libraries dynamically (`Qt6Core.dll`, `Qt6Gui.dll`, `Qt6Widgets.dll`, etc.) and deploy matching shared DLLs via `windeployqt`. **NEVER statically link Qt libraries** (Qt's `QtEntryPoint` static helper on Windows is separately licensed under BSD-3-Clause and is permitted).
- **Per-Version, Per-Module & Per-Plugin Audit**: Qt module and plugin licensing can vary across Qt 6 releases. Before linking a Qt CMake target or deploying a Qt runtime plugin, **verify its exact license in the official Qt documentation and SPDX SBOM for the pinned Qt version**.
  - *Typical expected CMake targets for V1* (verify against pinned Qt version): `Qt6::Core`, `Qt6::Gui`, `Qt6::Widgets`, `Qt6::Svg`, `Qt6::Concurrent` (`Qt6::Network` only if explicitly needed).
  - *Runtime image format plugins* (e.g., `imageformats/qjpeg.dll`, `qwebp.dll`, `qtiff.dll`, `qgif.dll`): Do **NOT** assume `Qt6::ImageFormats` is a single linkable aggregate CMake target. Audit and deploy only the specific image-format plugins actually needed, along with their underlying third-party codec licenses.
  - *Examples of GPLv3-only / Commercial-only Qt modules to avoid* (non-exhaustive—always verify): `Qt Charts`, `Qt Graphs`, `Qt Quick 3D`, `Qt Canvas Painter`, `Qt Virtual Keyboard`, `Qt Network Authorization`, `Qt Lottie`, and runtime C++ linking of `Qt Shader Tools`.
- **No Anti-Relinking / No DRM**: Never obscure, lock, or block users from replacing shipped Qt DLLs with compatible modified versions.

## 2. Third-Party Dependency Audit
- **Allowed Licenses**: `MIT`, `Apache-2.0`, `BSD-2-Clause`, `BSD-3-Clause`, `zlib`, `ISC`, `BSL-1.0`, `Unlicense`, `CC0` (or dynamically linked `LGPL` with full compliance if strictly justified).
- **Strictly Forbidden**: `GPL`, `AGPL`, `SSPL`, `BSL` (Business Source License), non-commercial, or proprietary-restricted dependencies.
- Verify and record the SPDX license identifier before adding any dependency or plugin.

## 3. Distribution Notices & Compliance Artifacts
Audit compliance artifacts against the **actual shipped components and distribution channel** (e.g., GitHub Releases ZIP download vs. offline/physical distribution) rather than blindly copying boilerplate:
- Include Aidiediepaste's `LICENSE` (`Apache-2.0`) in every distribution.
- Include `THIRD_PARTY_LICENSES/` containing the license texts and copyright/attribution notices required for the **exact Qt modules, Qt plugins, and third-party libraries actually bundled** (using Qt's SPDX SBOM for the pinned version when available).
- Fulfill LGPLv3 corresponding-source obligations appropriate to the distribution channel (e.g., for network downloads, providing clear access to the exact matching Qt source version/archive; written offers apply where required by the distribution channel).
- In the **About** dialog, state that Aidiediepaste uses Qt under LGPLv3 and link/point to the bundled license notices.

## 4. Zero-Install Portable Packaging (Windows)
- Must run directly from an extracted ZIP folder (including non-admin paths or USB drives) with no installer, no UAC prompt, and no Windows Registry writes by default.
- **Portable Config Resolution**:
  - Store settings (`settings.ini`, hotkeys, last tool preferences) at `<exe_dir>/config/settings.ini` whenever `<exe_dir>` is writable.
  - If `<exe_dir>` is read-only (e.g., `Program Files` or write-protected media), fall back to a user-writable directory (e.g., `%LOCALAPPDATA%/Aidiediepaste/config/`), log the fallback, and explicitly notify the user in the UI.
- **Lean Portable Bundle Layout** (strip unused Qt plugins, unused translations, and PDBs):
  ```text
  Aidiediepaste/
  ├── Aidiediepaste.exe
  ├── config/                     # Created on first run when writable
  ├── Qt6Core.dll                 # Dynamically linked LGPLv3 Qt DLLs
  ├── Qt6Gui.dll
  ├── Qt6Widgets.dll
  ├── Qt6Svg.dll
  ├── platforms/qwindows.dll      # Only actually required, audited Qt plugins
  ├── styles/
  ├── imageformats/               # Only needed & audited image plugins
  ├── LICENSE                     # Apache-2.0
  └── THIRD_PARTY_LICENSES/       # Audited notices for actual bundled components
  ```
