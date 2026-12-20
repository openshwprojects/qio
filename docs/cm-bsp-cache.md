# CM BSP cache — 2026-12-20

CM now loads a map's BSP once and reuses the loaded data when constructing
distinct inline collision models (`*1`, `*2`, etc.). The previous per-model cache
only avoided work when the same model was requested again; each new model loaded
the entire BSP into a temporary buffer.

For `cqb_ds_b3`, the instrumented baseline confirms **103 full BSP loads** per
startup. The cached build performs **one**, while still constructing all
103 inline models. The BSP entry in `cqb_ds_b3.pk3` uses ZIP DEFLATE, with
6,412,119 compressed bytes and 23,631,352 uncompressed bytes. The compression is
in the PK3 container, not the BSP format. The change eliminates 102 reads and
approximately 2.41 GB of repeated uncompressed BSP output for this map. This is
logical decompression/read volume, not measured physical disk traffic.

## Implementation and lifetime

- `code/cm/cm_inlineBSPModel.cpp` owns a lazy, single-entry cache containing the
  requested map name and `bspPhysicsDataLoader_c`. It preserves filename fallbacks
  and publishes the cache only after a successful load. Failed loads release
  their temporary data.
- `CM_LoadWorldMap` clears the cache on every load, including the same map name
  and transitions to other map formats. `CM_FreeAllModels` also clears it,
  covering game shutdown, restart and CM shutdown. Ordinary video restart does
  not discard server collision data.
- Extracted collision models own their brush planes and surface data; they do
  not borrow pointers from the cached BSP. Existing per-model caching remains.
- One source buffer stays resident for the map lifetime: approximately 23.6 MB
  on this map. Other BSP consumers, such as world physics, retain their existing
  loading paths.
- Opt-in `CM.BSP.LoadFile <map>` and `CM.BSP.BuildSubModel` scopes distinguish
  source loading from collision-model construction. Counting the first scope
  establishes actual load calls for successful runs.

## Measurements

Four fresh processes ran in **before / after / after / before** order. The
baseline uses the same profiling scopes and filename resolver refactor, without
the cache. The executable, input configuration, assets and other modules were
unchanged; only `cmx86.dll` changed. No external Quake 3 mount was active. OS caches
were not cleared. All four runs reached the first active frame and exited with
code zero.

| Metric | Before, median of two runs | Cached, median of two runs |
|---|---:|---:|
| CM BSP load calls per startup | 103 | 1 |
| CM BSP loading | 14.1775 s | 0.1325 s |
| Inline collision models constructed | 103 | 103 |
| Inline model construction | 0.016 s | 0.012 s |
| Entity spawning, inclusive | 14.8795 s | 0.453 s |
| Main entry to first active frame | 43.7765 s | 26.136 s |

Entity spawning fell by approximately **97%** in these runs. Its scope includes
BSP loading and model construction, so these rows must not be added together.
Whole-startup timings also contain variable graphics and unrelated loading costs;
the repeated-load count and direct CM scopes are the stronger evidence of this
fix. These are local measurements with two runs per build, not a universal
performance estimate.

Individual measurements and module/configuration hashes are retained in
[cm-bsp-cache-results.json](cm-bsp-cache-results.json). Raw traces, logs and launch
arguments are under the referenced `build/profiles/` directories. Build logs and
both comparison DLLs are retained under `build/cm-bsp-cache/`.

## Validation

The Release CM module built with Visual C++ 2008 with zero errors. The new
`scripts/tests/test-cm-bsp-cache.ps1` exercises initial loading, a same-map reload,
a map change and video restart, then checks ordered readiness, clean shutdown,
one BSP load per server load, and multiple model builds from that cached source.

The real lifecycle run passed: `cqb_sptest` built 28 models from one BSP load,
reloading it built 28 models from a fresh single load, and changing to
`cqb_ds_b3` built 103 models from one load. Video restart added no collision BSP
loads. All four activation markers and final readiness occurred exactly once
in order, and the process exited with code zero. Evidence:
`build/profiles/20261220-090147-280-cm-bsp-cache-025e46af/run-01/cm-bsp-cache-validation.json`.

Run the integration check with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-cm-bsp-cache.ps1
```

It also supports `-PrepareOnly` and `-VerifyRunDirectory`. The verifier was checked
with synthetic success and failure cases, including duplicate or misplaced BSP
loads, an extra video-restart load, missing model work, reordered readiness and
timeout.
