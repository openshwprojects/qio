# Startup optimization results

Each optimization below is committed separately, including the rebuilt runtime files it changes. The opt-in profiler and Windows build helper were committed first as the baseline.

Measurements use `scripts/profile-startup.ps1`, `developer 0`, `logfile 1`, windowed OpenGL at 1024x768, and 20kdm2. Times stop after the first active rendered frame. Filesystem caches are not cleared. System load varies, so isolated single-run times are validation observations, not controlled speedup estimates.

| Step | First active frame | Server starts | Renderer initializations | Validation |
|---|---:|---:|---:|---|
| Original profile, 3 runs | 15.372 s median | 2 | 4 | All runs exited successfully |
| Build Windows arguments once | 20.977 s, 1 run | 1 | 3 | One map command and one readiness marker; successful exit |
| Batch native console updates | 56.860 s, 1 run | 1 | 3 | Successful exit; native console work fell to 0.436 s despite unrelated startup stalls |

## 1. Windows argument construction

Removed the redundant copy of `lpCmdLine` before reconstructing the command line from `__argv`. This preserves quoted multiword arguments while preventing every startup command from being queued twice.

Validation: runtime build succeeded (18 projects, zero failures). The quoted `activeAction` command executed correctly, exactly one server startup occurred, and the game reached its first active frame and exited normally. This run was slower overall than the earlier baseline despite doing less initialization, so no speedup is inferred from its elapsed time alone.

Trace: `build/profiles/20261219-224207-484-fix01-arguments-d012de15`.

## 2. Native console batching

Coalesce edit-control updates into bounded 32 KiB batches at 50 ms intervals. A timer delivers sparse output; append-side deadlines work during startup sections without message pumping. Copy, show, activation, shutdown and fatal errors flush pending output. Clear resets both queued text and scrollback accounting. Hidden/minimized consoles avoid periodic repaint work, while capacity flushes keep memory bounded.

Validation: Release runtime build passed. `scripts/tests/test-console-batching.ps1` passed against production functions and a real hidden Win32 edit control, covering sparse/burst output, order, capacity, Clear, visibility transitions, clock wrap and timer failure. Live startup reached the active frame and exited normally. Native console time was 0.436 s (Console.Win32 self time plus Console.Flush), compared with 3.868 s in the preceding run. These figures account for nested flushes without double counting. Overall startup time was dominated by unrelated graphics/asset stalls, so it is not used as a controlled comparison.

Trace: `build/profiles/20261219-224641-020-fix02-console-82f08cd4`.
