# Work log

## 2026-12-06 - Web (WebAssembly) port with touch controls, GitHub Pages release

* New `Platforms/Web` target: `main_web.cpp` stages the same `SDLPlatform` and
  `GLRenderer` as the desktop build and hands the frame loop to
  `emscripten_set_main_loop`, so the browser's `requestAnimationFrame` clock owns
  timing while the fixed 60 Hz simulation stays untouched.
* WebGL2 is a GLES 3.0 context, so `GLApi.h` includes `<GLES3/gl3.h>` on
  `__EMSCRIPTEN__` and the renderer loads its entry points directly instead of
  through `SDL_GL_GetProcAddress`. `GLRenderer.cpp` carries GLSL ES 3.00 variants
  of the mesh and quad programs (precision qualifiers, ES `in`/`out`); the desktop
  GLSL 3.30 sources are unchanged.
* `SDLPlatform` asks for an ES 3.0 profile on the web and merges on-screen button
  state into the same `held_` action table used by keys and pads, so edge
  detection, menus and racing all work identically for touch.
* `Platforms/Web/shell.html` is the page shell: dark letterboxed canvas, loading
  screen, fullscreen button, and a touch pad that appears automatically on touch
  screens (left steering/navigation pad, right accelerate/brake/drift/item).
* `Platforms/Web/build_web.sh` builds `docs/index.html|.js|.wasm|.data` with
  `--preload-file Content@Content`; `.github/workflows/pages.yml` deploys `docs/`
  to GitHub Pages.
* Checks: the build links (1.0 MB wasm, 31 MB preloaded content) and the page
  loads in Chromium: WebGL2/ES 3.0 context created, shaders compiled, all
  content and 27 audio files loaded, canvas sized to 1280x720, touch pad
  detected and shown. Not checked: the running race and touch driving, because
  the browser window was hidden and Chromium pauses requestAnimationFrame
  there (visibilityState was "hidden").

## 2026-12-06 - Normal difficulty nudge, sprite side views, menu life, replay audio/effects

* Normal difficulty 1.00 -> 1.04: the same multiplier on AI top speed, acceleration
  and aggression, so the middle setting asks a little more without becoming Hard.
* Side-view sprites were mirrored. Placeholder character art moved the profile face
  along `+sin(angle)`, but a camera on the character's right sees the nose point to
  the *left* of the screen (screen-right is -Z when looking from +X at a kart facing
  +Z), so every profile read as the back of the head. The face layer now uses
  `-sin(angle)`. The sector mapping itself was correct and matches the SDK's
  azimuth-to-direction convention (0 = front, 4 = +90 degrees).
* Menu animation: speed lines drifting across the header, the title bobbing with a
  soft shadow and a breathing subtitle, a small kart driving along the top edge, and
  a pulsing highlight plus nudging chevron on the selected row (main menu and the
  character-select rows). Driven by a new `uiTime_` clock; no new assets.
* Replay audio fix: the mix was fed from `Race`, so the results replay played the
  parked simulation's engine. `KartAudio` now builds from a `DriveState` snapshot,
  and the replay fills that snapshot from the recorded karts - engine pitch/level,
  tyre scrub, wind and the rival voices all follow the replay.
* Replay effects fix: the last-seconds replay recorded position and yaw only, so it
  had no drift/boost state and `emitRaceEffects` never ran outside the race. The
  recording now stores the whole `KartBody` (6 s rolling window), the replay
  interpolates it into `replayBodies_`, and the same continuous effect and tyre-mark
  code runs from those bodies: drift smoke, charge sparks and gear clicks, boost
  flames, off-road dust and skid marks. Particles and marks are cleared when the
  replay loops so nothing is drawn across the jump. Kart visuals and the HUD speed
  readout use the replayed bodies too.
* Checks: self-test 500/0 PASS, determinism PASS, content validation OK, smoke test
  180 frames (65 draws, 15796 triangles), 3DS build OK (pre-existing unused
  `cullAspect` warning). Nothing was seen running: the sprite orientation, menu
  animation and replay are unverified visually.

## 2026-12-06 - Race drama (the start stops deciding) and a real Sunset Loop

