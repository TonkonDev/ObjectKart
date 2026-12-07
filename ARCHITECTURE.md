# Architecture

## Goals

* One engine, multiple platforms: gameplay never includes OpenGL, SDL or Citro3D.
* All show-specific data lives in JSON; the executable contains no character,
  kart, track or item definitions.
* Deterministic simulation: fixed 60 Hz physics, independent of render rate.
* Missing or broken assets degrade gracefully (placeholders and warnings) rather
  than aborting startup.

## Layers

```text
Engine/                  platform-neutral library (ObjectKartEngine)
  Core/                  types, logging, file IO, JSON parser
  Math/                  Vec2/3/4, Mat4, wrapping/lerp helpers
  Content/               content types + registry/validator
  Platform/              Platform interface, InputState/Action enums
  Rendering/             Renderer interface, MeshBuilder, Camera
  Gameplay/              track spline, kart physics, race, character sprites
  UI/                    immediate-mode 2D UI renderer
  Resources/             PNG loading
Game/                    game layer: GameApp, KartVisual, TrackVisual
Platforms/PC/            SDL2 platform + OpenGL renderer + entry point
Platforms/Nintendo3DS/   Citro3D renderer, shaders, 3DS entry point + toolchain
Tools/                   content validator, placeholder content generator
Tests/                   self-test binary and suites
```

`ObjectKartEngine` is built from `Engine/**/*.cpp` only. `Game/` only talks to
`Renderer`, `Platform` and engine gameplay types, so the same code runs on PC
and 3DS with a platform-specific renderer and entry point.

## Frame flow

`main_pc.cpp` creates `SDLPlatform` and `GLRenderer`, then runs `GameApp`:

1. `Platform::pollEvents/updateInput` fills `InputState` (held/pressed edges).
2. `GameApp::update` switches on its state (menu, character select, settings,
   race, results) and accumulates real time.
3. `Race::update(dt)` accumulates time and runs `simulateStep` at exactly
   `1/60 s`, up to six catch-up steps per frame.
4. `GameApp::render` draws track, item boxes, projectiles, karts, characters and
   the HUD through `Renderer`, then presents the frame.

## Math and matrices

Matrices are row-vector (`v' = v * M`) with translation in `m[12..14]`. Transform
chains read left to right in application order:

```cpp
scale * rotationX(pitch) * rotationZ(lean) * rotationY(yaw) * translation(position)
```

Backend uploads transpose for column-vector consumers. The PC renderer uses
`glUniformMatrix4fv(..., GL_FALSE, ...)`; `lookAt` builds its basis in the matrix
columns for the same reason. The 3DS renderer's `toC3D()` must also write through
`C3D_FVec`'s `.x/.y/.z/.w` fields, because those fields are stored in memory as
`(w, z, y, x)` — a raw float copy scrambles the matrix. Mesh MVP composition
follows the row-vector order `model * viewProj`, not `viewProj * model`.

The 3DS path additionally remaps the OpenGL `[-w, w]` projection depth into
PICA200's `[-w, 0]` range and uses `GPU_GEQUAL` for meshes, because PICA stores
depth reversed relative to OpenGL. With depth cleared to 0 ("infinitely far"),
near geometry stores larger values and passes the `GEQUAL` test. The UI pass uses
clip-space coordinates directly and is unaffected by the mesh depth path.

## Rendering contract

`Renderer` exposes meshes, textures, 3D draws, camera-facing billboards and a 2D
UI pass. `Vertex` carries position, normal, colour, UV and a reserved `uv2`
lightmap channel; the 3DS backend bakes the same information into vertex
colours. `MeshBuilder` generates procedural geometry (track, karts,
scenery, item boxes, projectiles) into a single vertex/index buffer per logical
object to keep draw calls low.

Characters are billboarded sprites with sixteen view directions and emotion
layers. `CharacterVisual` uploads the atlas from PNG when available, otherwise
`PlaceholderArt` generates one. The steering wheel is painted into the art, so
there is no separate animated wheel layer; a sheet is one body row plus one row
per emotion, and an optional per-cell `frame_scale` keeps directions authored
at different pixel sizes at the same in-world height. A character's `mount` is
a small offset on top of the kart's `character_mount` seat point, so the sprite
pivot lands on the seat. Alpha-blended characters are drawn far-to-near.

