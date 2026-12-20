# Building and running on Windows

The maintained project files target Visual C++ 2008 (x86). Install Visual C++
2008 and its Windows SDK, then run this from the repository root:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-vs2008.ps1
```

Close Qio before building: Windows locks the executable and loaded DLLs.
The script builds the Release OpenGL/Bullet runtime using the original project
files and writes `game/qio.exe` and the modules in `game/system`. Its generated
solution and build log are under `build/vs2008`. Use `-Vs2008Root` for a custom
Visual Studio installation or `-Configuration Debug` for a debug build.

The original full solution also includes the editor, DirectX 9/10 backends,
and ODE module. These require additional legacy dependencies (MFC, the DirectX
SDK, and ODE libraries) and are excluded by the runtime build script.

Launch a bundled arena map:

```powershell
Push-Location game
try {
    .\qio.exe +set r_fullscreen 0 +set r_backEnd GL +set com_hunkMegs 256 +set logfile 2 +devmap 20kdm2
} finally {
    Pop-Location
}
```

Startup diagnostics are written to `game/baseqio/qconsole.log`.

## Headless dedicated server (no windows)

`+set dedicated 1` (LAN) and `+set dedicated 2` (internet, sends master
heartbeats) both run without a renderer, input or game window. The log console
window is created hidden and shown once `viewlog` is known; it defaults to 1, so
an interactive dedicated server still shows its console. Add `+set viewlog 0`
for no window at all, for example in automated tests. A fatal error in that mode
exits with code 3 instead of waiting on an invisible error window, and the error
text is written to the opt-in startup trace.

Commands after `+devmap` run once the map has loaded:

```powershell
Push-Location game
try {
    .\qio.exe +set dedicated 1 +set viewlog 0 +set logfile 1 +devmap 20kdm2 +echo ready +quit
} finally {
    Pop-Location
}
```

`scripts/profile-startup.ps1 -Dedicated` profiles server-side loading this way
(collision, physics, entity spawning and game logic). Its endpoint is the
`server_ready` trace marker at the end of `SV_SpawnServer`; renderer, texture and
player-spawn costs are not part of a dedicated load and still need a windowed run.

## External game data

`game/run_with_*_data.bat` mount another game's data for one session through
`game/system/gameDirs.cfg` and restore that file on exit; extra arguments go to
QIO and QIO's own assets keep priority. All share `run_with_external_data.bat`.

| Launcher | Data folder | Example |
| --- | --- | --- |
| `run_with_q3_data.bat` | `W:/GAMES/Q3/Quake III Arena (Complete)/baseq3` | `+devmap q3dm6` |
| `run_with_moh_data.bat` | `W:/GAMES/MOHAA/main` (extract `MOHAA.rar` first) | `+devmap dm/mohdm1` |
| `run_with_cod1_data.bat` | `W:/GAMES/Call of Duty/Call of Duty/Main` | `+devmap mp/mp_carentan` |
| `run_with_cod2_data.bat` | `W:/GAMES/Call of Duty 2/main` | assets only |

Call of Duty 2 archives use the `.iwd` extension, which the filesystem mounts
like `.pk3`. Its `.d3dbsp` maps are not supported by the map loader.

Call of Duty and Call of Duty 2 models (`xmodel/<name>`, LOD 0, bind pose) load
as skeletal models, e.g. `spawnStatic xmodel/airborne`. CoD1 skins are `.dds`
and display textured; CoD2 `.iwi` textures are not supported yet. The
`xmodelTest [filter]` console command loads every matching model and prints
failures and totals; it also works on a windowless dedicated server.

Validated on 2026-12-19: the Release runtime build completed with 18 projects
succeeded, zero failed, and four optional projects skipped. The rebuilt game
initialized OpenGL on an NVIDIA GeForce GTX 1060, loaded `20kdm2`, and logged
`QioPlayer entered the game`; the desktop window remained responsive. The
launch used `+set fs_homepath W:/GIT/qio/build/runtime-home`, placing its log at
`build/runtime-home/baseqio/qconsole.log`. Missing texture and animation warnings
remain. Visual inspection was unavailable because the desktop inspection tool
timed out. A sandboxed launch failed to find a video device; the desktop launch
succeeded.

# Restored PK3 assets

Commit `054c5d1e` removed three Git LFS pointers whose objects are no longer
available from the GitHub LFS endpoint. The original archives are available
from [Qio's SourceForge SVN repository](https://svn.code.sf.net/p/qio/code/trunk/game/baseqio/).
They were restored to `game/baseqio`; all three SHA-256 hashes match the deleted
pointers, and every ZIP entry passed its CRC check.

| Archive | Bytes | SHA-256 |
| --- | ---: | --- |
| `dd001.pk3` | 323586442 | `32a88369c9120eca878b2679988ffe293d4f4cf8468655b3211ea9befc2a711c` |
| `dim_textures_1.pk3` | 199162107 | `27fff85400d3ae6f7796982986ef95081aed32011cafb5b1cd1c2c36048f68a8` |
| `tc_textures.pk3` | 286587236 | `80dd4a4e42aea8dfdec81bf8f700a5d7f834a712bb15a2b3e32ea11ce69f5285` |
