# Nintendo 3DS Port — Status Handoff

Last updated: 2026-12-04

This document is the handoff for the paused Nintendo 3DS / Azahar port. The port is **not complete**. The menu renders correctly, but the 3D race world is still missing.

> The repository has no `.git` metadata on this machine (`git status` reports “not a git repository”). All changes described here exist only as files on disk.

---

## 1. Current result

### Working

- Boots on Azahar without the previous CPU fault.
- Boot status screens and audio startup complete.
- Main menu is fully readable on the real 3DS framebuffer:
  - `B.N.T.R.`
  - `OBJECT KART RACING`
  - `FREE BATTLE`
  - `QUICK RACE < 8 >`
  - `SETTINGS`
  - `EXIT`
  - footer hints and engine/platform line.
- HUD renders correctly during a race.
- Race simulation starts (`bntr.track.sunset_loop`, 8 racers, 3 laps).
- 47 draw calls / 6702 triangles are submitted for the race.

### Still broken

- **The 3D race world is invisible.** The screen is only the sky-blue clear color plus HUD.
- At one point a single far-away pixel/vertex appeared (`race_depth.png`), so rasterization is happening but the world geometry is effectively off-screen or mis-transformed.
- 3D sprite/billboard texture orientation (V axis) is **not verified**.
- No physical 3DS hardware test. Azahar only.

### Verified visual evidence

The reliable check is a raw dump of the emulated 3DS top framebuffer, not Azahar’s video recording.

- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/menu_clean.png` — menu, readable.
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/cellfix.png` — menu after text cell/scale fix.
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/race_view.png` — race before matrix experiments, HUD only.
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/race_depth.png` — race with depth remap, HUD plus a tiny world pixel.
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/race_nodepth.png` — last build state, HUD only.

**Do not trust Azahar `-d/--dump-video` for visual diagnosis.** The dump is 400×480 with both screens and was being cropped/scaled incorrectly, which made the output look far more broken than the actual framebuffer. The direct `gfxGetFramebuffer(GFX_TOP, GFX_LEFT, ...)` dump is the source of truth.

---

## 2. Code changes already made

### `Platforms/Nintendo3DS/main_3ds.cpp`

- `GameApp` is heap-allocated with `std::unique_ptr`; it is ~60 KB and previously overflowed the 3DS main stack.
- Staged boot screen retained (`LOADING CONTENT`, `STARTING AUDIO`, first-frame marker).
- **Temporary debug line currently present:**

```cpp
game->startRaceForTest(); // DEBUG: boot straight into a race
```

Remove this when normal menu boot is desired.

### `Platforms/Nintendo3DS/Citro3DRenderer.cpp`

#### Render target

Created as **240 × 400**, which is correct for Citro3D display targets (the 3DS LCD is rotated in memory):

```cpp
target_ = C3D_RenderTargetCreate(height_, width_, GPU_RB_RGBA8,
                                 GPU_RB_DEPTH24_STENCIL8);
