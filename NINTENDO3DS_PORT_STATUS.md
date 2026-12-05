# Nintendo 3DS Port — Status Handoff

Last updated: 2026-12-05

This document is the handoff for the Nintendo 3DS / Azahar port. The port is
**playable in Azahar**: it boots, renders the menu and the full 3D race world,
accepts input, and loads audio. Physical 3DS hardware is still untested.

> Changes are tracked in git (GitHub: TonkonDev/ObjectKart). The work
> described here exists as committed source on the working branch.

---

## 1. Current result

### Working

- Boots on Azahar without the previous CPU fault.
- Boot status screens and audio startup complete.
- Main menu renders correctly on the real 3DS framebuffer:
  - `B.F.A.T.R.`
  - `OBJECT KART RACING`
  - `FREE BATTLE`
  - `QUICK RACE < 8 >`
  - `SETTINGS`
  - `EXIT`
  - device-aware footer hints and engine/platform line.
- **The full 3D race world now renders**: blue sky, road, grass, barriers,
  karts, item boxes and HUD. The previous "HUD-only" / striped-display symptom
  is resolved (see section 2).
- Race simulation runs (`bfatr.track.sunset_loop`, 8 racers, 3 laps).
- 47 draw calls / 6702 triangles are submitted for the race.
- 3DS input works end-to-end **and has been confirmed working by the user**:
  - A accelerates on track and confirms in menus.
  - B brakes and backs out of menus.
  - R/ZR drift, L/ZL item, Y look behind, Start pause, Select restart,
    X debug overlay.
  - Menu and HUD hints show A/B/X/Y-style glyphs instead of keyboard text.
- Audio loads and plays when `sdmc:/3ds/dspfirm.cdc` exists; otherwise the game
  runs silently. Startup is staggered across frames so the menu stays responsive.

### Still outstanding

- **First-seconds FPS is improved but not perfect.** Load-time resampling was
  removed (see section 4), cutting the worst audio-load stalls from roughly
  870–1100 ms to 400–500 ms per early frame. The remaining cost is `SDL_LoadWAV`
  reading the large engine/tyre WAVs. A single-read loader experiment did not
  help and was reverted.
- **In-game FPS during a race is still low on 3DS** even after audio loading is
  gated (race cannot start until `audioLoaded_`). The Ogg music decode is now
  skipped on 3DS, per-object frustum culling is disabled to save ARM9 cycles,
  and `tan(fovY/2)` is cached in `Camera`. Remaining suspect: 8-racer simulation
  plus the 6702-triangle depth-sorted 3D pass on the ARM9. No profiler available;
  profile via opponent-count reduction if needed.
- 3D sprite/billboard texture orientation (V axis) is **not verified**.
- Character billboards were depth-occluded on 3DS (only the eyes showed); fixed
  by raising `mountOffset.y` from 0.0 to 0.1 so sprites clear the kart mesh.
- Debug artifacts remain in the tree (see section 5).
- No physical 3DS hardware test. Azahar only.

### Verified visual evidence

The reliable check is a raw dump of the emulated 3DS top framebuffer, not
Azahar's video recording.

- `Build3DS/analysis/menu_dump.png` — menu after the input/glyph fix, generated
  from a raw dump. Manual input verification is now complete (user-confirmed).
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/menu_clean.png` — menu,
  readable.
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/cellfix.png` — menu after
  text cell/scale fix.
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/race_view.png` — race before
  the matrix/display fixes, HUD only.
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/race_depth.png` — race with
  depth remap, HUD plus a tiny world pixel.
- `Build3DS/azahar-test/azahar-windows-msvc-2127.1/race_nodepth.png` — race
  before the display fix, HUD only.
- Post-fix Azahar desktop captures — clean menu and full race world.

**Do not trust Azahar `-d/--dump-video` for visual diagnosis.** The dump is
400×480 with both screens and was being cropped/scaled incorrectly, which made
the output look far more broken than the actual framebuffer. The direct
`gfxGetFramebuffer(GFX_TOP, GFX_LEFT, ...)` dump is the source of truth. `PrintWindow`
captures of the emulator are also unreliable; use a desktop capture of the main
window instead.

---

## 2. Render fixes (the "weird render" symptom)

The first screenshot showed severe striping/repeated output. A flat clear-color
test still striped, which proved the problem was in the display path rather than
the 3D scene. Two independent classes of bug were involved: display setup and
mesh transform/depth.