The PC renderer writes depth for billboard batches (alpha-tested cutouts) so
sprites are occluded correctly, and renderRace culls karts, characters, item
boxes and projectiles with a radius-aware sphere-vs-frustum test
(`sphereInView`) so nothing pops out at the screen edge.

## Kart physics

`KartController::step` is a fixed-step arcade model:

* velocity is split into forward/lateral components;
* grip pulls lateral speed down, reduced while drifting;
* steering rate is reduced at very low speed and high speed;
* steering is not inverted while reversing (arcade, camera-consistent);
* drift requires a steering direction (> 0.2) and speed > 4 m/s; it locks the
  drift side at entry, cancels without a boost when steering hard the other way,
  caps its charge at 1.5 s and fires the exit boost on release;
* pressing drift on the ground starts a ~0.3 s hop (3.6 m/s up, 24 m/s² gravity)
  with no landing cooldown;
* a light linear drag term lets karts reach their configured `max_speed` instead
  of plateauing early (grass uses a much higher drag multiplier);
* barriers clamp the centreline offset by `barrierHalfWidth - collisionRadius`,
  so the body and wheels no longer sink into walls.

`Race::collideRacers` separates overlapping karts by collision radius and applies
a momentum-like impulse along the contact normal, distributed by kart
`physics.mass`; both karts are pushed, so bumping is physical. Ramming applies a
1.2x closing-speed impulse (1.25x more when either kart is boosting) plus a
small lateral shove, so a deliberate hit moves the other kart off its line.

## Race simulation

`Race` owns the track spline, racers, standings and items.

* **Progress** is tracked by arc length, checkpoint gates and lap count; a
  racer finishes when all checkpoints for the final lap are passed.
* **Game setup** lives in `GameApp`: the Free Battle screen edits character,
  track, opponent count, difficulty and an enemy roster (which characters may
  appear as rivals), then fills `RaceConfig` (`aiDifficulty` scales AI
  speed/acceleration/aggression only, never the player). Selected rivals keep
  the field unique and shrink the participant count when the roster is short.
* **Input buffering**: `GameApp` keeps item presses for 0.35 s and also honours
  a held item button, so activation survives fixed-step boundaries.
* **AI** scans signed curvature ahead to pick an apex side, plans a corner-speed
  profile with braking distance, drafts in slipstreams, avoids projectiles,
  applies a skill/difficulty mistake model, drifts long bends with a 1.3 s hold
  and charged exit boost, and rubber-bands the field. It also seeks item boxes
  while empty, lines up for boost pads on straights, lowers its safe speed for
  ice/dirt/grass and steps to the dry lane when a patch only covers part of the
  road, picks a passing side and follows at a safe gap when passing
  is unsafe, defends the inside against a challenger, and uses items by target
  direction (including reverse projectiles), straightness and threat. Risk and
  patience personalities are derived from each character's skill/aggression.
* **Stuck recovery** respawns a racer after 3.5 s below 1.3 m/s; karts that end
  up well beyond the barriers are snapped back to the centreline.
* **Determinism**: the grid seed is derived from the race configuration (track,
  participants, difficulty, player character), so identical setups reproduce
  identical races (`--determinism-check` verifies this).
* **Item boxes** are placed along the track at alternating lateral offsets and
  respawn six seconds after pickup. Items are taken round-robin from the loaded
  item list.
* **Projectiles** travel straight for 2.5 s and hit the first non-owner kart;
  shields absorb the hit. A hit removes most forward momentum and cancels boost.
* **Results** appear when the player has finished for 2.5 s; the race keeps
  simulating until all karts are home.

## Audio

Audio is split into a backend-independent director and a platform sink so the
3DS target can reuse the logic:

* `Engine/Audio/AudioMix` owns bus categories (master, music, engine, vehicle,
  tyre, gameplay, items, environment, UI), bus gains and a soft-knee limiter
  (0.72 ceiling).
* `Engine/Audio/KartAudio` is the director: it mixes engine load/RPM, tyre
  scrub, impacts and cues from gameplay data and emits voice requests.
* `Engine/Audio/AudioSink` is the platform interface; `SDLPlatform` implements
  playback: stereo 22050 Hz, loudness normalisation at load (RMS 0.16, peak
  0.82), 6 loop voices + 10 one-shots, per-sample smoothing, loop crossfades,
  soft clip, no per-frame allocations.
