# Map loading profile — 2026-12-20

The repeated inline BSP loading and plain-image decoding described below were
subsequently fixed; see [BSP cache results](cm-bsp-cache.md) and
[image cache results](image-script-cache.md). World-brush polyhedral features are
now built on first use instead of during the physics load; see section 12 of the
[startup optimization results](startup-optimization-results.md). This report's
measurements precede those fixes.

The clearest next fixes are sharing BSP data across inline collision-model loads and checking cached textures before decoding image-script inputs. Other substantial costs are graphics initialization/presentation, large-map surface and physics preparation, texture uploads, and eager player animation loading. Navigation meshes are rebuilt during every world load.

These are measurements under substantial host contention, not clean estimates of normal loading speed. A 26-second system sample during the second round recorded 99.925–100% CPU utilization across the machine, with roughly 14 GiB of physical memory available. Large wall-time changes must not be interpreted as regressions or as potential CPU savings.

## Method

- Runtime at commit `c2d410c7`, including the rebuilt DevIL 1.8.0 with libpng 1.6.59, zlib 1.4 and SSE2 filters. The separate [DevIL comparison](devil-modern-build.md) measured the three console PNGs at 649 ms median versus 1,119 ms with the official 1.8.0 DLL; all 678 installed PNGs matched exactly.
- Intel Core i7-6700HQ; NVIDIA GeForce GTX 1060; OpenGL 4.6, driver 581.57. Windowed 1024×768, OpenGL backend, 256 MiB hunk, existing input config, `developer 0`, `logfile 1`, local `devmap`.
- Fresh processes and sequential launches, initially interleaved by map. After the second-round large-map timeout, the final round ran before completing the three remaining second-round Quake 3 maps. OS and driver caches were not cleared. This is QIO loading Quake 3 content, not a benchmark of the original Quake 3 engine.
- The normal random spawn selection was retained (`code/game/g_client.cpp:186`), so the first rendered view was not fixed between launches. A controlled first-frame investigation should fix the viewpoint as well as reduce host contention.
- The nine external Quake 3 archives were mounted through `game/system/gameDirs.cfg`, using `"W:/GAMES/Q3/Quake III Arena (Complete)" "baseq3"`. The same mounts were used for every map; QIO assets retain priority. The temporary mount is restored after the suite, and no commercial assets are copied into the repository.
- Startup runs from `main_enter` to `first_active_frame`, after the first active `SCR_UpdateScreen` returns. It excludes executable loading before `WinMain` and does not measure monitor scanout. Whole-process duration includes shutdown and is not the startup metric.
- The first three launches used the earlier `wait 30` post-activation action; subsequent launches use `wait 1`. The action executes after the first-frame marker in both cases. This report only compares pre-marker measurements, not process lifetime or whole-process CPU totals.
- Inclusive scopes overlap. Exclusive values remove measured child scopes but still contain uninstrumented work, waits, scheduling delays and instrumentation overhead. Individual medians need not sum to the median startup time.

<!-- measurements:start -->
## Measurements

**16 of 18 attempts reached the first active frame and exited successfully.** Every map was attempted three times. Failed attempts are retained in the [measurement data](map-load-profile-data.json), but excluded from the following completed-run statistics. With censored runs and heavy contention, these are diagnostic observations rather than representative startup estimates.

| Map | Completed / attempts | First-frame median | Completed-run range |
|---|---:|---:|---:|
| cqb_sptest | 3/3 | 71.312 s | 23.357–84.296 s |
| 20kdm2 | 3/3 | 52.935 s | 48.890–91.242 s |
| cqb_ds_b3 | 2/3 | 144.123 s | 130.057–158.188 s |
| q3tourney5 | 3/3 | 39.622 s | 31.303–155.320 s |
| q3dm6 | 3/3 | 42.251 s | 37.294–125.575 s |
| q3dm11 | 2/3 | 61.938 s | 55.245–68.632 s |

Incomplete attempts:

- `cqb_ds_b3`, round 2: timed out at the 180-second process limit without a first-frame/readiness marker. Raw evidence: `build\profiles\20261220-013328-938-maps-20261220-012208-r2-cqb_ds_b3-25e4c70e\run-01`.
- `q3dm11`, round 3: timed out at the 180-second process limit without a first-frame/readiness marker. Raw evidence: `build\profiles\20261220-014704-820-maps-20261220-012208-r3-q3dm11-resumed-c1e4d04d\run-01`.

The final attempts of `cqb_ds_b3` and `q3dm11` were allowed 360 seconds after their earlier timeouts. Neither timeout is silently converted into a completed load time.