* Catch-up rework: the old band compared karts only to the player (+/-6%). Every
  AI now scales off its gap to the leader in metres of lap progress - up to +15%
  top speed for the karts behind, up to -5% for a runaway leader - with a 2.5%
  final-lap push and late-race pass aggression, so the result stays open.
* Item boxes are position-weighted instead of round-robin: the leader is offered
  shields, the back of the field gets boosts and bolts. Deterministic roll, so
  replays and the determinism check are unchanged.
* Grid rows tightened (6.0 m -> 4.6 m), and the boost pad that sat 30 m after the
  line (a free launch for the front row) moved into the mid-lap.
* Sunset Loop rebuilt: 32 filleted control points instead of 12, 637 m per lap,
  min centreline clearance 53 m, corner radii 20-44 m, with an S section and a
  tight U. Pads and dirt/ice zones repositioned to the new arc lengths.
* Scenery: distant hills, two grandstands on the start straight, 12 light towers,
  tyre stacks on the outside of braking corners, two banner arches, and clustered
  roadside props. Track mesh 9070 -> 14996 triangles, still one draw call.
* AI fix found while measuring the new track: the steering lookahead now shortens
  in tight corners (a long aim point cut the apex and put karts in the wall). That
  alone took a 49 s finish spread with wall-chewing down to 13 s with no respawns.
* Checkpoint fix: a kart shoved or respawned just past a gate now still collects
  it, instead of silently needing an extra lap.
* Headless race (3 laps, 8 karts): winner 70.47 s, top three within 0.23 s, last
  83.70 s. Tests 500/0, determinism PASS, content validation OK, PC and 3DS build.


## 2026-12-05 (continued) — 3DS Ogg skip, audio gating, sprite occlusion, culling skip

* 3DS 0-fps hang: `updateAudioLoading()` now skips `.ogg` files on 3DS (`#ifdef OK_3DS`),
  so the 92 s `race_theme.ogg` is no longer decoded by `stb_vorbis` on the ARM9 main thread.
  Music is silent on 3DS; WAV SFX still load. PC path unchanged.
* Race start is gated on `audioLoaded_` (`GameApp::startRace()` returns false while loading),
  so a race can no longer begin mid-load and stall on every remaining WAV (400-500 ms each).
  On PC `audioLoaded_` is always true after init, so no behaviour change there.
* Cached `Camera::tanHalfFovY` (computed once in `setPerspective`) so `sphereInView` no longer
  calls `std::tan` per object on the 3DS ARM9 (software float).
* Sprite occlusion on 3DS: raised `CharacterDef::mountOffset` y default from 0.0 to 0.1 and
  all eight BFATR `mount` y values to 0.1, so character billboards clear the kart mesh
  instead of being depth-occluded (only the eyes showed). Generator and test bound (0.05 -> 0.15)
  updated. Tests still 500/0.
* Per-object frustum culling (`sphereInView`) is now skipped on 3DS (`inView` returns true),
  because the per-object view-matrix multiply costs more on the ARM9 than drawing the few
  extra objects. PC keeps the radius-aware sphere test.
* Committed as `76850aa`, `d80123e`, `f5c6774`, `a9b1229`, `1e44781` and pushed to `main`.


## 2026-12-05

### Culling, resolution-independent sprite scale, seat anchoring, wheel removal

* Culling: replaced the point-in-NDC test in `renderRace` with a radius-aware
  sphere-vs-frustum test (`Camera::sphereInView`); karts, characters, item boxes
  and projectiles now use radii 2.0 / 2.0 / 1.5 / 1.0 m and no longer pop out
  at the screen edge. Removed stale `viewProj`/`track`/`barrierSegments` locals.
* Resolution-independent sprite scale: the SDK writes a per-cell `sprites.frame_scale`
  entry and the engine multiplies the billboard by it (`CharacterSprite::frameDrawSize`),
  so directions authored at different pixel sizes still draw at the authored
  `height`; pivots are remapped for scaled cells. Export warns when a sprite is
  smaller than its frame.
* Seat anchoring: `CharacterDef::mountOffset` defaults to `(0, 0, 0.1)` and all
  eight placeholder racers have `mount` y = 0, so the sprite pivot lands on the
  kart's `character_mount` seat point instead of floating ~1 m above it. Added a
  content test guard.
