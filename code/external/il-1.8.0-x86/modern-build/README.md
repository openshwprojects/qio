# DevIL 1.8.0 modern dependency build

This recipe builds the DevIL 1.8.0 core and its codec dependencies into a Windows
x86 ANSI DLL. It updates PNG decoding while retaining the official 1.8.0 DLL's
enabled codec families, color management, and Squish compression. QIO continues
to use the official 1.8.0 header and import library; the game can still be built
with Visual Studio 2008.

The runtime and its codec libraries use the static Microsoft C/C++ runtime
(`/MT`), Release optimization, and SSE2. The target CPU must support SSE2.
libpng's Intel SSE filtering and Squish's SSE2 implementation are enabled.
No separate codec DLLs or OpenMP runtime are part of this build.

Use Windows PowerShell 5.1, Git, Windows `tar` with ZIP support, Visual Studio
2022 C++ tools for x86/x64, and a Windows SDK. The wrapper selects the VS 2022
x86 compiler environment. Use CMake 3.27.x; CMake must remain on the 3.x series
because libmng's legacy CMake configuration is incompatible with CMake 4.x.
The reference toolchain is VS 2022/MSVC 14.36.32532 and CMake 3.27.2. The wrapper
uses VS's bundled Ninja when available, otherwise NMake. Installed tools can
remain on `C:`; keep the build directory and optional archive cache on `W:`.

Run from the repository root:

```powershell
& .\scripts\build-modern-devil.ps1 `
    -BuildDirectory 'W:\GIT\qio\build\devil-modern' `
    -CMakePath 'C:\Program Files\CMake\bin\cmake.exe'
```

The default build directory is `<repository>\build\devil-modern`, which is on
`W:` in this checkout. `-VsRoot`, `-CMakePath`, and `-NinjaPath` can select tool
installations explicitly. Paths containing spaces are supported; the wrapper
rejects percent signs, quotes, and newlines in build paths.

An optional read-only archive cache uses the exact `archive_name` filenames in
[sources.json](sources.json). Missing archives are downloaded from the pinned
upstream URLs. To prepare sources without compiling:

```powershell
& .\scripts\build-modern-devil.ps1 `
    -BuildDirectory 'W:\GIT\qio\build\devil-modern' `
    -ArchiveDirectory 'W:\GIT\qio\build\source-archives' `
    -PrepareOnly
```

Run the first command afterward to compile the prepared sources. The build
recipe produces `build\devil-modern\core\DevIL.dll`; it does not deploy the DLL
to either game directory.

All build-managed downloads, extracted sources, CMake build trees, dependency
installations, compiler outputs, logs, and `TEMP`/`TMP` files stay below
`-BuildDirectory`. The preparation and build helpers restore the caller's
previous `TEMP`/`TMP` values when they finish or fail.

| Path below the build directory | Contents |
| --- | --- |
| `downloads/` | Hash-verified upstream archives |
| `sources/` | One extracted source tree per dependency |
| `source-paths.json` | Actual source roots and preparation input fingerprints |
| `build-*-fast/` or `build-*-nmake/` | Per-codec CMake build trees |
| `prefix/` | Static codec libraries and headers |
| `core/DevIL.dll` | Candidate runtime DLL |
| `core/DevIL.lib` | Generated import library for the candidate |
| `core/` | DevIL objects, resources, and compiler/linker response files |
| `logs/` | Configure, compile, install, and link logs |
| `tmp/` | Temporary files used during preparation and building |
| `build-manifest.json` | Compiler identity, source/build fingerprints, and DLL SHA-256 |

Source preparation verifies every archive and checked-in patch with SHA-256.
It applies the four patches below before recording `source-paths.json`.
Completed preparations can be reused when the manifest, preparation script,
archive hashes, and required source roots match. This check does not hash every
extracted file: the build stage installs its own configuration files. An
incomplete or mismatched preparation is refused, without replacing existing
source trees; select a fresh build directory to retry.

[sources.json](sources.json) records official source URLs, archive names,
versions, and SHA-256 values for every dependency:

| Component | Version | Retained functionality |
| --- | --- | --- |
| DevIL | 1.8.0 | Core C API and native image formats |
| libpng | 1.6.59 | PNG loading and saving |
| zlib | 1.4 | PNG, MNG, TIFF, and other Deflate users |
| Independent JPEG Group JPEG library | 9b | JPEG loading and saving |
| LibTIFF | 4.7.2 | TIFF loading and saving |
| JasPer | 4.2.9 | JPEG 2000 loading and saving |
| Little CMS | 2.20 | ICC color conversion |
| libmng | 2.0.3 | MNG/JNG support, including JPEG and LCMS2 integration |
| libsquish | 1.15 | DXT1/DXT3/DXT5 compression |

IJG JPEG 9b is deliberately retained from the official DevIL 1.8.0 runtime to
avoid introducing a different JPEG implementation. The configuration preserves
DevIL's native formats and the optional JPEG, PNG, JPEG 2000, TIFF, MNG/JNG,
LCMS2, and Squish features. OpenEXR, WDP, and NVTT remain disabled, matching the
official DLL's configuration. TIFF uses its built-in codecs plus JPEG and zlib;
optional JBIG, LZMA, Zstd, WebP, LERC, and libdeflate integrations are disabled.
The validation record below establishes the tested compatibility scope.

The DevIL patches come unchanged from Microsoft's vcpkg repository at commit
`8d16c216d5f23070cd9c384273e9d917e35d1835`, in this order:

1. `0001_fix-encoding.patch`: fixes source text encodings.
2. `0002_fix-missing-mfc-includes.patch`: removes the MFC resource-header dependency.
3. `0004_compatible-jasper-2-0-20.patch`: adapts JasPer callback declarations.
4. `jasper-4.patch`: updates callback sizes and return types for JasPer 4.

The manifest pins each patch's upstream URL and SHA-256. Preparation uses
Git's whitespace-tolerant application because the original resource files
contain unusual CR/CRLF endings. JasPer's two Unix `base_utilities` symlinks are
materialized as ordinary copies of their archived target, so extraction does
not require Windows symlink privileges.

The local build additions are [config.h](config.h), which selects the DevIL
features above, and [jpeg-CMakeLists.txt](jpeg-CMakeLists.txt), which builds the
unmodified IJG 9b sources as a static library using its Windows configuration.
The build stage saves libmng's bundled Linux `config.h` as `config.h.upstream`
so CMake's generated Windows configuration is used. It builds the DevIL core
with the upstream export definition and ANSI resource file. ILU and ILUT are
not built because QIO does not use them.

DevIL remains licensed under LGPL 2.1. Upstream license texts for all components
and the vcpkg patches are preserved in [licenses/](licenses/); required
attributions are collected in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
This software is based in part on the work of the Independent JPEG Group.

Deployed runtime SHA-256: `08e7202e7494cfd3a78724bb8e71f041163d13ac9d73028ce1b379da39d66a06`

See [the rebuild report](../../../../docs/devil-modern-build.md) for final API, codec, full-pixel and game compatibility checks, timing results, and their limits.

The repository's `scripts/tests/test-devil-decoders.ps1` compares baseline and
candidate DLLs in separate processes using the same extracted fixtures. It
checks complete output bytes and image metadata, and reports decode timing
separately from file reads and DLL initialization. That existing harness uses
Visual Studio 2008; the runtime build itself uses Visual Studio 2022.