### 2.1 Display path

`Platforms/Nintendo3DS/Citro3DRenderer.cpp::init()`:

```cpp
// libctru/SDL may leave the LCD double buffered. Citro3D renders into a
// single framebuffer, so an alternating LCD buffer would show a frame the
// game never wrote.
gfxSetDoubleBuffering(GFX_TOP, false);
gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
```

`C3D_FrameBegin(C3D_FRAME_NONBLOCK)` was replaced with
`C3D_FRAME_SYNCDRAW`, and a failed frame is now skipped instead of silently
appending commands to a buffer that was never begun:

```cpp
if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) {
    frameSkipped_ = true;
    return;
}
frameSkipped_ = false;
```

`frameSkipped_` (in `Citro3DRenderer.h`) makes `endFrame()` clear the pending
vertex lists and return without calling `C3D_FrameEnd()`.

A right-eye output experiment (`C3D_RenderTargetSetOutput(..., GFX_RIGHT, ...)`)
was tried and reverted; it was not the root cause. Only `GFX_LEFT` output remains.

### 2.2 Matrix upload layout

`toC3D()` previously copied `matrix.m[i]` to `result.m[i]` on the assumption
that both matrices used the same row-vector layout. This is wrong: `C3D_FVec`
stores its components in memory as `(w, z, y, x)`, so a raw float copy scrambles
every row. The engine's `Mat4` is row-vector (translation in row 3), while
Citro3D's shaders consume a column-vector matrix (translation in column 3).

Current implementation:

```cpp
C3D_Mtx toC3D(const Mat4& matrix)
{
    // Mat4 is row-vector (translation in row 3) and indexed as m[row * 4 + col].
    // Citro3D's shaders consume a column-vector matrix (translation in column 3),
    // so this transposes. It must also write through the x/y/z/w fields because
    // C3D_FVec stores its components in memory as (w, z, y, x): copying the raw
    // floats scrambles every row, which is why the world never appeared.
    C3D_Mtx result;
    for (int column = 0; column < 4; ++column) {
        result.r[column].x = matrix.m[0 * 4 + column];
        result.r[column].y = matrix.m[1 * 4 + column];
        result.r[column].z = matrix.m[2 * 4 + column];
        result.r[column].w = matrix.m[3 * 4 + column];
    }
    return result;
}
```

### 2.3 Matrix multiplication order

The mesh path used `viewProj_ * model`. With the engine's row-vector convention
the model transform is applied first, so the composite must be `model * viewProj_`.
The old order worked only for identity-model geometry (the track), which is why
the track drew while karts vanished.

```cpp
const Mat4 mvp = model * viewProj_;
C3D_Mtx c3dMvp = toC3D(mvp);
C3D_Mtx c3dModel = toC3D(model);
```

### 2.4 Depth range and test

The engine projection uses the OpenGL `[-w, w]` depth range; PICA200 expects
`[-w, 0]`. Without a remap, everything past the middle of the frustum is
clipped. `setCamera()` now composes:

```cpp
Mat4 depth;
depth.m[10] = 0.5f;
depth.m[14] = -0.5f;

viewProj_ = view_ * projection_ * depth * tilt;
```

PICA stores depth reversed relative to OpenGL, so the mesh pass uses
`GPU_GEQUAL` with the depth cleared to 0 (0 means "infinitely far"; near
geometry stores a larger value and passes):

```cpp
C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
```

The clip-space 90° rotation (`tilt`) is still applied for the 3DS framebuffer
orientation and is unchanged.

### 2.5 Textures and clear colour — verified, not changed

Two experiments were tried and reverted after verification:

- **Texture swizzle.** The existing tex3ds-style 8×8 "foursome" LUT in
  `swizzleLut()` was compared byte-for-byte against `tex3ds -f rgba8888 -z none -r`
  output for a 16×16 RGBA8888 image. It matched exactly (`match True`), including
  tile order. Replacing it with a direct tile-order LUT scrambled the HUD font.
  The shipped LUT is correct.
- **Clear colour.** Raw framebuffer dumps are BGR8, not RGB. An apparent
  orange-instead-of-blue sky was a dump-interpretation error, not an ABGR packing
  error. `toClearColor()` was left unchanged.

`Build3DS/analysis/dump.py` converts dumps correctly (swap B/R, rotate 90° CCW,
upscale 2×):