* Steering wheel removed: the wheel is painted into the art, so the animated
  wheel overlay layer, `CharacterDef::wheelOffsetY/Scale/RotationScale`,
  `SpriteSheet::wheelFrame/wheelDeclared`, the `steering_wheel` JSON block and
  the `"wheel"` index are all gone; the placeholder atlas is one body row plus
  one row per emotion. The SDK no longer writes `"wheel": -1`.
* Docs rewritten (README, ARCHITECTURE, SDK README, TASKS) to match; engine
  suite 500 checks / 0 failures, SDK suite 500 checks / 0 failures, validator OK.

## 2026-12-02

### Directional drift (Mario Kart style)

* Drift now requires a steering direction to start and locks that side in
  `KartBody::driftDirection`.
* Steering hard the opposite way cancels the drift and awards no boost; releasing
  the button after charging still fires the exit boost.
* Drift can only restart on a fresh button press, preventing hold-to-drift
  restarts after a cancellation.
* Drift charge is capped at 1.5 s instead of growing forever.
* Tests: added no-steer start rejection, counter-steer cancellation without boost,
  fresh re-drift hop and charged-release boost. Suite is now 356 checks / 0 failures;
  headless race and CTest 3/3 still pass.

### Free Battle setup, gamepad, item reliability and ramming

* Main menu is now Free Battle focused: `FREE BATTLE` opens a setup screen,
  `QUICK RACE` starts with the current selection.
* Setup screen chooses character, difficulty (Easy/Normal/Hard), track,
  opponents and shows the selected kart's top speed. Difficulty fills
  `RaceConfig::aiDifficulty` and scales AI speed, acceleration and aggression
  only; the player kart is untouched.
* `startRace()` uses the selected track instead of always the first one.
* Gamepad: R1/R2 drift (shoulder + analog trigger), L1/L2 item, A/B accel/brake,
  left stick steering, Start pause.
* Item activation now buffers presses for 0.35 s and a held item button keeps
  retrying, fixing missed activations. The buffer clears once the item is used.
* Kart collisions now separate at the full combined radius and apply a 1.2x
  closing impulse (1.25x with boost) plus a lateral shove, making deliberate
  ramming move rivals.
* Tests: added difficulty scaling checks (AI faster on Hard, player unchanged).
  Suite is now 349 checks / 0 failures; headless race still finishes all 8 karts.

### Item system (Milestone 1)

* Added `ItemBoxState` / `ProjectileState` to `Race` and 10 spinning item boxes
  placed around the track at alternating lateral offsets, respawning after 6 s.
* Racers can hold one item; pickups rotate through the loaded `ItemDef` list.
* Implemented all three data-driven behaviours:
  * `projectile` – forward bolt at item `speed`, 2.5 s lifetime, first non-owner
    hit is slowed by 65% and loses its boost;
  * `boost` – applies item `duration` to the kart boost timer;
  * `shield` – timed protection that absorbs a bolt hit.
* AI uses items: boost on straights, shield when a projectile or nearby rival
  threatens, bolt when a rival is lined up ahead.
* HUD item panel replaced the placeholder with the held item name, colour-coded
  marker, `E - USE` hint and shield state.
* Added item box and projectile meshes rendered in `GameApp::renderRace`.
* Tests: item boxes placed in bounds, pickup/use happens during a simulated race,
  shield timers stay valid. Suite now 345 checks / 0 failures.
* Verified `--headless-race`: 10 boxes, 31 items used across 8 racers, all finish;
  `ctest` 3/3 passes. Rendered a screenshot to confirm the HUD/item meshes path.

### AI, collisions, controls, wheels (previous request)

* Wheel spin then steer ordering fixed (`Rx * Ry * T`) so front wheels no longer
  orbit; wheel segments raised to 24/16 and pods narrowed for clearance.
* Barrier resolution now subtracts the kart collision radius so wheels/body stop
  at walls; kart-vs-kart contact uses a mass-distributed impulse and pushes both
  karts.
* Steering is no longer inverted in reverse; gamepad steering is deadzoned and
  does not override keyboard input.
