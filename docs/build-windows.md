# Building and running on Windows

The maintained project files target Visual C++ 2008 (x86). Install Visual C++
2008 and its Windows SDK, then run this from the repository root:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-vs2008.ps1
```

Close Qio before building: Windows locks the executable and loaded DLLs.
The script builds the 23-project Release runtime (including all seven renderer
backends and Bullet physics) using the Visual Studio 2008 project files and
writes `game/qio.exe` and the modules in `game/system`. Its generated solution
and build log are under `build/vs2008`. Use `-Vs2008Root` for a custom Visual
Studio installation or `-Configuration Debug` for a debug build.

Only the optional MFC Radiant editor (`editor`) and legacy ODE physics module
(`gphysics_ode`) are excluded by `scripts/build-vs2008.ps1`. None of the
DirectX or Vulkan backends require the legacy June 2010 DirectX SDK or an
external Vulkan SDK: DirectX 9/10/11 compile against the Windows SDK v7.1
headers and `D3DCompiler_47.dll` at runtime, and Vulkan loads `vulkan-1.dll`
dynamically via `code/renderer/backEndVulkan/vk_loader.cpp`.

## Renderer backends (`r_backEnd`)

All non-GL graphics backends share the DRY backend core in
`code/renderer/backEndShared/` (`rbUniformData`, `rbSharedState`,
`rbStageEvaluator`, `rbProceduralMesh`, `rbImageUtils`, `rbD3DCompiler`).
Select a backend at launch with `+set r_backEnd <alias>`:

| Backend module | `r_backEnd` aliases | Shaders | Notes |
| --- | --- | --- | --- |
| `backendGL` | `GL`, `OpenGL` | `game/baseqio/glsl/` | OpenGL + GLSL backend (default) |
| `backendDX9` | `DX9`, `D3D9` | `game/baseqio/hlsl/unified/` (SM 3.0) | Zero `D3DX9` dependency |
| `backendDX10` | `DX10`, `D3D10` | `game/baseqio/hlsl/unified/` (SM 4.0) | Zero `D3DX10` / Effects dependency |
| `backendDX11` | `DX11`, `D3D11` | `game/baseqio/hlsl/unified/` (SM 5.0 / 4.0) | Feature Level 11.0 with 10.x fallback |
| `backendVulkan` | `Vulkan`, `Vulcan`, `VK` | `game/baseqio/spirv/*.spv` (SPIR-V 1.0) | Regenerate `.spv` via `python scripts/generate_vulkan_spirv.py` |
| `backendMetal` | `Metal`, `MTL` | `game/baseqio/metal/*.metal` (Apple MSL) | Native `MTLDevice` on macOS (`mtl_device_apple.mm`); MSL-validating D3D11 RHI bridge on Windows (`mtl_device_win32.cpp`) |
| `backendNULL` | `NULL`, `None` | None | Headless no-op renderer backend |

Launch a bundled arena map on any backend (for example `GL`, `DX10`, `DX11`,
`Vulkan` / `Vulcan`, or `Metal`):

```powershell
Push-Location game
try {
    .\qio.exe +set r_fullscreen 0 +set r_backEnd DX11 +set com_hunkMegs 256 +set logfile 2 +devmap 20kdm2
} finally {
    Pop-Location
}
```

Use the `screenshot [name]` console command on any graphics backend to write a
24-bit `.tga` capture to `baseqio/screenshots/`. Run the automated cross-backend
unit, shader, DLL, and live rendering regression suite with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-renderer-backends.ps1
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

`game/run_with_*_data.bat` mount another game's data for one session via
`+set fs_externalPath` / `+set fs_externalDir` (without mutating
`game/system/gameDirs.cfg` or creating lock files). `run_with_moh_data.bat` and
`run_with_fakk2_data.bat` set `QIO_ONLY_EXTERNAL=1` (`+set fs_onlyExternalData 1`)
so only MoHAA or FAKK2 assets are mounted (skipping `baseqio` archives and game
assets while keeping Qio's built-in GPU shaders and fallback console font). All
launchers share `run_with_external_data.bat`.

| Launcher | Data folder | Example |
| --- | --- | --- |
| `run_with_q3_data.bat` | `W:/GAMES/Q3/Quake III Arena (Complete)/baseq3` | `+devmap q3dm6` |
| `run_with_ef_data.bat` | `W:/GAMES/Star Trek Elite Force/BaseEF` | `+devmap 20kdm2 +mdrTest` |
| `run_with_rtcw_data.bat` | `W:/GAMES/RTCW/Main` | `+devmap mp_beach +mdsTest` |
| `run_with_fakk2_data.bat` | `W:/GAMES/Heavy Metal - FAKK2/fakk` | `+tanTest` |
| `run_with_moh_data.bat` | `W:/GAMES/MOHAA/main` (extract `MOHAA.rar` first) | `+devmap dm/mohdm1` |
| `run_with_cod1_data.bat` | `W:/GAMES/Call of Duty/Call of Duty/Main` | `+spdevmap training` |
| `run_with_cod2_data.bat` | `W:/GAMES/Call of Duty 2/main` | `+spdevmap newvillers` |

Star Trek: Voyager - Elite Force `.mdr` (`RDM5` v2, both compressed `ofsFrames < 0`
and raw uncompressed `ofsFrames >= 0`) models load natively as weighted skeletal
meshes and animations (including companion `*_default.skin` material resolution
and `$player` 3-part fallback for `lower.mdr`/`upper.mdr`); verify with `mdrTest [filter]`.
Return to Castle Wolfenstein `.mds` (`MDSW` v4) models preserve full bone/tag
hierarchies (`tag_head`, `wolfAnim.cfg` animations, and `*_default.skin` material
resolution); verify with `mdsTest [filter]`. Heavy Metal: F.A.K.K. 2 `.tan` (v2)
keyframed models decode per-frame `scale` + `offset` vertices, 16-bit spherical
normals, surface materials, per-frame tags, and static frame-0 collision meshes;
verify with `tanTest [filter]`.

The `gui` module (`system/guix86.dll`) shares one widget/menu runtime across two
declarative menu parsers: Ritual Entertainment `.urc` menus (`ui/*.urc` +
`fonts/*.RitualFont` + `ui/bind.scr` + `global/localization.txt` for MoHAA and
FAKK2) and idTech3 / Call of Duty `.menu` scripts (`ui/menus.txt`, `ui/ingame.txt`,
`ui/*.menu`, `#include`/`#define` headers, StringEd `localizedstrings/*.str`,
`fonts/fontImage_*.dat`, and CoD2 binary `fonts/*` for RTCW, CoD1, and CoD2).

Call of Duty 2 archives use the `.iwd` extension, which the filesystem mounts
like `.pk3`. CoD2 `.d3dbsp` (`IBSP` v4) maps load with world geometry, binary
`materials/*` technique resolution, `.iwi` 2D and 6-face cubemap skybox textures,
composited `1024x1024` lightmaps + sun shadowmaps, spatially batched `misc_model`
`xmodel/*` static props, and single-pass `O(V + I)` Bullet world collision.

Call of Duty and Call of Duty 2 models (`xmodel/<name>`, LOD 0, bind pose) load
as skeletal models, e.g. `spawnStatic xmodel/airborne`, with both CoD1 `.dds`
and CoD2 `.iwi` (`IWi` v5 DXT1/DXT3/DXT5/RGBA/RGB/LA) textures decoded natively. The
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
