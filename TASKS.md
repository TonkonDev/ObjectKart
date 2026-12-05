# Tasks

Status legend: `[x]` done and verified, `[~]` implemented but needs visual/manual
verification or tuning, `[ ]` not started.

## Milestone 1 – PC vertical slice

- [x] CMake project, vendored SDL2, staged content and DLL
- [x] Fixed 60 Hz simulation with render interpolation-independent update
- [x] Platform/Renderer interfaces with OpenGL backend
- [x] JSON parser, content registry, pack loading, validation
- [x] Brand, input, character, kart, track and item definitions
- [x] Sprite atlas loading with generated placeholder fallback
- [x] Spline track, barriers, curbs, grass surfaces, minimap
- [x] Kart physics: acceleration, braking, steering, grip, drag
- [x] Drift with hop, charge, slide and exit boost
- [x] Kart-vs-kart collision with mass-based push impulse, ram bonus and lateral shove
- [x] Wall collision using kart body radius (wheels clear the barriers)
- [x] Free Battle setup: character, difficulty, track, opponents
- [x] Difficulty scaling for AI pace/aggression (Easy/Normal/Hard)
- [x] Gamepad: A/B, left stick, R1/R2 drift, L1/L2 item, Start pause
- [x] Item activation buffering and held-button activation
- [x] AI racing line, corner speed, overtaking, drift discipline, items
- [x] Mario-Kart-style AI: signed apex, corner-speed plan with braking,
      drafting, projectile avoidance, smarter item use, mistake model,
      rubber-banding
- [x] AI seeks item boxes and boost pads, slows for ice/dirt/grass, picks a
      passing side, follows when a pass is unsafe and defends the inside
- [x] Reverse projectiles, shield threat range, risk/patience personalities
- [x] No player-clone rivals; ghost replay hidden when AI opponents are present
- [x] Two-pass kart separation and clamped collision radii
- [x] Menus, character select, settings, pause, restart, results
- [x] HUD: position, lap, timer, speed, surface, item slot
- [x] Item boxes, bolt projectile, boost, shield, AI item use
- [x] Self-test suite and CTest integration
- [x] README/ARCHITECTURE/TASKS/WORK_LOG/THIRD_PARTY documentation

## Milestone 2 – Content and feel

- [x] AI personalities distinct; checkpoint grid fix removed the extra-lap weaving outlier
- [x] Steering wheel is painted into the character art; no separate animated
      wheel layer is exported or drawn
- [x] Character sprite height is resolution-independent via per-cell
      `frame_scale`, with pivots remapped for scaled frames
- [x] Radius-aware sphere-vs-frustum culling in renderRace; nothing pops at the
      screen edge
- [x] Character mount is a tweak on top of the kart's seat point, so characters
      sit in the kart instead of hovering above it
- [x] Gamepad support with L1/L2 item and R1/R2 drift
- [x] Free Battle character/difficulty/track selection
- [ ] Item icons and models from content (`icon`/`model` fields are parsed but
      the HUD uses a text/asterisk placeholder)
- [ ] More tracks, karts and items in the BFATR pack
- [ ] Real character atlases and kart models
- [x] Audio engine/mixer/director: bus gains, loudness normalisation, smoothing,
      opponent engine pool, cue cooldowns, ducking, persisted volume settings
- [x] Deterministic fixed-step simulation: grid seed derived from config;
      `--determinism-check` confirms bit-identical replays (PASS)
- [x] Drift input buffering (coyote press buffer) for MK8DX-style feel
- [x] Off-track recovery: karts snapped back to centreline when far beyond barriers
- [x] Item-balance telemetry in `--race-debug` (per-item-type use counts)
- [x] Performance/memory report mode (`--perf-report`) for the 3DS budget pass
- [x] Camera drift FOV boost
- [x] Single-player (time trial) races allowed (1 participant)
- [x] Last-seconds replay from multiple angles on the Results screen
- [x] Frustum + occlusion culling (track barriers) in renderRace
- [x] 2D sprite (billboard) depth write so sprites are not overdrawn by
      later sprites/particles that are logically behind them