C3D_RenderTargetSetOutput(target_, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
```

The C3D framebuffer is reported as `240x400`; the renderer’s logical size remains `400x240`.

#### Screen rotation (tilt)

`setCamera()` post-multiplies the projection with a 90° clip-space rotation:

```cpp
Mat4 tilt;
tilt.m[0] = 0.0f;
tilt.m[1] = -1.0f;
tilt.m[4] = 1.0f;
tilt.m[5] = 0.0f;
viewProj_ = view_ * projection_ * tilt;
```

`drawUIQuad()` applies the same rotation to UI clip coordinates. This fixed the “vertical strips” corruption for the menu.

**Depth remap is currently NOT applied.** An experimental remap to PICA’s `[-1,0]` depth range was removed in the last build. That experiment is described in section 4.

#### Matrix upload

`toC3D()` was changed from a transpose to a direct copy:

```cpp
C3D_Mtx toC3D(const Mat4& matrix)
{
    // Both Mat4 and C3D_Mtx use row-vector convention (translation in row 3).
    C3D_Mtx result;
    for (int i = 0; i < 16; ++i) result.m[i] = matrix.m[i];
    return result;
}
```

Both conventions are row-vector, so direct copy is the intended fix. The world is still not visible with this version, so the mesh transform path remains unresolved.

#### Texture upload

`createTexture()` now:

1. Pads images to power-of-two.
2. Converts RGBA texels to PICA RGBA8 byte order **A,B,G,R**.
3. Applies the exact tex3ds 8×8 “foursome” permutation via `swizzleLut()`.
4. Writes tile rows in linear order and uploads with `C3D_TexUpload`.

The swizzle was validated byte-for-byte against tex3ds output for a 16×16 RGBA8888 image:

- `Build3DS/test16.png`
- `Build3DS/test16.bin`
- Result: exact match (`match True`), including tile order.

`C3D_TexUpload` is a raw copy into GPU memory (`C3D_TexLoadImage`), so the pre-tiled data is correct.

#### Mesh path

- Mesh shader uniforms are valid:
  - `mvp=0 model=4 light=8 tint=9 uv=10 params=11`
- `MeshGPUVertex` layout: position(3), normal(3), color(4), UV(2).
- `BufInfo_Add(..., 4, 0x3210)` matches that layout.
- Mesh draws are submitted; the world still does not appear.

### `Engine/UI/UiRenderer.cpp`

The bitmap font path needed several fixes for PICA:

- The font atlas is stored **bottom-up** (rows swapped in `init`) before texture creation.
- `drawUIQuad()` uses normal (non-flipped) V with that bottom-up atlas.
- Glyph row is currently shifted:

```cpp
const int cellRow = (glyph / kColumns + 1) % kRows;
```

- Glyph quads now cover the full padded cell rather than only the advance width:

```cpp
const f32 cellW = std::max(1.0f, std::round(static_cast<f32>(kCellWidth) * scale));
const f32 cellH = std::max(1.0f, std::round(static_cast<f32>(kCellHeight) * scale));
```

- 3DS minimum text scale raised to `1.0` (`legibleScale`).

These changes are what made the menu readable. The `+1` row shift is empirical and should be re-examined once 3D is fixed; it may point at an unresolved texture-coordinate convention.

**Important:** content textures are not row-flipped. Only the UI font atlas is stored bottom-up. Billboard/sprite V orientation is still unverified.

### Other retained fixes

- Boot screen and deferred audio start are retained.
- `GameApp` heap allocation retained.
- Audio opens when `sdmc:/3ds/dspfirm.cdc` exists; otherwise the game runs silently.
- `README.md`, `ARCHITECTURE.md`, `TASKS.md` were updated earlier for Citro3D/3DS status.

---

## 3. Temporary debug code still in the tree

Remove these before considering the port shippable:

1. **Auto-start race** in `Platforms/Nintendo3DS/main_3ds.cpp`:
   ```cpp
   game->startRaceForTest(); // DEBUG: boot straight into a race
   ```

2. **Framebuffer dumps** in `Citro3DRenderer::endFrame()`:
   - Writes `sdmc:/top_10.raw` and `sdmc:/top_60.raw`.
   - Logs draw counts.

3. **Diagnostic logs** in `Citro3DRenderer::init()`:
   - Render target / framebuffer dimensions.
   - Mesh uniform locations.

4. **Raw dump processing artifacts** under
   `Build3DS/azahar-test/azahar-windows-msvc-2127.1/`:
   - `user/sdmc/top_*.raw`
   - `user/sdmc/font.rgba`
   - `top*.png`, `font_src*.png`, `race_*.png`, `cellfix.png`, `menu_clean.png`, `flip*.png`, `rowshift.png`, `atlas_*.png`

5. **Validation artifacts**:
   - `Build3DS/test16.png`
   - `Build3DS/test16.bin`

6. **Portable Azahar test copy**:
   - `Build3DS/azahar-test/` (~186 MB)

7. **Video inspection server**:
   - `Build3DS/video-check/` (~626 KB; `serve.py`, `index.html`, `boot.webm`, `frame.png`)

Disk state at pause (D:): **683 GB total, 606 GB used, 78 GB free (89%)**. No disk overflow occurred. Cleaning the items above frees roughly 190 MB without touching the build output.

---

## 4. Race-world investigation so far

The race path submits geometry but none of it appears. Experiments and outcomes:

| Matrix upload | Depth remap | Result |
|---|---|---|
| Transposed | No | No world (early builds) |
| Transposed | Yes | No world |
| Direct copy | Yes | HUD + one tiny world pixel |
| Direct copy | No | HUD only (last build) |

Findings:

- HUD/UI uses clip-space directly and is unaffected by mesh matrices.
- Mesh uniforms are found (not `-1`), so uniforms are not silently ignored.
- 47 draws and 6702 triangles are submitted in the race.
- The projection maps near/far to OpenGL `[-1,1]`; PICA expects `[-1,0]`. The remap used was:
  ```cpp
  Mat4 depth;
  depth.m[10] = 0.5f;
  depth.m[14] = -0.5f;
  depth.m[15] = 1.0f;
  viewProj_ = view_ * projection_ * depth * tilt;
  ```
- With `C3D_DepthTest(true, GPU_LESS, ...)` and depth cleared to `0`, OpenGL-style positive depth fragments fail the test entirely. This is why the depth convention matters.
- The mesh shader itself is valid and its uniforms resolve correctly.

### Most likely next experiment

Do not keep layering ad-hoc matrices. Replace the mesh MVP with a **Citro3D-native projection**, or prove the convention with a minimal known-good mesh:

1. Build a temporary colored triangle/quad at known camera-space coordinates.
2. Render it with a C3D `Mtx_PerspTilt` (or a hand-built PICA projection) and confirm it appears.
3. Only then reconnect `GameApp`’s camera matrices.
4. Re-test depth: PICA range, clear depth, `GPU_LESS`.
5. Then verify billboard textures and V orientation.

This isolates projection/depth from the game camera before chasing content.

---

## 5. Build and test commands

Build:

```bash
cd /d/project_source/ObjectKart
TMP='D:/project_source/ObjectKart/Build3DS/tmp' \
TMPDIR='D:/project_source/ObjectKart/Build3DS/tmp' \
cmake --build Build3DS -j 4
```

Artifact:

```text
Build3DS/Platforms/Nintendo3DS/ObjectKart3DS.3dsx
```

Run in Azahar:

```bash
cd Build3DS/azahar-test/azahar-windows-msvc-2127.1
./azahar.exe -w \
  "D:/project_source/ObjectKart/Build3DS/Platforms/Nintendo3DS/ObjectKart3DS.3dsx"
```

Raw framebuffer dump (currently automatic at frames 10 and 60):

```text
user/sdmc/top_10.raw
user/sdmc/top_60.raw
```

Format: 240×400, 3 bytes/pixel, BGR8. Rotate 90° counter-clockwise and swap B/R to view upright.

---

## 6. Suggested resume order

1. Remove the temporary auto-start race and raw dumps only after fixing the world, or keep them behind a single `#ifdef OK_3DS_DEBUG` block.
2. Resolve mesh projection/depth with a minimal known-good geometry test.
3. Verify track/kart meshes visible and upright.
4. Verify billboard/sprite textures (V orientation, alpha).
5. Verify driving input, item use, pause, results.
6. Test on physical hardware if available.
7. Clean `Build3DS/azahar-test`, `Build3DS/video-check`, and raw/PNG dumps.
8. Update `README.md`, `ARCHITECTURE.md`, and `TASKS.md` with final status.

---

## 7. Short summary

The 3DS port now boots, runs the game, and renders a **correct, readable menu** in the actual emulated framebuffer. Texture tiling/ABGR, screen rotation, font atlas orientation, UI cell sizing, and heap allocation are fixed. The remaining blocker is the **3D world transform/depth path**: geometry is submitted but not visible. The port is paused here.
