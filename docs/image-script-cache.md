# Reuse cached textures before decoding image-script literals

`MAT_ParseImageScript` now checks the existing texture cache before decoding a
top-level image filename. On `cqb_ds_b3`, the sky JPEG
`textures/obj_downs_sky/vanilla_sky_up.jpg` is read and decoded **once instead of
eight times**, with one texture upload in both builds.

## Behavior

The cache lookup runs in the existing literal branch, after its normal token
consumption. It uses exactly the source substring that `MAT_CreateTexture` uses
as its key, including any leading whitespace/comments, and requests
`TWM_REPEAT`. An internal read-only wrapper uses the existing alias-aware,
wrap-aware texture lookup. Cache misses follow the existing decode/create path.

Only the top-level call enables this lookup. Nested operands in expressions such
as `add(...)`, `invert(...)`, and `heightmap(...)` still load pixels for their
operations. Repeated compound expressions still evaluate as before. Quoted
names, filename-extension aliases, missing-file retries, and the unquoted
filename-parenthesis fallback retain their existing behavior. No decoded-pixel
cache or extra map-lifetime allocation is introduced; texture teardown continues
to clear the existing aliases and textures.

## Measurements — 2026-12-20

Four fresh processes ran in **before / after / after / before** order. Only
`materialSystemx86.dll` changed. The CM BSP cache remained enabled in all runs;
its trace recorded one collision BSP load each time. The executable, input
configuration, other modules and assets were unchanged, with no external Quake 3
mount. OS caches were not flushed. All four launches reached the first active
frame and exited with code zero.

| Metric | Before | Cached |
|---|---:|---:|
| Sky JPEG reads/decodes per startup | 8 | 1 |
| Sky texture uploads per startup | 1 | 1 |
| Sky decode time, median | 1.381 s | 0.160 s |
| Sky image-load time, median | 1.5075 s | 0.1755 s |
| All image decode calls per startup | 395 | 363 |
| All texture upload calls per startup | 364 | 364 |
| All image decode time, median | 5.565 s | 3.236 s |
| Main entry to first active frame, median | 34.206 s | 28.570 s |

Each median uses two runs. The sky's image-load span includes lookup/read,
decode/conversion and cleanup, so it overlaps the decode row. Its measured
reduction is approximately **88%**, or **1.33 seconds**. The earlier diagnostic
suite's 2.2–5.1 seconds for seven redundant loads came from different runs under
heavy contention; those values are not used as this comparison's baseline.
Whole-startup timings contain other variable costs and must not be attributed
entirely to image caching.

Per-run measurements and binary/configuration hashes are in
[image-script-cache-results.json](image-script-cache-results.json). Raw traces,
logs, input configuration and arguments remain in its referenced
`build/profiles/` directories. Comparison DLLs and build logs are under
`build/image-script-cache/`.

## Validation

The Release material-system module built with Visual C++ 2008 with zero errors.
The extended `scripts/tests/test-material-aliases.ps1` passed with the production
texture registration code, parser, image-script evaluator and vector code. Image
and renderer doubles supply deterministic pixels and count operations without
requiring a graphics context.

The regression checks eight references yielding one decode/upload, exact parser
position and cache keys, quoted paths, extension aliases, wrap-mode separation,
actual nested-transform output pixels, failed-load retries, parenthesized
filenames and texture free/reload lifetime.

The real game lifecycle also passed: `cqb_sptest`, reloading `cqb_sptest`, changing
to `cqb_ds_b3`, then `vid_restart` and clean exit. The sky JPEG was decoded and
uploaded once for the large-map load, then once again after video restart
recreated the textures. All readiness markers occurred exactly once in order.
The CM cache remained correct: one BSP load per server load and 28/28/103 inline
models. The lifecycle and sky-event evidence is included in the linked JSON;
its raw run is
`build/profiles/20261220-095130-562-cm-bsp-cache-782ad296/run-01/`.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-material-aliases.ps1
```