* **Music is Ogg Vorbis, effects are WAV.** `loadSound()` branches on file
  extension: `.ogg`/`.oga` are decoded in `Platforms/PC/OggDecoder.cpp` with
  public-domain `stb_vorbis`, WAVs go through `SDL_LoadWAV`. Both paths produce
  mono s16 at the file's native rate; `SoundBuffer::rateScale` moves device-rate
  conversion into the mixer. `GameApp` registers every `.wav` and `.ogg` in the
  content tree by file stem, so `Packs/bfatr/Music/race_theme.ogg` becomes the
  `race_theme` id used by `playMusic()`.
* Perceived loudness is matched at load so gameplay volumes are comparable
  across files; opponent engines use a 4-voice pool with closest-first
  selection, distance falloff, equal-power pan and a global voice budget. The
  player engine is never ducked.
* Procedural skid/drift/brake cues were removed; one continuous tyre loop covers
  drift, brake scrub and spin-out. The race theme is a real recorded Ogg track;
  menu/results themes and most SFX are still silent placeholders or absent.
* Settings expose four persisted volumes (master, music, engine, UI), a sun and
  shadow toggle, a pseudo-3D toggle (`F8` also flips it at runtime), and 13
  rows. The PC/Web renderer draws a tight 512/256 px shadow map around the
  player kart, samples it with hardware bilinear PCF, and spreads nine taps
  over it for soft early-2000s-console shadows; other backends keep their
  existing baked lighting.
* Pseudo-3D / potato mode keeps the 3D simulation and chase camera, but draws
  into a 480x270 nearest-filtered FBO. The track mesh is baked once from above
  into a 1024px unlit map, a full-screen Mode 7 shader projects that map below
  the horizon, and karts are upright billboards selected from an eight-angle
  sprite atlas baked from each kart mesh. The resolved frame is upscaled with
  nearest sampling; UI stays at full resolution. Backends that do not implement
  the optional pseudo-3D hooks keep the normal renderer.

## Content pipeline

`ContentRegistry::load` auto-discovers every `Content/Packs/<folder>/manifest.json`
(and `Content/Mods`), then loads definitions listed in the manifest plus any
JSON found under the pack's `Characters/`, `Karts/`, `Tracks/` and `Items/`
folders. `Content/Base/packs.json` remains an optional list for packs stored
outside `Content/Packs`. IDs are pack-scoped (`bfatr.character.racer_01`).
Missing optional fields fall back to defaults, and missing sprite atlases
produce generated placeholders.

## Nintendo 3DS backend

Input is abstracted through `InputState`: keyboard and gamepad both feed the
same actions (drift on R1/R2, item on L1/L2, triggers included), so gameplay is
identical across platforms. On 3DS, R/ZR drift and L/ZL item match the on-screen
glyphs. Menu confirm/back edges are derived from held-state transitions on all
platforms — `hidKeysDown()` is unusable on 3DS because SDL's backend has already
scanned input during event polling. UI hint strings use `InputGlyph` so each
device shows its own button names (A/B/X/Y on Nintendo).

`Platforms/Nintendo3DS` supplies:

1. `SDLPlatform` (shared with PC) using libctru buttons and circle pad, with
   video/timer init separated from audio init so DSP work cannot block boot.
2. `Citro3DRenderer`, a `Renderer` implemented with Citro3D. Transforms and
   lighting run in a PICA200 vertex shader; textures are padded to power-of-two,
   converted to PICA RGBA8 byte order and tiled with the tex3ds 8x8 swizzle;
   billboards and UI use the CPU projection path. The top screen is explicitly
   single-buffered (`gfxSetDoubleBuffering(GFX_TOP, false)`) and frames begin
   with `C3D_FRAME_SYNCDRAW`, with a `frameSkipped_` guard for refused frames.
   Meshes use the PICA depth remap and `GPU_GEQUAL` described above; the UI pass
   renders after the depth-sorted 3D pass.
3. A 3DS-specific `main_3ds.cpp`, staged boot screen, ROMFS content root and
   on-SD log at `sdmc:/objectkart.log`.
4. `CMakeLists.txt` under a `CMAKE_SYSTEM_NAME STREQUAL "Nintendo3DS"` branch,
   with embedded `Content/` and SMDH packaging.
5. 3DS-specific audio: Ogg Vorbis music is skipped at load time (decoding a full
   track blocked the main loop), SFX load one per frame, and race start is gated
   on `audioLoaded_`. `tan(fovY/2)` is cached in `Camera` and per-object frustum
   culling is disabled to save ARM9 cycles.
