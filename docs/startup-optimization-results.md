# Startup optimization results

Each optimization below is committed separately, including the rebuilt runtime files it changes. The opt-in profiler and Windows build helper were committed first as the baseline.

Measurements use `scripts/profile-startup.ps1`, `developer 0`, `logfile 1`, windowed OpenGL at 1024x768, and 20kdm2. Times stop after the first active rendered frame. Filesystem caches are not cleared. System load varies, so isolated single-run times are validation observations, not controlled speedup estimates.

| Step | First active frame | Server starts | Renderer initializations | Validation |
|---|---:|---:|---:|---|
| Original profile, 3 runs | 15.372 s median | 2 | 4 | All runs exited successfully |
| Build Windows arguments once | 20.977 s, 1 run | 1 | 3 | One map command and one readiness marker; successful exit |
| Batch native console updates | 56.860 s, 1 run | 1 | 3 | Successful exit; native console work fell to 0.436 s despite unrelated startup stalls |
| GPU mipmap generation | 64.978 s, 1 run | 1 | 3 | 2.416 s in mipmap calls versus 6.790 s with forced GLU; context initialization dominated elapsed time |
| Reuse initial local renderer | 10.402 s, lifecycle run | 1 | 1 | Initial map, second map and video restart all reached active play and exited cleanly |
| Cache texture filename aliases | 11.746 s, 1 run | 1 | 1 | Eight flame images uploaded once each instead of four times each |
| One-pass PK3 indexing, all six changes | 19.105 s median, 3 runs | 1 | 1 | All first-frame markers and clean exits verified |
| Limit reuse to initial queued map | 9.608 s, lifecycle run | 1 | 1 | Immediate and delayed-menu lifecycle regressions passed |

## 1. Windows argument construction

Removed the redundant copy of `lpCmdLine` before reconstructing the command line from `__argv`. This preserves quoted multiword arguments while preventing every startup command from being queued twice.

Validation: runtime build succeeded (18 projects, zero failures). The quoted `activeAction` command executed correctly, exactly one server startup occurred, and the game reached its first active frame and exited normally. This run was slower overall than the earlier baseline despite doing less initialization, so no speedup is inferred from its elapsed time alone.

Trace: `build/profiles/20261219-224207-484-fix01-arguments-d012de15`.

## 2. Native console batching

Coalesce edit-control updates into bounded 32 KiB batches at 50 ms intervals. A timer delivers sparse output; append-side deadlines work during startup sections without message pumping. Copy, show, activation, shutdown and fatal errors flush pending output. Clear resets both queued text and scrollback accounting. Hidden/minimized consoles avoid periodic repaint work, while capacity flushes keep memory bounded.

Validation: Release runtime build passed. `scripts/tests/test-console-batching.ps1` passed against production functions and a real hidden Win32 edit control, covering sparse/burst output, order, capacity, Clear, visibility transitions, clock wrap and timer failure. Live startup reached the active frame and exited normally. Native console time was 0.436 s (Console.Win32 self time plus Console.Flush), compared with 3.868 s in the preceding run. These figures account for nested flushes without double counting. Overall startup time was dominated by unrelated graphics/asset stalls, so it is not used as a controlled comparison.

Trace: `build/profiles/20261219-224641-020-fix02-console-82f08cd4`.

## 3. GPU mipmap generation

Use the supported core/ARB or EXT mipmap generator for power-of-two textures within the device size limit. Preserve GLU's resizing behavior for other dimensions. A failed GPU upload recreates the texture and disables acceleration for the rest of that context; `gl_generateMipmaps 0` explicitly selects the legacy path. Texture filtering, wrapping and base image dimensions are unchanged. Driver-generated lower mip levels can differ slightly from GLU's filtering.

Validation: Release build passed; accelerated and forced-GLU startups both reached the first active frame and exited successfully, without OpenGL upload errors. Before that frame, the accelerated run used 70 GPU calls (2.156 s) and three GLU fallbacks (0.260 s); the control used 73 GLU calls (6.790 s). Total startup was 64.978 s accelerated versus 28.172 s in the control, dominated by variable SDL/OpenGL context and GLEW initialization (44.869 s in the accelerated run). These observations support the local mipmap change, not an overall speedup estimate. Capability-failure recovery was inspected but not induced on this GPU.

