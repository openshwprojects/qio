# DevIL 1.8.0 upgrade

This report records the original official-binary upgrade. The subsequent
[modern dependency rebuild](devil-modern-build.md) replaces that runtime and
supersedes its VC2015 redistributable requirement.

Updated the Windows x86 ANSI runtime from DevIL 1.7.8 to the official 1.8.0
Release build. Both deployed DLL copies, the core header, import library, and
project references are updated together. The image-loading code and assets are
unchanged. This is the upstream binary release, not a custom rebuild of DevIL.

The upstream SDK URL, archive checksum, license, and Visual C++ 2015 x86 runtime
requirement are recorded in `code/external/il-1.8.0-x86/README.md`.

## PNG performance

The isolated benchmark used the three original 2048x2048 RGBA console images,
with PNG bytes already in memory and the existing QIO DevIL initialization.
It includes decode, conversion if required, output allocation/copy, and cleanup;
file/PK3 reads, DLL initialization, and GPU work are excluded. The same VS2008
benchmark executable was run against each DLL for five rounds.

| Decoder | Median elapsed, three images | Median process CPU |
| --- | ---: | ---: |
| DevIL 1.7.8 | 1,168.771 ms | 1,000.000 ms |
| DevIL 1.8.0 | 923.260 ms | 750.000 ms |

That is 25% less CPU for the three images. Background scheduling affects elapsed
times; these are successive batches, not interleaved benchmark rounds.

Four fresh QIO processes then alternated 1.7.8 / 1.8.0 / 1.7.8 / 1.8.0 with the
same rebuilt image module, map and configuration. Each loaded the backdrops once.

| DevIL | Backdrop Image.Decode total | First active frame | GL.Init |
| --- | ---: | ---: | ---: |
| 1.7.8 | 1,245 ms | 9,526 ms | 1,682 ms |
| 1.8.0 | 928 ms | 8,436 ms | 2,297 ms |
| 1.7.8 | 1,146 ms | 8,241 ms | 2,637 ms |
| 1.8.0 | 874 ms | 7,524 ms | 2,039 ms |

Backdrop medians were **1,195.5 ms versus 901 ms**, a 24.6% reduction. First-frame
medians were 8,883.5 versus 7,980 ms, but this small sample and variable unrelated
startup costs do not establish that the full 903.5 ms difference came from DevIL.
All four runs reached active play and exited with code 0. The comparison restored
the 1.8.0 DLL afterward, verified against the SDK checksum.

## Compatibility and build checks

- Runtime build: 18 projects succeeded, zero failed, four optional projects
  skipped. imageLib was additionally forced to rebuild against the new header
  and import library, with zero errors and existing compiler/linker warnings.
- Lifecycle test passed: initial 20kdm2, second map load, `vid_restart`, and clean
  exit; readiness markers occurred once in order, with two server starts, four
  renderer initializations and three cgame initializations.
- Strict decoder comparison covered 59 extracted game assets and 15 valid
  PNGSuite fixtures. Dimensions, output format/type, alpha and orientation agree.
- **All 35 PNG/TGA/DDS fixtures match byte-for-byte**, including the three large
  backdrops and palette/grayscale/alpha/16-bit PNGs. TGA is supplemental because
  QIO uses its own TGA loader. The filtered 35-fixture regression passed.
- Both decoders reject the same six zero-byte JPEG archive entries.
- **22 of 33 successfully decoded JPEGs have different RGB reconstruction.**
  The strict all-format comparison reports these differences as failures; no
  tolerance was introduced to hide them. Most mean absolute RGB differences are
  0.10–0.70 levels out of 255. The largest is lavahell.jpg: mean 2.82, RMS 4.28,
  maximum single-channel difference 43. Alpha is identical. The largest pair was
  visually inspected; there is no channel swap or orientation change. Independent
  Pillow decoding matches all 33 old outputs, so this is a real behavior change.
- Candidate-vs-candidate harness self-check passed all nine TGA/DDS fixtures.

The JPEG differences are retained as a documented decoder-upgrade behavior
change. This upgrade is not a promise of byte-identical output for every format.
No editor or standalone legacy tool build was performed.

## Reproduction and local evidence

`scripts/tests/test-devil-decoders.ps1` loads each supplied DLL by absolute path in
its own process and compares full pixel buffers and metadata. It fails on any
difference and reports matching decode rejection separately. Use an extracted
fixture directory and keep the baseline DLL outside `game/`:

```powershell
& scripts/tests/test-devil-decoders.ps1 `
  -BaselineDll build/devil-upgrade/baseline/DevIL.dll `
  -CandidateDll game/DevIL.dll `
  -FixtureDirectory build/devil-upgrade/fixtures `
  -Extensions @('png', 'tga', 'dds')
```

Omit `-Extensions` to include the known JPEG differences; that comparison fails
strict equality intentionally and saves detailed results.

Local evidence, generated on 2026-12-19:

- Isolated baseline: `build/bench/png-decode/results-devil-upgrade-baseline.csv`
- Isolated candidate: `build/devil-upgrade/bench-1.8.0/results.csv`
- Fixture provenance: `build/devil-upgrade/fixtures/manifest.json`
- Full comparison: `build/tests/devil-decoders/run-20261219-234829-779-1cff7fc6`
- PNG/TGA/DDS regression: `build/tests/devil-decoders/run-20261219-235154-633-bda20d54`
- JPEG independent check: `build/devil-upgrade/jpeg-pillow-comparison.json`
- Lifecycle: `build/profiles/20261219-235046-345-lifecycle-26788cea`
- Alternating run metadata and trace paths: `build/devil-upgrade/startup-comparison.json`
- Extracted timing totals: `build/devil-upgrade/startup-timings.json`