* AI got per-racer drift/corner/lane traits, earlier braking, overtaking offsets,
  smoothed steering and limited drift holds with cooldowns.
* Drag was balanced so karts actually reach their configured top speed (linear
  drag previously plateaued them around 17 m/s).

### Documentation

* Created README, ARCHITECTURE, TASKS, WORK_LOG and THIRD_PARTY. These were
  previously missing even though the code was functional.


## 2026-12-03 — Code analysis (unoptimized code / improvements)

* Added `CODE_ANALYSIS.md`: a ranked review of hot-path, simulation, memory and
  maintainability issues found across `Engine/`, `Game/` and `Platforms/PC/`.
* Key findings: occlusion culling is O(objects × segments × 2) with an unused
  radius and a loose ±1.35 NDC margin; ghost-sample lookup is linear per frame;
  per-frame allocations in `renderRace` (`order` vector) and `ghostRecording_`;
  GLRenderer re-uploads constant lighting uniforms and recomputes viewProj per
  draw; character sort recomputes distances in its comparator; magic numbers
  scattered in GameApp; Windows-only audio loading; ghost files written next to
  the executable.
* No code changed by this pass; analysis only. Suggested priority order recorded
  in `CODE_ANALYSIS.md`.

## Open issues

* AI field still spreads ~6 s on a 3-lap Sunset Loop race; rubber-band and
  item use were strengthened but not eliminated. One personality can still
  weave slightly more than the others (path ~104-109%).
* Music playback and most SFX are still silent placeholders; only the engine,
  tyre, impact and UI cues are wired through the new audio director.
* Wheel appearance during steering/spin has been checked in screenshots but not
  by a human driver.
* The new Free Battle setup screen and gamepad triggers have not been exercised
  by a human on hardware.
* No 3DS backend yet; platform/renderer interfaces are ready for it.
* Placeholder art/audio only.

## 2026-12-02 (continued) — Checkpoint grid fix

* Back-row karts in the start grid spawned past the first checkpoint gate, so their
  lap counter only advanced after completing an extra full lap. `Race::setup` now
  sets each racer's `checkpointIndex` from its starting arc length instead of 0.
* Measured result: race time 53.3–56.9 s, path 98–104% of track, all 8 karts
  finish; drift 3.3–4.2 s each; no off-road outliers. Previously field time was
  ~2× and one AI weaved ~134% path length.
* Added regression checks for checkpoint initialisation in `testRace`.

## 2026-12-02 (continued) — Camera jitter and regression tests

* Reduced camera vertical bob (0.25 -> 0.10), faster focus/yaw smoothing, slower
  eye/target lerp and lighter bank to remove the small frame-to-frame jitter the
  player felt (not motor vibration).
* Added regression tests: acceleration to 95% top speed within 5 s, brief braking
  does not reverse, turn radius at speed, drift keeps >= 60% speed, dirt slower
  than road, and checkpoint initialisation for all 8 grid karts.
* Self-tests now 371 checks / 0 failures; CTest 3/3; headless race 53.4–56.9 s.

## 2026-12-02 (continued) — Backwards item launch and content restructure

* Holding the use-item button while firing a projectile-type item now launches it
  backwards (velocity negated); tap fires forward as before. Applied to player
  (held state) and AI defaults to forward.
* Restructured pack content: each character, kart, track and item now lives in its
  own folder (Characters/<id>/<id>.json etc.); manifest paths updated.
* Added Sounds/ and Music/ folders with silent WAV placeholders (15 SFX + 3 music).
* Updated Tools/generate_placeholder_content.py to match the new layout.
* Tests unchanged: 371 checks / 0 failures; CTest 3/3; headless race and smoke OK.

## 2026-12-02 (continued) — Item hold threshold and PC display settings

* Item launch direction now depends on hold duration: holding use-item for 1.0 s or
  more launches a projectile backwards; a shorter hold or tap launches it forward.
  Launch is delayed until release or the 1.0 s threshold so direction is decided
  before consumption.