Traces: `build/profiles/20261219-225744-424-fix03-gpu-control-92a6aba7` and `build/profiles/20261219-225415-829-fix03-glu-control-0ba0e2b9`.

## 4. Initial local renderer reuse

Preserve the boot renderer for the initial queued local map when it has no world and no active client game. When accepting that server's gamestate, reuse it instead of flushing it again. GUI initialization is independently idempotent because `Hunk_Clear` can unload the GUI while preserving this renderer. The additional guard in section 7 limits this reuse to process startup; later loads, remote connections, error flushes and video restart retain their original teardown paths.

Validation: Release build passed (18 projects, zero failures). `scripts/tests/test-startup-lifecycle.ps1` loaded 20kdm2, loaded it again, then ran `vid_restart`. All four readiness markers appeared exactly once in order, with two server starts, three renderer initializations and three client-game initializations across the whole test, followed by exit 0. Before the first active frame there was exactly one renderer/context and one console-material registration, versus three after the argument fix (four originally). Initial startup was 10.402 s, including 1.775 s for the console material and 2.157 s for GL initialization. The lifecycle run is functional validation, not a controlled timing comparison. Remote-server behavior was not exercised.

Trace and validation: `build/profiles/20261219-230127-558-lifecycle-dbfe62ac/run-01`.

## 5. Texture filename aliases

Cache both the requested filename and the image loader's resolved filename, with the exact wrap mode as part of the alias key. Requests such as `flame1.tga` that resolve to `flame1.jpg` now reuse the existing texture. Distinct wrap modes retain distinct textures. Texture owners keep their resolved names; non-owning aliases are cleared before those owners are freed. Failed loads are not cached, so later retries still work.

Validation: Release build and `scripts/tests/test-material-aliases.ps1` passed. The test compiles production registration code and covers request/canonical aliases, case, extension collisions, wrap separation, image-module absence, failed-load retries, cleanup and reinitialization. Live 20kdm2 startup reached the active frame and exited successfully. Each of `flame1` through `flame8` was uploaded once instead of four times, removing 24 redundant decode/upload sequences. First-frame time was 11.746 s; individual upload timings varied sharply from the preceding run, so the verified reduction in work is the useful comparison.

Trace: `build/profiles/20261219-230249-772-fix05-aliases-fdd216ae`.

## 6. One-pass PK3 directory indexing

Retain entry names, ZIP offsets and uncompressed lengths during the existing directory scan, then construct the same compact index from that metadata. This removes the second minizip traversal. Checksum inputs remain in original directory order, and hash chains preserve duplicate-file precedence. Temporary metadata is freed after indexing; allocation and directory-read failures release prior allocations and the archive handle.

Validation: `scripts/tests/test-pk3-index.ps1` passed with production functions and bundled minizip/zlib. Fixtures cover stored/deflated reads through saved offsets, empty archives, duplicate names, hash collisions, maximum accepted filenames, oversized names, a corrupt directory and all allocation failure points. An additional old/new comparison covered all 38 installed PK3s and 6,951 entries with two checksum feeds; names, order, offsets, lengths, both checksums and every hash chain matched exactly. The largest archive had 1,957 entries, using about 145 KiB of temporary metadata. Three optimized-build timing pairs were inconclusive under variable system load, so no standalone indexing speedup is claimed.

Evidence: `build/tests/pk3-index/installed-comparison.txt`. Rechecking the original trace also corrected its archive-only count to 38 archives / 114 calls and a 0.854 s median.

## 7. Preserve asset refresh after menu-time changes

Review identified that an archive added while the engine is at the menu becomes visible at `FS_Restart`, after the server's renderer initialization. Reusing that renderer for a later load could retain old material definitions. Restrict reuse to `cls.framecount == 0`, and consume its eligibility once when the local gamestate arrives. Later loads retain the original post-restart flush, including refresh of both archive and loose assets. Initialization ordering is unchanged.

