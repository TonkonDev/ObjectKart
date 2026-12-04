# Code analysis — unoptimized code and improvements

Date: 2026-12-03. Scope: `Engine/`, `Game/`, `Platforms/PC/`. No code changed by this document;
it records findings for future work. Ranked roughly by impact.

## 1. Hot-path / per-frame inefficiencies

### 1.1 Occlusion culling is O(objects × segments × 2) with no spatial index
`GameApp::renderRace` builds an `inView` lambda that, for every candidate, loops
over **all** track samples and both barrier sides doing segment/segment
intersection in XZ. With ~200 samples and 8 karts + 10 boxes + projectiles + ghost
this is thousands of intersection tests per frame, all on the CPU, every frame.
The `radius` parameter is ignored (`(void)radius`), so the test is purely a
point test and can cull objects whose centre is occluded but whose extent is
visible (or vice-versa).

Improvements:
- Precompute the barrier segment list once per track (it never changes at
  runtime) instead of re-deriving `samples[i].position + right*bw` each call.
- Add an early-out: if `objDistSq` is tiny (object close to camera) skip
  occlusion; if the object is behind the camera frustum, skip.
- Replace the linear scan with a spatial structure (grid or BVH over barrier
  segments) or at least a bounding-box early reject.
- Make the test use the passed `radius` (sphere vs. segment distance).
- Cache `viewProj` (already done) — keep it.

### 1.2 Linear ghost-sample lookup every frame
`renderRace` and `updateReplayCamera` both do
`while (idx + 1 < size && samples[idx+1].time <= t) ++idx;`. Ghost recordings
grow to thousands of samples; this is O(n) per frame per consumer. Use
`std::lower_bound` on the time key (O(log n)).

### 1.3 Per-frame allocations in the render path
- `std::vector<size_t> order;` is allocated every frame in `renderRace` for
  character sorting. Reuse a member vector (`characterDrawOrder_`) and
  `clear()` it.
- `std::vector<Particle>` growth inside `ParticleSystem::emit` (called many
  times per event) may reallocate; reserve a capacity up front.
- `ghostRecording_.push_back` every fixed step grows unbounded without
  `reserve`; reserve based on `laps * trackLength / (speed * dt)`.

### 1.4 Renderer uploads constant uniforms per draw call
`GLRenderer::drawMesh` re-uploads sun direction/colour/ambient (identical
constants) and recomputes `view_ * projection_` on every mesh draw. Cache the
view-projection matrix in `setCamera` and upload the lighting uniforms once per
frame (or bake them into the shader as constants). Also `createMesh` handles are
monotonically increasing even after `destroyMesh`; slots are never reused, so
long-running sessions leak handle space (not memory, but messy).

### 1.5 Character far-to-near sort recomputes distances in the comparator
The sort comparator calls `lengthSq(pa - camera_.eye)` for both operands on
every comparison. Precompute a small array of squared distances and sort indices
by it (or use `std::sort` with a cached key). Also the sort ignores the replay
player-position override, so during replay the player kart's character may sort
by the stale body position.

### 1.6 Event vector and racer vector churn
`Race::events()` returns a const ref (good), but `emitRaceEffects` re-fetches
`race_->racers()` several times and iterates the racer list 3+ times per frame
(player effects, rival effects, flames). Hoist `racers` and `playerIndex` once.
`clearEvents()` is called at the end of `emitRaceEffects` — fine, but the
events vector is not reserved; reserve a small capacity in `setup`.

## 2. Simulation / gameplay

### 2.1 AI scans the whole track for the racing line each step
`aiInput` walks forward samples to compute signed curvature and corner speed.
It likely re-scans from scratch each step. Cache the nearest sample index per
racer (updated incrementally) and limit the lookahead window. Also the
braking-distance profile recomputes `sqrt` per candidate; could be tabled.

### 2.2 Rubber-banding and drafting use O(n²) pairwise checks
Drafting/overtaking iterate all racers to find the nearest ahead. With 8 karts
this is trivial, but it scales poorly and runs every AI step (60 Hz × 8). Fine
for now; note for 3DS if kart count grows.

### 2.4 AI awareness of item boxes, boost pads and surfaces (implemented)
`Race::aiInput` now plans around the world, not just curvature:
- **Item boxes:** while holding no item, the AI scores active boxes ahead
  (arc + lateral cost, a stable left/right personality bias) and blends its
  lane toward the best one. It reduces the detour through sharp corners.
- **Boost pads:** on a straight section it lines up with the next pad inside
  ~55 m, weighted by risk tolerance.
- **Ice/dirt/grass:** the intended racing line is probed ahead and the safe
  speed is scaled down (ice 0.74, dirt 0.84, grass 0.55, curb 0.96). When a
  dirt/ice patch only covers part of the road, the AI steps to the nearest dry
  lane instead of crossing it.
- **Rivals:** the AI chooses a passing side, waits when the gap is too small,
  follows at a safe distance when it cannot pass, and drifts toward a
  challenger's side to defend without swerving across the road.
- **Items:** `aiWantsItem` now picks a forward or rear target, fires a
  projectile backwards at a closing rival, saves/uses boosts by straightness
  and risk, and pops shields based on threat range and patience.
- **Personalities:** `aiRisk` and `aiPatience` are derived from each
  character's skill/aggression plus deterministic variation and feed passing,
  boost-pad and item decisions.

Remaining gaps: the track format has no shortcut metadata, so the AI cannot
choose alternative routes; there is no debug overlay for AI state/targets.
Both would need new content/UI work rather than a small AI change.