* Added PC-only resolution selector (1280x720 / 1600x900 / 1920x1080 / 2560x1440)
  and fullscreen toggle to the Settings menu, applied to the SDL window and GL
  renderer. Added setWindowSize/setFullscreen/isFullscreen to the Platform interface
  (no-ops by default for 3DS) and resize() to Renderer.
* Tests: 371 checks / 0 failures; CTest 3/3; headless race and smoke OK.

## 2026-12-03 — Audio overhaul

* Added `Engine/Audio/{AudioMix, AudioMath, AudioSink, KartAudio}`: a
  backend-independent audio director with centralised bus categories
  (master/music/engine/vehicle/tyre/gameplay/items/environment/UI), bus gains,
  a soft-knee limiter (0.72) and perceived-loudness matching at load
  (RMS target 0.16, peak ceiling 0.82).
* Rewrote the SDL mixer: stereo 22050 Hz, loudness normalisation of every WAV
  at load, 6 loop voices + 10 one-shots, per-sample smoothing, loop crossfades,
  soft clip, no per-frame allocations.
* Removed procedural turbo/skid/brake cues (`skid.wav`, `drift_start.wav`,
  `drift_tier1..3.wav`, `car_brake.wav`, `Tools/generate_sfx.py` and their
  Build copies); one continuous low-passed tyre loop (`Grinding (Loop)`) now
  covers drift, brake scrub and spin-out.
* Opponent engines: 4 pooled voices, closest-first selection, smooth distance
  falloff, equal-power pan, behind attenuation, global voice budget; the player
  engine is never ducked.
* `Platform` audio API, `GameApp` wiring, four persisted volume settings and
  11 settings rows (master/music/engine/vehicle/tyre/gameplay/items/environment/
  UI). Cue cooldowns and ducking added.
* Tests: `testAudio` (462 checks, 0 failures, stable over 5 runs); `ctest` 3/3.
  Offline `SDL_AUDIODRIVER=disk` capture: 22050 Hz stereo, -27.6 dBFS RMS /
  -19.4 dBFS peak at idle, 0 clipped samples.

## 2026-12-03 — Follow-up pass (determinism, drift buffer, recovery, telemetry, perf, camera)

* `Race::setup` grid seed is now derived from track id, participant count,
  difficulty and player character instead of wall-clock time, so identical
  setups reproduce identical races. `--determinism-check` runs the race twice
  and confirms bit-identical finish times (PASS).
* Kart drift entry gained a 0.12 s press buffer (MK8DX-style input buffering)
  so presses that land during a hop or a frame early are not dropped.
* Off-track recovery snaps any kart that ends up more than 3 m beyond the
  barriers back to the centreline at its current arc, preventing permanent
  off-track stalls for AI and player.
* `--race-debug` now prints a per-item-type use breakdown (boost/bolt/shield).
* Added `--perf-report` printing struct sizes (KartBody 144 B, Racer 432 B),
  pool capacities (160 particles, 900 skid segments) and step timing
  (~0.04 ms/step, 3500 steps for a 3-lap race).
* Camera FOV gains a small boost while drifting.
* Free Battle now allows 1 participant (time-trial style racing).
* Tests: 462 checks / 0 failures; ctest 3/3; determinism check PASS.

## 2026-12-03 — Smarter AI (Mario Kart style)

* `Track::signedCurvatureAt` added (curvature was `fabs`, so AI always biased
  the same side); apex side now follows the corner direction.
* Racing line: apex offset toward the inside of signed corners, weighted by
  proximity; smoothed lane changes to avoid slalom.
* Corner speed plan: yaw-authority-based corner speed plus braking-distance
  profile (`v^2 = vc^2 + 2 a s`) replaces the flat corner factor, so AI brakes
  before corners and carries speed through them.
* Drafting (slipstream speed bonus) and overtaking with aggression scaling;
  lateral escape from projectiles.
* Mistake model: skill- and difficulty-driven steering wobble, deterministic
  per racer.
* Drift plan: drift on long bends, hold through the apex, release on exit with
  the charged mini-turbo, 1.3 s maximum hold, cooldown.
* Item use: boosts fire on straights and to escape low speed, projectiles fire
  on close or lined-up rivals, shields fire on incoming bolts or close rivals.