Validation: Release build passed. The updated lifecycle test passed twice: immediate startup used four renderer initializations across the whole initial-map/reload/video-restart sequence; `-FromMenu` delayed the map by three frames and used six, confirming full refresh on both map loads. Both sequences reached all readiness markers exactly once in order and exited with code 0. Immediate first-frame time was 9.608 s; delayed first-frame time was 12.290 s. The first map in the immediate test still used exactly one renderer. These lifecycle runs are not part of the three-run timing batch below.

Traces: `build/profiles/20261219-231407-947-lifecycle-7c9ef420` and `build/profiles/20261219-231444-747-lifecycle-menu-ac6a67e9`.

## Combined validation

Release build passed: 18 projects succeeded, zero failed, four optional projects skipped. Three fresh-process runs with all six changes reached their first active frame at 17.204, 24.757 and 19.105 s and exited with code 0. This is slower in wall time than the original 15.372 s median, so **an overall startup-time improvement has not been demonstrated under these changing conditions**. Whole-process CPU time (including the fixed post-activation wait and shutdown) was 7.734, 8.484 and 8.891 s, compared with an original median of 15.188 s. That CPU measure is separate from startup elapsed time.

Every run performed one server start and one renderer/context initialization, compared with two and four originally. Console backdrop layers were loaded once each instead of four times; the eight flame images were uploaded once each instead of four times. PK3 indexing made 76 archive calls (38 archives across two filesystem startups), with one directory traversal per call. Native console work was 0.378 s median, accounting for nested flushes.

The remaining largest measured scopes were OpenGL initialization (7.089 s median, range 3.729–7.794), world registration (3.137 s), console-material registration (2.710 s), and player spawn (2.487 s). These inclusive values overlap with their children and must not be added to estimate startup time. This work preserves the existing backdrop assets and dimensions.

Batch: `build/profiles/20261219-230706-374-optimized-final-fee2fd6d` (raw traces, logs, launch metadata and Chrome/Perfetto exports).

## 8. DevIL 1.8.0 upgrade

Updated the bundled DevIL runtime, core SDK files and project references. An isolated five-round comparison reduced median CPU time for the three console PNGs from 1,000 ms to 750 ms. Four alternating in-game runs reduced their median decode scope total from 1,195.5 ms to 901 ms. Runtime build, forced imageLib rebuild, and the full 20kdm2 reload/video-restart lifecycle passed. All 35 PNG/TGA/DDS fixtures matched exactly. JPEG reconstruction differs on 22 fixtures; this behavior change and the new VC2015 x86 runtime prerequisite are documented in [the upgrade report](devil-upgrade.md), together with raw evidence and limits on timing conclusions.

## 9. Modern DevIL dependency build

Rebuilt DevIL 1.8.0 with VS2022, libpng 1.6.59, zlib 1.4 and SSE2 PNG filters,
retaining its codec families and IJG JPEG 9b. Ten isolated rounds per DLL reduced
median CPU for the three console PNGs from 851.563 ms to 539.063 ms (36.7%).
Four alternating 20kdm2 runs reduced their median in-game decode total from
1,119 ms to 649 ms (42.0%). Variable graphics initialization prevents attributing
the much larger whole-startup difference to this change.

All 678 installed PNGs match exactly. The mixed-format regression, API/ordinal
checks, tested optional codecs, ICC conversion, Squish compression, image module
rebuild and map/reload/video-restart lifecycle passed within the scope documented
in [the rebuild report](devil-modern-build.md). The rebuilt DLL additionally
accepts JPEG-compressed TIFF. It uses a static CRT and replaces the previous
VC2015 redistributable requirement. Source pins, patches, licenses and a build
recipe are checked in with both deployed DLL copies.

## Multi-map profiling follow-up

The [six-map loading report](map-load-profile.md) covers 18 attempts using QIO
maps and the external Quake 3 installation: 16 completed and two reached the
180-second process limit. It identifies repeated BSP decompression for distinct
inline collision models, image decoding before a texture-cache lookup, and
substantial geometry/physics preparation. Per-map measurements and failed runs
are retained in the report data. Heavy host CPU contention prevents treating
these wall times as representative startup speeds or a DevIL speedup comparison.

## 10. Cache BSP source data for inline collision models

