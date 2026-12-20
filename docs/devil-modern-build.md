# Modern DevIL 1.8.0 rebuild

Rebuilt the x86 ANSI DevIL runtime with VS2022, libpng 1.6.59, zlib 1.4,
and SSE2 PNG row filters. QIO still uses its existing DevIL image loader and
the original image assets. The official 1.8.0 header and import library remain
the ABI contract. This follows the [official 1.8.0 upgrade](devil-upgrade.md).

The recipe retains JPEG, JPEG 2000, TIFF, MNG/JNG, ICC color management, and
Squish texture compression. IJG JPEG remains at 9b to avoid changing JPEG
reconstruction again. Other static dependencies are listed in the
[source manifest](../code/external/il-1.8.0-x86/modern-build/sources.json).
EXR and WDP remain disabled. Optional TIFF JBIG/LZMA/Zstd/WebP/LERC backends
are disabled; the tested official DLL also rejected valid LZMA and WebP TIFFs.
JBIG, Zstd and LERC TIFF compatibility was not established.

## Reproduction

Run `scripts/build-modern-devil.ps1` with Visual Studio 2022 C++ tools and
CMake 3.x (validated with 3.27.2). The
[build instructions](../code/external/il-1.8.0-x86/modern-build/README.md)
describe cached archives, output paths, configuration, patches and licenses.
The build produces a DLL without deploying it into `game/`.

The release uses x86 `/O2 /MT /arch:SSE2`, a static CRT and static codec
libraries. All downloads, sources, temporary files and build products stay
under the selected build directory. Source preparation checks the pinned
archive and patch hashes. A completed preparation can be reused; it does not
rehash every extracted source file.

## Performance and validation

| Decoder | Median elapsed, three images | Median process CPU |
| --- | ---: | ---: |
| Official DevIL 1.8.0 | 1,183.556 ms | 851.5625 ms |
| Modern dependency build | 664.152 ms | 539.0625 ms |

Across ten rounds per DLL, the rebuilt decoder used **36.7% less CPU** and
**43.9% less elapsed time** for these images. Scheduling and CPU frequency
still affect these small local measurements; this is not a universal speedup
claim for every image or machine.

Timing uses the same unchanged VS2008 benchmark executable for both DLLs,
with the three original 2048x2048 RGBA console PNGs already in memory.
It includes decode, conversion if needed, output allocation/copy and cleanup;
it excludes file/PK3 reads, DLL initialization and GPU uploads. Two five-round
batches per DLL are run in official/rebuilt/rebuilt/official order.

Game measurements use four fresh processes in official/rebuilt/official/rebuilt
order, all loading 20kdm2 with the same configuration. These are not deliberately
cold filesystem-cache measurements. Graphics initialization and other unrelated
startup costs vary, so the console image decode scopes are the direct comparison.

| DLL | Console PNG decode total | First active frame | GL.Init |
| --- | ---: | ---: | ---: |
| Official | 1,302 ms | 46,421 ms | 18,248 ms |
| Rebuilt | 658 ms | 11,996 ms | 3,320 ms |
| Official | 936 ms | 9,134 ms | 1,733 ms |
| Rebuilt | 640 ms | 8,734 ms | 1,945 ms |

Console decode medians are **1,119 ms versus 649 ms**, a **42.0% reduction**.
All four runs reached active play and exited with code 0. The very slow first
official run includes an 18.248-second GL initialization stall and other
variable costs; the full first-frame difference cannot be attributed to DevIL.

After installing the candidate into both runtime locations, the lifecycle check
passed initial 20kdm2 loading, a second load, `vid_restart`, and clean exit.
Readiness markers occurred exactly once in order, with two server starts,
four renderer initializations and three cgame initializations. Its first-frame
time was 37.201 seconds; this functional run is not used as a speed comparison.

## Compatibility

- All 678 PNGs extracted from the installed PK3s decode successfully with
  identical dimensions, output format/type/origin and every copied pixel byte.
- A separate 74-fixture comparison includes game PNG/JPEG/TGA/DDS images and
  PNGSuite palette, grayscale, alpha and 16-bit fixtures. All 68 valid images
  match exactly; both DLLs reject the same six empty JPEG files. TGA is
  supplemental because QIO uses its own TGA loader.
- All 146 exported names and ordinals match the official DLL. Load/save extension
  sets also match. The rebuilt DLL imports only `KERNEL32.dll`, with no forwarded
  exports or delay imports, and needs no separate VC2015 redistributable.
- The optional-codec suite's 11 baseline-accepted fixtures match exactly,
  including lossless JP2, several TIFF compression modes and an MNG image.
  Nonidentity ICC color conversion and DXT1/3/5 compressed outputs match exactly.
  PNG/JPEG/JP2/TIFF save/reload checks pass for both DLLs.
- The candidate additionally accepts a valid JPEG-compressed TIFF rejected by
  the official DLL. Its 32x24 RGBA output matches all 3,072 bytes from Pillow.
  The strict capability comparison returns exit 1 for this added acceptance;
  it does not indicate a lost capability or pixel mismatch on accepted inputs.
- JNG, JBIG/LERC/Zstd TIFF and complete MNG animation behavior remain untested.
- The existing VS2008 image module was forced to rebuild successfully against
  the retained header/import library: zero errors and 20 pre-existing warnings.
  Its unchanged binary was retained after that check.

## Evidence

The deployed DLL is 1,913,856 bytes, SHA-256
`08e7202e7494cfd3a78724bb8e71f041163d13ac9d73028ce1b379da39d66a06`.
The tracked recipe completed successfully using the prepared source map and
static dependencies. Source preparation was separately exercised from cached,
hash-verified archives, including fresh extraction, reuse, corruption and
incomplete-tree rejection, spaces/non-ASCII paths, and TEMP/TMP restoration.
The preparation helper's network-download branch was not exercised; the source
archives had already been downloaded. Builds are not claimed bit-for-bit
reproducible across toolchain versions or PE timestamps.

Local raw evidence (ignored build artifacts):

- `build/modern-devil/full/build-manifest.json` and `full/logs/`
- `build/modern-devil/benchmark-final-20261220-011440.json`
- `build/tests/devil-decoders/run-20261220-011224-089-0c41c592` (678 PNGs)
- `build/tests/devil-decoders/run-20261220-011148-731-2d456fa5` (74 fixtures)
- `build/modern-devil/validation/run-20261220-011150-124` (API/optional codecs)
- `build/modern-devil/startup-comparison.json` (alternating QIO runs)
- `build/profiles/20261220-011847-764-lifecycle-3a1b7f85/run-01`