* Rubber-banding: leader catch-up, far-ahead easing, behind-player boost.
* Measured (5-run average, 3 laps, Sunset Loop): mean finish 51.1 s vs 56 s
  baseline, spread ~6 s per race, path ~104%, drift ~3.8 s, offroad ~0.3 s,
  all 8 karts finish. `testRace` and `testAudio` pass (462 checks, 0 failures).

## 2026-12-03 — Replay, occlusion culling, sprite depth fix

* Results screen now replays the player's final 5 s from four rotating camera
  angles (chase, side, front, high side), animating the kart along the recorded
  ghost samples.
* renderRace frustum-culls karts/characters/item boxes/projectiles and
  occlusion-tests candidates against track barrier segments.
* Billboard batch now writes depth (alpha-tested cutouts), so later
  sprites/particles no longer overcover sprites that are logically in front.
* Code analysis: moved viewProj/inView ahead of the item-box loop, removed
  unused temporaries. Smoke test: 180 frames, 24 objects; determinism check PASS;
  tests 462/0.

## 2026-12-03

### Optimization pass (no behaviour change)

* `Track` now precomputes its barrier wall segments once in `Track::build`
  (stored as `BarrierSegment`); `GameApp::renderRace` iterates that list instead
  of rebuilding `samples[i].position + right*bw` per candidate per frame.
* Occlusion test uses the passed radius (sphere vs. segment distance via
  `radius*radius` threshold), adds a close-object early-out, and tightens the
  NDC frustum margin from 1.35 to 1.05 on X/Y.
* Ghost sample lookups in `renderRace` and `updateReplayCamera` use
  `std::lower_bound` (O(log n)) instead of a linear scan.
* `characterDrawOrder_` / `charDistSq_` member vectors are reused instead of
  allocating `std::vector<size_t> order` each frame; squared distances are
  precomputed once per frame (and honour the replay player-position override).
* `GLRenderer` caches `view * projection` in `setCamera` and uploads lighting
  uniforms once per frame instead of per draw call.
* `ghostRecording_` is reserved up front in `startRace` based on track length.
* `saveSettings` uses a 2048-byte buffer and writes the exact formatted length.
* Verified: 462/0 tests, smoke test 180 frames, determinism PASS.

### AI racing intelligence pass (2026-12-04)

* `Race::aiInput` now targets active item boxes while empty and boost pads on
  straights, scores both with a stable left/right personality bias, probes the
  intended line for ice/dirt/grass so it slows before low-grip sections, and
  steps to the nearest dry lane when a dirt/ice patch covers only part of the
  road.
* Rival awareness now picks a passing side, waits/follows at a safe distance
  when a pass is unsafe, and defends toward a challenger without swerving.
* `aiWantsItem` takes a forward/rear target, fires projectiles backwards at a
  closing rival, times boosts by straightness and risk, and pops shields by
  threat range and patience. `aiRisk` / `aiPatience` are per-racer
  personality parameters derived from skill/aggression.
* Character assignment now draws rivals from a pool excluding the player, so
  no rival can clone the player when the field fits the loaded characters.
* The no-collision ghost replay is no longer rendered in a race with AI
  opponents; it read as a duplicate racer with a broken hitbox and could use a
  different kart from the current selection.
* Collision resolution now clamps zero/negative content radii and runs a second
  position-only separation pass, so chained contact cannot leave karts
  overlapping.
* Verified: build clean, 464/0 self-tests (including a kart-separation check),
  headless race finishes all 8 karts (47.3-59.0 s), determinism PASS, smoke
  test 180 frames. Visual playtest and shortcut-route AI are not done (track
  format has no shortcut metadata).

## 2026-12-04 — Nintendo 3DS render, input and audio-load fixes

### Weird render / striping

* Root cause was two separate problems: an LCD display-path mismatch produced
  stripes even with a flat clear colour, and the mesh transform/depth path
  discarded or misplaced all world geometry.
* Display: `gfxSetDoubleBuffering(GFX_TOP, false)` and
  `gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES)` before creating the Citro3D render
  target; switched `C3D_FrameBegin` from `C3D_FRAME_NONBLOCK` to
  `C3D_FRAME_SYNCDRAW`; added a `frameSkipped_` guard so a refused frame does not
  append commands to an unstarted buffer or call `C3D_FrameEnd`.