```python
from PIL import Image
raw = open(sys.argv[1], 'rb').read()
im = Image.frombytes('RGB', (240, 400), raw)
r, g, b = im.split()
im = Image.merge('RGB', (b, g, r))          # buffer is BGR8
im = im.rotate(90, expand=True)            # framebuffer is stored rotated
im = im.resize((im.width * 2, im.height * 2), Image.NEAREST)
im.save(sys.argv[2])
```

---

## 3. Input fixes

### 3.1 Drift / item mapping

`Platforms/PC/SDLPlatform.cpp` had drift and item on the wrong shoulders. They
now match the on-screen glyphs and the usual kart-game layout:

```cpp
// Matches the on-screen glyphs and the usual kart-game layout: the right
// shoulder drifts, the left shoulder fires the item.
held_[static_cast<int>(Action::Drift)] = (held & (KEY_R | KEY_ZR)) != 0;
held_[static_cast<int>(Action::Item)] = (held & (KEY_L | KEY_ZL)) != 0;
```

### 3.2 A confirm / B back edge detection

A confirm did not work in menus while the X debug overlay did. The cause:
confirm/back used `hidKeysDown()`, but SDL's 3DS backend already scans input
while polling events, so by the time the game scanned again no key was "newly
pressed" and `hidKeysDown()` was always empty. Debug worked because it used
`pressed(Action::Debug)`, which derives edges from held-state transitions.

Confirm/back now use the same mechanism:

```cpp
input_.confirmPressed = pressed(Action::Confirm);
input_.backPressed = pressed(Action::Back);
```

where `pressed()` is `held_[index] && !previousHeld_[index]`. This applies to
both the 3DS scan path and the standard SDL keyboard/gamepad path.

### 3.3 Device-aware UI glyph hints

Hardcoded keyboard hints (`ENTER`, `ESC`, `F1`, `R`) were replaced with
`glyphHint(...)` calls throughout `Game/GameApp.cpp`, so 3DS menus show A/B/X/Y
glyphs. Two new glyph entries were added:

- `Engine/Platform/Platform.h`: `InputGlyph::Debug` and `InputGlyph::Restart`.
- `Engine/Platform/Platform.cpp`: labels across keyboard, Xbox, PlayStation,
  Nintendo and Generic mappings in both presets. Keyboard `Debug` → `F1`,
  `Restart` → `R`; Nintendo `Debug`/`Restart` → `X`/`Y` (preset-dependent);
  PlayStation `Debug`/`Restart` → `TRIANGLE`/`SQUARE`.

Affected strings include the main menu footer, racer select, replay skip,
results screen and race HUD, e.g.:

```cpp
std::string("UP / DOWN  -  SELECT      ") + glyphHint(InputGlyph::Confirm) +
    "  -  CONFIRM      " + glyphHint(InputGlyph::Debug) + "  -  OVERLAY"
```

---

## 4. Audio-load optimisation (first-seconds FPS)

Timing instrumentation showed audio loading dominated the first frames:
roughly 870–1100 ms per early frame, of which `SDL_LoadWAV` decoding/resampling
was the largest part.

Retained changes:

- `Platforms/PC/SDLPlatform.cpp` no longer resamples at load time. WAVs decode
  to mono `AUDIO_S16SYS` at the file's own rate:
  ```cpp
  SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq,
                    AUDIO_S16SYS, 1, spec.freq);
  ```
- `Platforms/PC/SDLPlatform.h` adds `SoundBuffer::rateScale`:
  ```cpp
  f32 rateScale = 1.0f;
  ```
- `SDLPlatform.cpp` computes it from the source/device rate ratio:
  ```cpp
  sound.rateScale = spec.freq > 0
      ? static_cast<f32>(spec.freq) / static_cast<f32>(deviceRate)
      : 1.0f;
  ```
- The mixer interpolates at playback time instead:
  ```cpp
  voice.position += static_cast<f64>(voice.pitch * sound->rateScale);
  ```

Result: worst-case load stalls dropped to roughly 400–500 ms. A single-read WAV
loader was also implemented and benchmarked, but it did not improve timings and
was reverted. **The remaining `SDL_LoadWAV` read cost is still a known issue**;
loading remains staggered one sound per frame in `main_3ds.cpp` via
`game->updateAudioLoading()`.

### 4.1 Ogg Vorbis music