Median seconds for selected costs are below. The GL initialization and texture columns are inclusive interval unions; loading-screen, entity, surface and physics columns are exclusive. **Do not add this table to reconstruct startup:** unlisted work remains, and medians are taken independently.

| Map | GL/window init | Loading redraws | Entity spawn | BSP surfaces/materials | World physics | Texture upload incl. mipmaps |
|---|---:|---:|---:|---:|---:|---:|
| cqb_sptest | 21.910 | 6.461 | 0.405 | 0.316 | 0.235 | 10.376 |
| 20kdm2 | 20.991 | 9.011 | 0.097 | 1.307 | 0.375 | 7.488 |
| cqb_ds_b3 | 13.694 | 3.615 | 31.055 | 18.912 | 16.529 | 25.334 |
| q3tourney5 | 14.235 | 5.611 | 0.070 | 3.589 | 0.292 | 7.287 |
| q3dm6 | 12.763 | 2.430 | 0.305 | 6.809 | 1.108 | 10.123 |
| q3dm11 | 7.609 | 3.899 | 3.702 | 5.931 | 2.187 | 22.602 |

| Map | All image decode | Player spawn, exclusive | Recast own build timer | Active-to-first-frame |
|---|---:|---:|---:|---:|
| cqb_sptest | 1.401 | 2.186 | 0.343 | 8.175 |
| 20kdm2 | 1.025 | 2.146 | 0.652 | 0.860 |
| cqb_ds_b3 | 10.568 | 2.002 | 3.278 | 0.526 |
| q3tourney5 | 1.045 | 1.873 | 1.272 | 2.274 |
| q3dm6 | 1.035 | 2.023 | 0.395 | 0.516 |
| q3dm11 | 1.058 | 1.966 | 0.971 | 0.532 |

Recast is already inside renderer world-load time. The active-to-first-frame interval can contain other measured work, so it is not an additional additive category. Full ranges and individual run values are in the linked JSON.
<!-- measurements:end -->

## Reproducible remaining work

### Loading-screen presentation and graphics initialization

Every `addLoadingString` redraws and swaps immediately, without a frequency limit (`code/client/cl_loadingScreenMgr.cpp:65`). That makes coalescing progress redraws a concrete optimization candidate. It must preserve progress visibility and the final completed screen.

The engine requests swap interval zero (`code/sdl/sdl_glimp.cpp:525`), and `gl_callGLFinish` defaults to zero. Ordinary VSync has not been established as the cause of the stalls. Driver overrides, queued GPU work and host scheduling remain possible contributors. The current trace cannot distinguish them.

`GLimp_Init` includes SDL video/context creation, mode enumeration, two gamma-setting calls and input initialization. Joystick enumeration occurs before the `in_joystick` test, so disabling that cvar would not isolate it. `GL.GlewInit` wraps only `glewInit()`. Add wall and thread-CPU subscopes around these operations, loading-screen draw execution and `SwapBuffers` before selecting a graphics fix.

### Large-map geometry, entities and physics

`BSP.LoadSurfacesAndMaterials` combines material lookup/parsing, allocations, vertex/index processing, patch tessellation and patch VBO/IBO creation (`code/renderer/frontend/rf_bsp.cpp:639`). Patch uploads occur here and are absent from the later world-buffer upload scope. Split these operations with aggregate timers before choosing material-indexing, allocation or tessellation changes.

`G_SpawnMapEntities` also includes entity-file loading, event processing and `postSpawn2`; its entire cost is not attributable to collision. The `cqb_ds_b3` entity lump contains 778 definitions and 103 inline-model entities, including 68 explosive brushes and 21 rotating doors. The corresponding inline-model counts are 32 for `q3dm11` and 3 for `q3dm6`. Quake 3 `misc_model` definitions are skipped during spawning because their geometry is baked into the BSP.

The first `cqb_ds_b3` physics load spent 15.899 seconds before its large BVH constructor began; the logged constructor interval itself was 468 ms. `code/gphysics/bullet/btp_staticMapLoader.cpp` prepares brush/patch collision geometry and bodies before that constructor. Time those stages separately rather than treating the entire load as BVH construction.

World brushes also call `initializePolyhedralFeatures()` unconditionally (`code/gphysics/bullet/btp_cMod2BulletShape.cpp:44`), computing hull faces/connectivity. The caller's comment mentions debug drawing. Measure this separately and check all collision consumers before considering lazy initialization.

A concrete source-level issue is repeated BSP decompression for distinct inline collision models. The per-model cache avoids reloading the same `*N`, but each new model can call `CM_LoadBSPFileSubModel`, constructing a loader that reads the entire BSP again. For a packed map, that passes through `unzReadCurrentFile`. The 103 distinct inline-model definitions in `cqb_ds_b3` represent up to about 2.43 GB of repeated uncompressed BSP data if all take this path; the trace does not yet isolate the actual call count and time. Sharing the parsed BSP or its required collision lumps for the duration of a map load is a stronger next candidate than generic parser tuning. Cache lifetime must preserve map changes and existing model ownership.