* Matrix upload: `toC3D()` now transposes and writes `.x/.y/.z/.w` explicitly.
  `C3D_FVec` stores components as `(w, z, y, x)`, so the previous raw float copy
  scrambled every matrix row.
* Matrix order: mesh MVP changed from `viewProj_ * model` to `model * viewProj_`
  for the engine's row-vector convention. The old order worked only for
  identity models (track), which is why karts vanished.
* Depth: added a PICA `[-w, 0]` remap in `setCamera()`
  (`depth.m[10] = 0.5f`, `depth.m[14] = -0.5f`) and switched the mesh depth test
  to `GPU_GEQUAL`. The full 3D world (sky, road, grass, barriers, karts, HUD)
  now renders in Azahar.
* Verified and reverted two wrong turns: the shipped tex3ds 8x8 swizzle matches
  `tex3ds` byte-for-byte (replacing it broke the font), and the orange-sky raw
  dump was a BGR-vs-RGB interpretation error, not a clear-colour bug.
* Tried and reverted right-eye output; it was not the cause of the striping.

### Input

* Swapped 3DS shoulder mapping: R/ZR drift, L/ZL item, to match the on-screen
  glyph hints.
* A confirm / B back now derive edges from held-state transitions
  (`pressed(Action::Confirm)` / `pressed(Action::Back)`). `hidKeysDown()` was
  always empty because SDL's 3DS backend had already consumed input while
  polling events; X debug overlay worked because it already used `pressed()`.
* Added `InputGlyph::Debug` and `InputGlyph::Restart` and replaced hardcoded
  keyboard hints in menus/HUD with `glyphHint(...)`, so 3DS shows A/B/X/Y.
* Rebuilt successfully (`[100%] Built target ObjectKart3DS`) and generated a
  menu raw dump (`Build3DS/analysis/menu_dump.png`); final manual visual review
  of input behaviour is still outstanding.

### First-seconds FPS / audio load

* Timing showed audio loading dominated early frames (~870-1100 ms each).
* Removed load-time resampling: WAVs decode to mono s16 at their native rate;
  added `SoundBuffer::rateScale` and the mixer advances by
  `voice.pitch * rateScale`. Worst stalls dropped to ~400-500 ms.
* A single-read WAV loader was implemented and benchmarked but did not help;
  it was reverted. `SDL_LoadWAV` read cost remains.

### Debug state

* Temporary auto-start race and frame-timing diagnostics were removed during
  the investigation; normal boot returns to the menu.
* Raw framebuffer dumps remain automatic at frames 10/60/150/300, with logs in
  `Citro3DRenderer::init()`/`endFrame()`; `Build3DS/analysis/` holds temporary
  capture/conversion scripts and images. Cleanup is still pending.
* Updated `NINTENDO3DS_PORT_STATUS.md` (full rewrite), `README.md`, `TASKS.md`,
  `ARCHITECTURE.md` and this work log to reflect the current state.
* User confirmed the 3DS input fixes are working in Azahar (A confirm, B back,
  drift, item and glyph hints). Removed manual input verification from the
  outstanding-work list in `NINTENDO3DS_PORT_STATUS.md` and `TASKS.md`.

## 2026-12-04 (revert + font fix)

* Reverted the build-time audio (cooked `.pcm`) and Ogg Vorbis (stb_vorbis) commits
  (`8afe5d7`, `525e6a5`) because audio played as noise and track frustum culling
  dropped the track mesh. Audio is back to the proven `.wav` path; culling removed.
  Pushed reverts to `origin/main`.
* Fixed PC font rendering: the bottom-up atlas flip and `+1 mod kRows` glyph-row
  shift are PICA/3DS-only hacks and were producing wrong glyphs on PC. Guarded both
  behind `#ifdef OK_3DS` so PC uses a top-down atlas with direct row mapping.
  Verified HUD text reads correctly on PC; 3DS build still clean.
* Cleaned build thrash (`Build/`, `Build3DS/`, `out/`, `.vs/`, stray outputs).
* CTest 3/3 pass; PC smoke test 180 frames; 3DS build clean.

