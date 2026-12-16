Aidiediepaste — Third-Party Software & Open-Source License Notices
==================================================================

Aidiediepaste itself is licensed under the Apache License, Version 2.0
(see ../LICENSE).

1. Qt Framework (LGPLv3)
------------------------
This distribution of Aidiediepaste dynamically links the following unmodified
Qt 6.12.1 shared libraries and runtime plugins under the GNU Lesser General
Public License, Version 3 (LGPL-3.0-only):

  - Qt6Core.dll                    (Qt Core 6.12.1 — LGPL-3.0-only)
  - Qt6Gui.dll                     (Qt Gui 6.12.1 — LGPL-3.0-only)
  - Qt6Widgets.dll                 (Qt Widgets 6.12.1 — LGPL-3.0-only)
  - platforms/qwindows.dll         (Qt Windows QPA Plugin 6.12.1 — LGPL-3.0-only)
  - styles/qmodernwindowsstyle.dll (Qt Modern Windows Style Plugin 6.12.1 — LGPL-3.0-only)
  - imageformats/qjpeg.dll         (Qt JPEG Image Format Plugin 6.12.1 — LGPL-3.0-only)

Note: QtEntryPoint (statically linked into Aidiediepaste.exe as required on
Windows GUI entry points) is licensed under BSD-3-Clause by The Qt Company Ltd.

Relinking / Replacing Qt Libraries:
  Aidiediepaste dynamically links Qt with no anti-relinking or DRM restrictions.
  You may replace the shipped Qt DLLs and plugins in this folder with your own
  interface-compatible modified builds of Qt 6.12.1.

Corresponding Source Code:
  The exact unmodified corresponding source code for Qt 6.12.1 (qtbase) is
  publicly available from The Qt Company official release archive:
    https://download.qt.io/official_releases/qt/6.12/6.12.1/
  Git reference (per Qt 6.12.1 SBOM):
    https://code.qt.io/qt/qtbase.git (commit 5af1a37e31a869cd6eb8a73d82e2c71a450e6634)

Full License Texts Included in This Directory:
  - LGPL-3.0-only.txt       GNU Lesser General Public License v3.0
  - GPL-3.0-only.txt        GNU General Public License v3.0 (required by LGPLv3)
  - QT_BUNDLED_NOTICES.txt  Copyright & license notices for third-party code
                            compiled into the shipped Qt 6.12.1 DLLs/plugins

2. Microsoft Visual C++ Redistributable Runtime (App-Local Deployment)
----------------------------------------------------------------------
For zero-install portability on clean Windows 10 (1903+) / Windows 11 x64
systems without requiring a separate Visual C++ Redistributable installer,
this distribution bundles the following unmodified Microsoft Visual C++
Runtime Libraries copied from Microsoft Visual Studio's Redistributable
package (Microsoft.VC*.CRT):

  - msvcp140.dll
  - msvcp140_1.dll
  - msvcp140_2.dll
  - vcruntime140.dll
  - vcruntime140_1.dll

Copyright (c) Microsoft Corporation. All rights reserved.
These runtime DLLs are Microsoft Distributable Code redistributed unmodified
under the Microsoft Visual Studio License Terms (REDIST.TXT). They are NOT
licensed under the Apache-2.0 or LGPLv3 licenses; do not modify, disassemble,
or redistribute them except as permitted by the Microsoft Visual Studio
License Terms.
