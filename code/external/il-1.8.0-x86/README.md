# DevIL 1.8.0 — Windows x86 ANSI

QIO uses the unmodified core header and import library from the official
DevIL 1.8.0 Windows SDK. The runtime can be rebuilt with modern, pinned codec
dependencies using [modern-build/](modern-build/README.md). Runtime DLL copies
live at `game/DevIL.dll` and `game/sdk/DevIL.dll` and must match. ILU and ILUT
are not used by QIO.

Official SDK provenance:

- [DevIL releases](https://openil.sourceforge.net/download.php)
- [DevIL 1.8.0 source](https://github.com/DentonW/DevIL/tree/v1.8.0)
- [Windows SDK 1.8.0 archive](https://sourceforge.net/projects/openil/files/DevIL%20Windows%20SDK/1.8.0/DevIL-Windows-SDK-1.8.0.zip/download)

SDK archive SHA-256:
`343ea17b75975eb1659a018838af8270b0896bdcfb11ec4da8915814805f0a14`

License: LGPL 2.1; see [COPYING](COPYING), copied from the upstream source
release. The custom build's dependency versions, official URLs, SHA-256 hashes,
and applied vcpkg patches are pinned in
[modern-build/sources.json](modern-build/sources.json). Dependency license
texts and required attributions are included under
[modern-build/licenses/](modern-build/licenses/) and in
[THIRD_PARTY_NOTICES.txt](modern-build/THIRD_PARTY_NOTICES.txt).

The custom recipe builds an x86 ANSI DLL with Visual Studio 2022, the static
C/C++ runtime (`/MT`), and SSE2. It updates libpng and zlib while retaining
DevIL's native formats and JPEG, JPEG 2000, TIFF, MNG/JNG, LCMS2, and Squish
support. IJG JPEG 9b is retained from the official runtime. QIO itself can
still be built with Visual Studio 2008 because the core C API and x86 import
library remain compatible with that toolchain.

Use `scripts/build-modern-devil.ps1` from the repository root; the detailed
[build instructions](modern-build/README.md) specify CMake 3.27.x, the VS 2022
x86 tools, and a build directory on `W:`. Downloads, sources, logs, outputs,
and temporary files stay below that build directory. The recipe produces a
candidate DLL and build manifest without deploying to the game directories.

Custom runtime SHA-256: `08e7202e7494cfd3a78724bb8e71f041163d13ac9d73028ce1b379da39d66a06`

Compatibility checks and performance results are recorded in [the rebuild report](../../../docs/devil-modern-build.md).

When changing the DevIL API version, update the header, import library, and
both runtime DLL copies together. For this dependency-only rebuild, retain
the official 1.8.0 header/import library and verify compatibility before
updating both DLL copies. `scripts/tests/test-devil-decoders.ps1` compares
candidate DLLs against a baseline on extracted image fixtures, including full
output-byte equality.
