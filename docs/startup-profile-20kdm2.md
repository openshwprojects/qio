# 20kdm2 startup profile — 2026-12-19

Startup to the first active rendered frame took **15.372 seconds median** over three fresh processes (13.782–15.372 seconds). The largest measured costs are repeated console-background image processing and synchronous Windows console updates. A Windows command-line bug also executes `+devmap 20kdm2` twice.

## Measurement

- Release Win32 build with Visual C++ 2008; runtime build succeeded: 18 projects, zero failures, four optional projects skipped.
- Intel Core i7-6700HQ; NVIDIA GeForce GTX 1060; OpenGL 4.6, driver 581.57.
- OpenGL backend, windowed 1024×768, 256 MiB hunk, existing `game/baseqio/qioconfig.cfg`, restored archives present.
- Primary runs: `developer 0`, buffered `logfile 1`, loopback local server, `+devmap 20kdm2`.
- Wall-clock scopes use the same engine clock across modules. Start is entry to `WinMain`; end is after the first `CA_ACTIVE` screen update and buffer swap returns. This excludes OS executable loading before `WinMain` and does not measure monitor scanout.
- Fresh processes with the operating-system file cache left intact, following earlier diagnostic runs. These are warm-cache observations, not cold-disk benchmarks.
- All three runs reached the readiness marker and exited normally. Process lifetime includes 30 command-buffer waits and shutdown, so it is not the startup metric.

Primary artifacts: [`normal-842b2da2`](../build/profiles/20261219-223002-548-normal-842b2da2/), including input config, executable/config hashes, exact arguments, logs, raw TSV, per-run summaries, and Chrome/Perfetto traces. [`startup-summary-all.json`](../build/profiles/20261219-223002-548-normal-842b2da2/startup-summary-all.json) contains all aggregate scope measurements.

| Run | First active frame | CA_ACTIVE to first frame |
|---|---:|---:|
| 1 | 15.372 s | 0.268 s |
| 2 | 15.372 s | 0.328 s |
| 3 | 13.782 s | 0.340 s |

## Largest measured costs

Times below are medians of each run's total for the named operation. **Inclusive scopes overlap: do not add this table or the duplicate-server duration to obtain total startup time.**

| Operation | Calls per startup | Median | Range | Interpretation |
|---|---:|---:|---:|---|
| Console-background material registration | 4 | **6.165 s** | 6.004–6.669 s | Three large PNGs decoded and uploaded on every renderer initialization |
| Native Windows console output | 559 | **2.875 s** | 2.652–3.009 s | Synchronous edit-control updates on the startup thread |
| World registration (`Renderer.LoadWorldMap`) | 1 | **1.614 s** | 1.330–2.320 s | Includes BSP surfaces/material dependencies and console output |
| OpenGL backend initialization | 4 | **1.612 s** | 1.434–1.831 s | Window/context initialization accounts for 1.497 s median |
| Archive directory loading/indexing | 126 | **0.885 s** | 0.794–1.025 s | 42 archives scanned on three filesystem startups |
| Player spawn | 1 | **0.853 s** | 0.842–1.336 s | Most of the interval surrounds player TIKI model/animation loading |

The broader `FS_Startup` scope totals 1.622 s, but 0.667 s median is Windows console output within it. Subtracting that overlap separately in each run gives **0.961 s median** for the remaining filesystem work, mostly the archive indexing above.

### Console-background textures

`CL_InitRenderer` registers `qioconsole` at `code/client/cl_renderer.cpp:111`. Its material in `dim_conback.pk3` uses three 2048×2048 PNG layers: `conbackbase`, `conbackbase2`, and `conbacklayer1`. Material paths request `.tga`; image fallback resolves the PNG files. They total 48 MiB of RGBA pixels before mipmaps for each initialization, and each is loaded four times.

| Backdrop operation, summed over all 12 loads | Median |
|---|---:|
| PNG decode, RGBA conversion/copy, decoder cleanup | **3.554 s** |
| Texture upload path, including `gluBuild2DMipmaps` | **2.213 s** |
| Extension lookup plus file read/decompression | **0.368 s** |
| Combined read + decode + upload, aggregated per run | **6.105 s** |

The combined median is calculated per run; medians of the components do not have to sum to it. Upload timing is CPU-side wall time around the API path, not a GPU timestamp measurement. Implementation: `code/imageLib/img_devil.cpp:369`, `code/materialSystem/mat_textures.cpp:196`, `code/renderer/backEndGL/gl_main.cpp:3422`.

### Duplicate map launch and renderer initialization