CM now shares one loaded BSP across distinct inline collision models and clears
it on every map load and model teardown. Four alternating `cqb_ds_b3` runs
confirmed 103 BSP loads before the fix and one afterward, while both builds
constructed 103 inline models. Median BSP loading fell from 14.1775 s to
0.1325 s; inclusive entity spawning fell from 14.8795 s to 0.453 s. See
[the cache report](cm-bsp-cache.md) for measurements, memory cost and lifecycle
validation.

## 11. Check cached image-script textures before decoding

Top-level image filenames now reuse a compatible texture before decoding, using
the existing parser tokens, exact texture key and wrap-aware alias lookup.
Nested image operations retain their pixel-processing path. Four alternating
`cqb_ds_b3` runs confirmed the repeated sky JPEG falls from eight reads/decodes
to one, with one upload in both builds. Median sky image loading fell from
1.5075 s to 0.1755 s; total image decode calls fell from 395 to 363 while texture
uploads stayed at 364. See [the image-cache report](image-script-cache.md) for
the measurements and regression coverage.

## 12. Defer polyhedral features for static world brushes

Every solid world brush became a Bullet convex hull whose polyhedral features
(hull computation, face merging, unique edges and the SAT internal box) were
built during the map load. Bullet only reads them when two featured shapes
collide (contact clipping) or when physics wireframe debug drawing is on.
World brushes now request them with `deferPolyhedralFeatures()`, and
`getConvexPolyhedron()` builds them on first use. Entity hulls still build them
immediately. The player capsule and spheres never trigger a build; a crate or
barrel builds only the brushes it touches. `btd_drawWireFrame 1` builds features
for every drawn brush on its first frame. The change adds a member to
`btPolyhedralConvexShape`, so the Bullet libraries must be rebuilt with the
physics module (`scripts/build-vs2008.ps1` does both).

Validation: `scripts/tests/test-physics-brush-load.ps1` replays the production
brush pipeline on 23,637 `cqb_ds_b3` and 950 `20kdm2` brushes (fixtures from
`extract-bsp-brush-planes.py`). Deferred features are bit-identical to eager ones;
4,112 contact cases against a featured hull, box, sphere and capsule match
exactly; 103 dynamic hulls settled on brushes end at identical transforms.
The stand-alone `cqb_ds_b3` brush stage fell from 6.5–6.8 s to 0.60–0.65 s.

Headless dedicated A/B (`profile-startup.ps1 -Dedicated`, before/after/after/before,
medians of two runs each; only `gphysics_bulletx86.dll` changed):

| Map | `G_LoadPhysicsMap` | Server ready after start |
|---|---:|---:|
| `cqb_ds_b3` | 6,494 → 1,022 ms | 7.90 → 2.43 s |
| `q3dm6` | 500 → 74 ms | 1.38 → 0.93 s |
| `20kdm2` | 156 → 25 ms | 1.03 → 0.78 s |

New `Physics.BSP.*` scopes split the rest of the `cqb_ds_b3` physics load: brush
conversion (plane intersection, hull shapes and one static body per brush)
about 0.7 s, the patch-surface BVH about 0.17 s and reading the BSP about 0.15 s.

## 13. Skip Bullet SAT internal boxes

`btConvexPolyhedron::initialize()` fitted an internal box to every hull. Bullet
only uses it to speed up the optional SAT contact path
(`btDispatcherInfo::m_enableSatConvex`), which QIO never enables; QIO uses GJK
with polyhedral contact clipping. `BT_ENABLE_POLYHEDRAL_SAT_INTERNAL_OBJECTS`
now defaults to 0 in `btConvexPolyhedron.h`. Hull faces, edges and clipping are
retained. Since section 12, world brushes build features only on first contact,
so this mainly speeds up entity hulls and those first builds.

Validation: `scripts/tests/test-bullet-polyhedron.ps1` with the `20kdm2` and
`cqb_ds_b3` plane fixtures (24,594 hulls) requires identical hull vertices,
faces, edges and centers, and identical contacts on the GJK/clipping path.
SAT-path contacts are reported: 12,695 of 18,437 lines differ because internal
boxes can choose another separating axis. Feature initialization for those
hulls took 3.5–4.6 s instead of 5.5–5.9 s in the same test.
