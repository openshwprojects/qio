# Startup optimization results

Each optimization below is committed separately, including the rebuilt runtime files it changes. The opt-in profiler and Windows build helper were committed first as the baseline.

Measurements use `scripts/profile-startup.ps1`, `developer 0`, `logfile 1`, windowed OpenGL at 1024x768, and 20kdm2. Times stop after the first active rendered frame. Filesystem caches are not cleared. System load varies, so isolated single-run times are validation observations, not controlled speedup estimates.

| Step | First active frame | Server starts | Renderer initializations | Validation |
|---|---:|---:|---:|---|
| Original profile, 3 runs | 15.372 s median | 2 | 4 | All runs exited successfully |
| Build Windows arguments once | 20.977 s, 1 run | 1 | 3 | One map command and one readiness marker; successful exit |

## 1. Windows argument construction

Removed the redundant copy of `lpCmdLine` before reconstructing the command line from `__argv`. This preserves quoted multiword arguments while preventing every startup command from being queued twice.

Validation: runtime build succeeded (18 projects, zero failures). The quoted `activeAction` command executed correctly, exactly one server startup occurred, and the game reached its first active frame and exited normally. This run was slower overall than the earlier baseline despite doing less initialization, so no speedup is inferred from its elapsed time alone.

Trace: `build/profiles/20261219-224207-484-fix01-arguments-d012de15`.