### 2.3 `KartController::step` uses `std::fabs`/`std::sin`/`std::cos` heavily
Per-step trig in the physics hot loop (steering, drift, surface queries). Could
cache sin/cos of yaw where reused; minor but measurable on 3DS. Also
`surfaceFor` does a track query each step — fine.

### 2.4 Determinism relies on `std::vector` iteration order
Fine as long as no unordered containers are introduced. Note: keep this
invariant when adding features (e.g. item box selection).

## 3. Memory / 3DS budget

### 3.1 Struct sizes
`--perf-report`: KartBody 144 B, Racer 432 B. For 8 karts fine, but Racer
carries ~30 floats of AI state. Consider grouping AI state into a separate
struct allocated only for AI racers (player has no AI state), saving ~120 B per
player. Also `KartPhysicsDef` is stored per racer; could be a shared pointer to
the kart def.

### 3.2 Particle / skid pools
160 particles and 900 skid segments are fixed caps — good. But `SkidMarks::trackWheel`
is called for every wheel every frame even when not sliding (it then breaks the
trail). Guard with a sliding flag first to avoid work.

### 3.3 Texture handles and mesh handles
`std::vector` growth; reserve based on content count at load time.

### 3.4 Ghost recording stores full Vec3 + f32 per sample
~16 B × ~3600 samples ≈ 58 KB per ghost. Fine for PC; for 3DS consider
quantising position to i16 relative to track centreline.

## 4. Code quality / maintainability

### 4.1 `renderRace` is ~160 lines and mixes culling, drawing, and sorting
Extract `isVisible(pos, radius)` and a `drawKarts`/`drawCharacters` helper. The
occlusion lambda defined inside the function makes it hard to test in isolation.

### 4.2 Magic numbers scattered in GameApp
Camera distances, effect counts, particle lifetimes, thresholds (0.35 s item
buffer, 1.0 s hold, 3 m off-track snap) are inline. Move to named constants
or, better, to JSON/config so they can be tuned without recompiling.

### 4.3 `updateSettings` case 8/9 use `input.confirmPressed || input.leftPressed || ...`
for resolution/fullscreen, firing on any navigation key. This can apply settings
unintentionally when the user is just moving the cursor. Guard on
`confirmPressed` only (or a dedicated "apply" edge).

### 4.4 `saveSettings` uses a fixed 640-byte buffer
If the JSON grows (more settings), it will be truncated silently. Use a
`std::string` + `snprintf` into a resized buffer, or a small JSON builder.

### 4.5 `loadWavsInDir` is Windows-only (`#ifdef _WIN32`)
No fallback for other platforms; the 3DS/other targets cannot load audio. Move
directory walking into `FileIO` (platform-neutral) or guard with a portable
implementation.

### 4.6 `ghostPathForTrack` writes next to the executable
On a read-only install location (e.g. Program Files) this fails silently. Use
the user data directory (`%APPDATA%`/`~/.local/share`) and create it if missing.

### 4.7 `random01()` is an LCG mutating `rngState_`
Used for both gameplay-irrelevant visuals and (possibly) determinism-sensitive
paths. Keep visual RNG separate from sim RNG to protect determinism.

### 4.8 `updateReplayCamera` recomputes aspect ratio and calls `setPerspective`
every frame even when nothing changed. Minor.

### 4.9 `emitRaceEffects` allocates `Particle p` on the stack and copies into
the system each emit. Fine, but the many `random01()` calls per particle could
be batched.

## 5. Correctness / robustness (worth fixing alongside perf work)

### 5.1 Occlusion test uses `samples` from `track.samples()`
If the track has fewer than 2 samples the loop body never runs (fine), but the
frustum test uses NDC with a 1.35 margin which is larger than the clip volume
(±1). This lets off-screen objects (just outside the screen) still be drawn.
Tighten to ±1.0 (or ±1.05 for a small margin) to actually cull.

### 5.2 Replay ends by resetting `replayTime_` to `finishTime - 5`
when it exceeds finish time, which can cause the replay to jump backward. The
"skip to leaderboard" path sets `replayActive_ = false` only when
`replayAngleIndex_ == 0`; if the user skips mid-angle it advances one angle
instead of ending. The current skip handling in `updateResults` should be
double-checked against this.

### 5.3 `inView` ignores `radius` and uses a point test
See 1.1. Also the NDC z-test uses ±1.05 which is slightly loose.

### 5.4 `updateRace` records a ghost sample every frame unconditionally
Even during countdown/pause? It checks `race_` only. During pause, `updateRace`
returns early before recording, so OK. But during results (state already
Results) it is no longer called. Fine.

### 5.5 `startRace` does not validate `trackIndex_` against empty tracks before
accessing `content_.tracks()[trackIndex_]` in the ghost-loading block
(it is clamped earlier, but if tracks became empty mid-session this would
crash). Low risk.

## 6. Not yet implemented (tracked elsewhere)

Music playback, remaining SFX assets, 3DS backend, Grand Prix/story modes,
controller remapping, item icons/models. See TASKS.md.

## Suggested priority order

1. Precompute barrier segments + binary-search ghost lookup + reuse `order`
   vector (cheap, measurable, no behaviour change).
2. Tighten frustum margin and use radius in occlusion (correctness + fewer
   draw calls).
3. Cache viewProj and lighting uniforms in GLRenderer (fewer GL calls).
4. Reserve vectors (ghostRecording_, particles, events) and incremental AI
   sample index.
5. Move magic numbers to constants/config.
6. Platform-neutral audio file loading + user-data ghost path (portability).

Nothing here has been implemented yet; this document is analysis only.