`WinMain` first copies `lpCmdLine` into `commandLine` (`code/sys/sys_win32.cpp:850`), then appends the same `__argv` arguments again (`:865`). `Com_ParseCommandLine` and `Com_AddStartupCommands` queue both non-`set` commands. This also happens with an ordinary `qio.exe +devmap 20kdm2`; the profiler's readiness command is not its cause.

Every measured run has two `SV_SpawnServer` calls, three filesystem startups, and four renderer initializations. The **second server startup takes 2.529 s median** (2.512–2.653 s). It repeats renderer, filesystem, and game initialization. This time overlaps the costs above; fixing it has not yet been benchmarked.

### Native console output

`Com_Printf` calls `Sys_Print`, which reaches `Conbuf_AppendText` (`code/sys/sys_win32_con.cpp:763`). Each call synchronously updates selection, scrolling, caret, and text via `SendMessage`.

Even with developer logging disabled, 559 calls consume 2.875 s median. In-game console handling totals 4 ms median and buffered logfile writes total 1 ms; native console handling accounts for almost all measured logging cost. Batching or deferring native console updates is therefore a stronger candidate than changing logfile buffering.

## Smaller costs and the restored PK3 files

- The three restored archives consume **0.413 s median total across all three scans**. That is included in the 0.885 s archive total. Their size does not mean their entire contents are expanded at startup: `FS_LoadZipFile` indexes archive entries.
- BSP file read is 13 ms median. BSP load including surface/material registration is 0.899 s; the surface/material stage accounts for 0.845 s of that.
- Material script scanning totals 0.101 s across four scans; loading-screen redraws total 0.202 s across 35 updates.
- Game initialization totals 0.599 s across two calls, including 0.317 s in physics-map loading.
- Client spawn takes 0.853 s median. Console-log timestamps bracket 0.761/1.248/0.771 s around player TIKI loading; only 2–3 ms remain after the successful parse log before spawn completes. The path is `g_client.cpp:202` -> `Player.cpp:400` -> `ModelEntity.cpp:224` -> TIKI registration. Animation parsing eagerly loads animation files (`code/tiki/tiki_api.cpp:656`, `:448`). This is strong evidence for model/animation loading as the main spawn cost, but its parser-versus-file-read-versus-animation-decode split is not separately measured.

## Recommended optimization order

1. Correct Windows argument construction so the map command runs once, then remeasure.
2. Reduce renderer/context teardown and reinitialization, and preserve reusable image data where valid. The console backdrop is the largest repeated asset cost.
3. Reduce/preprocess the backdrop assets or avoid generating unnecessary mipmaps for the console UI, after checking visual requirements.
4. Batch native console updates during loading. Developer logging being off is insufficient by itself.
5. Revisit archive indexing and map-material loading after the repeated initialization and console costs are reduced.

These are candidates based on measurement and code inspection, not tested speedup claims. No performance behavior fixes were applied during profiling.

## Reproduce

From the repository root, with desktop graphics access:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-vs2008.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/profile-startup.ps1 -RunCount 3 -Label normal -Developer 0 -Logfile 1
python scripts/analyze-startup.py build/profiles/<printed-session-directory> --chrome
```

The harness uses separate output home directories and preserves the original config. This engine still reads its input config from `game/baseqio`; `fs_homepath` is not an input search path here. `QIO_STARTUP_PROFILE` enables instrumentation only when set to an output file. Normal launches without it do not write traces. Use `-NoTrace` for a process-lifetime comparison, or `-Developer 1 -Logfile 2` for the earlier diagnostic settings.

Earlier diagnostic batches:

- Coarse instrumentation, developer logging: first-frame median 15.871 s (15.281–19.083 s), [`baseline-traced`](../build/profiles/20261219-222311-408-baseline-traced-d202302b/).
- Finer instrumentation, developer logging: first-frame median 13.658 s (13.614–13.925 s), [`detailed`](../build/profiles/20261219-222857-119-detailed-f24c657d/).
- Tracing disabled, developer logging: total process lifetime 15.310–20.265 s, [`baseline-untraced`](../build/profiles/20261219-222436-431-baseline-untraced-3c5a5a94/). There is no first-frame timestamp in this batch.

Run-to-run variability and cache/background conditions prevent a precise tracing-overhead estimate or a causal comparison of those batch medians. Traces include instrumentation overhead, and the millisecond clock quantizes short operations. Inferred self-time subtracts contained instrumented scopes; it is not sampled CPU time. The large repeated texture and native-console costs are consistent across the measured batches.