## 2026-12-05 — Ogg Vorbis music (race theme)

* Music now ships as Ogg Vorbis; SFX stay WAV. Installed the user-supplied
  `race_theme.ogg` (32 kHz, ~92 s) in `Content/Packs/BFATR/Music` and removed the
  three empty 44-byte music WAV placeholders.
* Vendored public-domain `stb_vorbis.c` v1.22 in `third_party`. Added
  `Platforms/PC/{OggDecoder.h,OggDecoder.cpp}`: `decodeOggMemory()` decodes a
  full Vorbis stream in chunks, downmixes to mono s16 at the native rate and
  reports decode errors. Uses `fileio::readBinary` + `open_memory` rather than
  stdio, so ROMFS on 3DS works the same way.
* `SDLPlatform::loadSound()` branches on extension: `.ogg`/`.oga` use the new
  decoder, everything else keeps the `SDL_LoadWAV` path. Both feed the same
  `rateScale` + loudness-normalisation code. Added an info log with Ogg sample
  count and rate.
* `GameApp::loadAudio()` scanner now registers `.wav` and `.ogg` by file stem;
  `race_theme.ogg` becomes the `race_theme` id used by `playMusic()`. On 3DS,
  `queueAudioFor3DS()` also queues all Oggs into the deferred one-per-frame load
  list, so the decoder runs after the menu is visible.
* Added `OggDecoder.cpp` to the 3DS CMake source list and `third_party` to its
  includes. `Tools/generate_placeholder_content.py` now names music placeholders
  `.ogg` and no longer writes invalid 44-byte Ogg files.
* Verified: standalone decode of the real OGG gives 2,936,041 mono samples at
  32 kHz; waveform stats (peak 26342, RMS 4925, mean adjacent delta 1027,
  ZCR 0.088) match tonal music rather than white noise. Game startup log shows
  `decoded Ogg 'race_theme'`. PC CTest 3/3; fresh 3DS configure + build clean.
* Context: an earlier Ogg attempt (`525e6a5`) was reverted together with the
  cooked-`.pcm` experiment because audio played as noise. This pass does not
  use `.pcm` and decodes via a separate, verified path; a listening check is
  still recommended before shipping.

### Engine/music balance

* Diagnosed "engine overpowers music": not a decoder problem. Every buffer is
  loudness-normalised to RMS 0.16 at load, so the bus ratios decide the balance.
  Defaults gave music bus `0.70*0.62=0.434` vs engine bus `0.85`, i.e. engine
  ~2x music (+5.8 dB), before four opponent engine loops (up to another 0.408
  RMS) were added on top.
* Rebalanced `Engine/Audio/AudioMix.cpp`: music `mus*0.80` (was 0.62), engine
  `eng*0.86` (was 1.0), opponents `eng*0.48` (was 0.60). At defaults the
  engine:music ratio drops from ~1.96:1 to ~1.3:1, and engine+opponents from
  ~2.9x music to ~1.9x.
* Added a regression check in `Tests/TestSuites.cpp` that music stays within
  85% of the engine gain at equal user volumes, so the gap cannot silently
  widen again.
* PC CTest 3/3; 3DS build clean.

### Web controls: analog stick, working throttle, fullscreen

* Fullscreen was requested on `#stage`, the canvas wrapper, and only the
  fullscreen element is painted, so the on-screen pad disappeared. The FULL
  button now full-screens `document.documentElement`.
* Accelerate and brake did nothing on touch. The pad wrote `held_` flags, but
  `input_.throttle` / `input_.brake` were assembled from keyboard and gamepad
  state only; touch now contributes its own terms to that mix.
* Replaced the directional arrows with an analog stick. `ok_touch_steer()`
  writes `TouchState::steer`, which steers proportionally when neither keys nor
  a pad are steering. The stick's cardinal flags drive menus only, so a half
  tilt is not flattened into full lock.
* Verified: web build OK, `index.js` exposes `_ok_touch_steer`, the page boots
  with ES 3.0 shaders and all content loaded, and a synthetic pointer drag moves
  the knob and recentres on release. Real phone play-through not observed.