Music ships as Ogg Vorbis instead of WAV. `Platforms/PC/OggDecoder.cpp` uses the
vendored public-domain `stb_vorbis.c` (v1.22) to decode `.ogg`/`.oga` into mono
s16 at the file's own rate; `SDLPlatform::loadSound()` branches on extension and
both formats share the `rateScale` and loudness-normalisation path. The race
theme is a real 32 kHz / ~92 s track in
`Content/Packs/BFATR/Music/race_theme.ogg`; menu and results themes are no longer
shipped as empty WAV placeholders.

On 3DS, `GameApp::queueAudioFor3DS()` now adds every `.ogg` in the content tree
to the deferred load queue alongside the recorded SFX, so the decoder does not
run until the menu has been presented. ROMFS therefore carries the Ogg track
and `playMusic("race_theme")` finds it once loading completes. The Ogg decoder
is compiled into both targets through `Platforms/Nintendo3DS/CMakeLists.txt`.

### 4.2 Ogg music on 3DS (disabled)

Decoding the full 92 s / 32 kHz `race_theme.ogg` with `stb_vorbis` in one frame
blocked the 3DS main loop for several seconds and dropped the frame rate to 0.
`GameApp::updateAudioLoading()` now skips `.ogg`/`.oga` entries when built with
`OK_3DS`, so the game stays responsive; music is silent on 3DS. SFX (WAV) still
load one per frame. Re-enabling music needs an incremental/streaming decoder or
an off-main-thread decode. `GameApp::startRace()` is also gated on `audioLoaded_`
so a race cannot begin mid-load.

---

## 5. Temporary debug code still in the tree

Remove or guard these before considering the port shippable:

1. **Framebuffer dumps** in `Citro3DRenderer::endFrame()`:
   - Writes `sdmc:/top_10.raw`, `top_60.raw`, `top_150.raw`, `top_300.raw`.
   - Logs draw counts.
2. **Diagnostic logs** in `Citro3DRenderer::init()`:
   - Render target / framebuffer dimensions.
3. **Analysis artifacts** under `Build3DS/analysis/`:
   - `dump.py`, `capture.ps1`, `seq.ps1`, `menu_dump.png` and other captures.
4. **Older validation artifacts** under
   `Build3DS/azahar-test/azahar-windows-msvc-2127.1/`:
   - `user/sdmc/top_*.raw`, `user/sdmc/font.rgba`,
   - `top*.png`, `font_src*.png`, `race_*.png`, `cellfix.png`, `menu_clean.png`,
     `flip*.png`, `rowshift.png`, `atlas_*.png`.
5. **Old swizzle validation files**:
   - `Build3DS/test16.png`, `Build3DS/test16.bin`.
6. **Portable Azahar test copy**: `Build3DS/azahar-test/` (~186 MB).
7. **Video inspection server**: `Build3DS/video-check/` (~626 KB).

The temporary auto-start race line (`game->startRaceForTest()`) and all temporary
frame-timing diagnostics have already been removed; normal boot returns to the
menu.

---

## 6. Build and test commands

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

Raw framebuffer dumps are automatic at frames 10, 60, 150 and 300:

```text
user/sdmc/top_10.raw
user/sdmc/top_60.raw
user/sdmc/top_150.raw
user/sdmc/top_300.raw
```

Format: 240×400, 3 bytes/pixel, BGR8. Rotate 90° counter-clockwise and swap B/R
to view upright (`Build3DS/analysis/dump.py`).

---

## 7. Suggested resume order

1. Verify billboard/sprite textures (V orientation, alpha).
2. Reduce the remaining `SDL_LoadWAV` read cost for the first seconds of play.
3. Move debug dumps and logs behind a single `#ifdef OK_3DS_DEBUG` block.
4. Clean `Build3DS/azahar-test`, `Build3DS/video-check`, `Build3DS/analysis`
   and raw/PNG dumps.
5. Test on physical hardware if available.

---

## 8. Short summary

The 3DS port now boots, runs the game, renders the **full 3D race world** in the
actual emulated framebuffer, accepts all mapped input (user-confirmed), and
loads audio with reduced startup stalls. The original "weird render" was two
problems: an LCD
double-buffering/frame-sync mismatch producing stripes, and a mesh transform/depth
path that discarded or misplaced world geometry. Both are fixed. Remaining work
is cleanup of debug artifacts, verification of sprite V orientation, further
audio-load optimisation and a physical hardware test.