- [x] Ogg Vorbis music support: vendored `stb_vorbis`, `.ogg`/`.oga` decoding in
      `SDLPlatform::loadSound`, content scanner registers music by file stem,
      real `race_theme.ogg` installed (32 kHz, ~92 s)
- [~] Music playback and remaining SFX assets: race theme plays; menu/results
      themes and most SFX are still silent placeholders or absent
- [ ] Controller remapping UI driven by `input.json`
- [ ] Grand Prix and Story modes (deferred; Free Battle is the current mode)

## Milestone 2.5 – Code analysis and optimization (from CODE_ANALYSIS.md)

- [ ] Precompute track barrier segments; reuse a member draw-order vector;
      binary-search ghost samples (`CODE_ANALYSIS.md` §1.1–1.3)
- [ ] Use radius in occlusion test; tighten NDC margin to ±1.05 (§1.1, §5.1)
- [ ] Cache view-projection and lighting uniforms in GLRenderer (§1.4)
- [ ] Move magic numbers (item buffer, hold threshold, off-track snap, camera
      constants) to named constants / config (§4.2)
- [ ] Make audio directory loading platform-neutral; write ghosts to user data
      dir (§4.5, §4.6)
- [ ] Separate visual RNG from sim RNG to protect determinism (§4.7)
- [ ] Reserve vectors: `ghostRecording_`, particles, events (§1.3, §1.6)

## Milestone 3 – Nintendo 3DS

- [x] `Platforms/Nintendo3DS` ctru platform implementation
- [x] Citro3D renderer implementation (meshes, textures, UI, billboards)
- [x] 3DS main + content root
- [~] Performance/memory budget pass: `--perf-report` measures struct sizes,
      pool capacities and step timing (0.04 ms/step on PC); 3DS backend still pending
- [x] Build and run in Azahar (hardware still untested)
- [x] Fix striped/corrupted 3DS display: single-buffer the top screen, use
      `C3D_FRAME_SYNCDRAW`, skip frames when `C3D_FrameBegin` fails
- [x] Fix 3D world render: correct `C3D_FVec` field-order transpose in `toC3D`,
      `model * viewProj_` row-vector order, PICA depth remap and `GPU_GEQUAL`
- [x] Verify tex3ds texture swizzle byte-for-byte and preserve it
- [x] 3DS input: R/ZR drift, L/ZL item, A/B confirm/back derived from held-state
      transitions instead of `hidKeysDown()` (user-confirmed working in Azahar)
- [x] Device-aware UI glyph hints (`Debug`/`Restart`) so 3DS menus show A/B/X/Y
- [~] Reduce first-seconds FPS stalls: removed load-time audio resampling and
      added mixer-side `rateScale`; remaining `SDL_LoadWAV` read cost unresolved
- [x] 3DS Ogg music decode no longer blocks the main loop (music skipped on 3DS);
      race start gated on `audioLoaded_`
- [x] 3DS character billboards no longer depth-occluded (mount raised to 0.1)
- [~] 3DS in-game FPS still low during an 8-racer race; per-object culling disabled
      and `tan(fovY/2)` cached to reduce ARM9 cost
- [x] 3DS queues Ogg music alongside deferred SFX so the race theme is decoded
      after the menu is presented
- [~] Verify billboard/sprite V orientation on 3DS
- [ ] Remove/guard debug framebuffer dumps and diagnostic logs; clean
      `Build3DS/analysis`, `Build3DS/azahar-test`, `Build3DS/video-check`

## Milestone 3.5 – Modes

- [ ] Grand Prix (cups, points, standings)
- [ ] Story mode
- [ ] Unlockables/progression

## Milestone 4 – Productisation

- [ ] Save/profile data and settings persistence
- [ ] Full race options (laps, opponents, difficulty)
- [ ] Packaging and installer
- [ ] Localisation
- [ ] Automated screenshot/regression tests