Of its 68 explosive brushes, 66 are glass: their collision model is loaded before `postSpawn` skips creating a rigid body for glass. Thus the entity count should not be interpreted as 68 expensive dynamic-body creations.

### Textures and the first rendered frame

The first `cqb_ds_b3` run decodes `textures/obj_downs_sky/vanilla_sky_up.jpg` **eight times but uploads it once**. The seven later image loads total **2.208 seconds**, including 1.980 seconds of decode and 226 ms of reads. `MAT_ParseImageScript` evaluates and decodes the image expression before `MAT_CreateTexture` checks its cache (`code/materialSystem/mat_texturesScript.cpp:482`, `code/materialSystem/mat_textures.cpp:242`). This bypasses the earlier filename-alias optimization in `MAT_RegisterTexture`. Checking a compatible cached result before decoding plain image expressions is a specific next fix; transformed image expressions and texture wrap semantics need to remain correct.

The other successful `cqb_ds_b3` run reproduces eight decodes and one upload. Its seven later image loads total 5.066 seconds, including 4.914 seconds of decode and 152 ms of reads. The repeated work is confirmed in both completed runs; its variable wall time under contention is not an independently measured CPU-saving estimate.

Image decode spans include conversion, copying and cleanup. Image lookup/read spans include extension probes and ZIP decompression. Texture upload spans include the nested mipmap calls; the hardware mipmap span includes base-level `glTexImage2D`, generation and error checks. These are CPU-side wall measurements, not GPU timestamps.

Embedded lightmap color adjustment and upload are combined in `BSP.LoadEmbeddedLightmaps`. Their direct `MAT_CreateLightmap` path is not represented by the ordinary `Texture.Upload` scopes. Split adjustment from upload to understand Quake 3 maps with many embedded lightmaps.

One `q3dm6` run took 12.497 seconds from `CA_ACTIVE` to the first-frame marker. This first-render gap needs scopes around scene setup, shader use, draw submission and presentation; it is not evidence that PNG decoding remains responsible.

After the FPS TIKI parse returns, view-model setup can still allocate skeletal instances, register/remap materials, copy surface buffers and perform initial CPU skinning (`code/cgame/cg_viewModel.cpp:334`, `code/renderer/frontend/rf_entities.cpp:343`). These operations lack dedicated scopes. Shader compilation/linking has a `GL.LoadUncachedShader` scope, but it is emitted only on return. Add entry markers as well as CPU/wall timings to distinguish an unfinished call from an uninstrumented gap.

### Shared costs: player assets, navigation and archive indexes

Player spawning loads `police1.tik` and the shared human animation definitions. The TIKI loader eagerly constructs skeletal animations, including parsing text MD5 animation files (`code/tiki/tiki_api.cpp:626`, `code/modelLoader/skelAnimMD5.cpp:131`). TIKI objects already have a model cache. Separate animation reads, parsing and allocation before considering shared animation data, lazy loading or a compiled cache.

Renderer world loading unconditionally invokes the Recast build (`code/rd/rd_api.cpp:170`). A prebuilt/cacheable navigation mesh keyed by geometry and build settings is a concrete candidate. Recast's own logged total is already inside renderer world-load time and must not be added to it. It excludes geometry extraction and wrapper work.

The filesystem still starts twice: initially and during `FS_Restart` for the local server. Restart destroys and rebuilds the archive indexes. Reusing validated directory metadata could eliminate a scan while preserving mount precedence, changed-file handling and feed-dependent metadata. Material-script scanning and reading the BSP itself are smaller measured costs than the stages above.

## Evidence and limits

Raw suite data: `build/profiles/multi-map-analysis/suite-20261220-012208/`. Each referenced batch retains the input config, launch arguments, executable/config hashes, console log and raw trace. The suite also records the DevIL and mount-config hashes.

`scripts/profile-startup.ps1 -Map q3dm6 -RunCount 3` now selects a map and records its name. External Quake 3 data must be mounted as described above when reproducing those maps. `scripts/analyze-startup.py <batch-directory> --chrome` produces per-run summaries and Chrome/Perfetto traces.

The opt-in tracer flushes each event to disk (`code/shared/startupProfile.h:38`). This overhead is included in parent exclusive time or trace gaps; it is not calibrated away. The logs also contain missing optional asset warnings. Reaching the first active frame and exiting successfully establishes startup completion, not exhaustive gameplay or visual compatibility.
