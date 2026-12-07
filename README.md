# ObjectKart Engine

A C++17 kart-racer foundation with fully external JSON content. It ships a
playable Windows vertical slice ("Sunset Loop") built on SDL2 and OpenGL, plus a
Nintendo 3DS backend that reuses the same gameplay, content and platform-neutral
renderer interface through a Citro3D (PICA200) hardware renderer.

No show-specific data is compiled into the engine. Characters, karts, tracks and
items are loaded from `Content/` at runtime, and missing art falls back to
generated placeholder sprites instead of crashing.

## Status

| Area | State |
| --- | --- |
| Windows build (SDL2 + OpenGL) | Working |
| Fixed 60 Hz simulation | Working |
| Content registry + validation | Working |
| Karts, drift/hop/boost, barriers, kart-vs-kart push | Working |
| AI opponents (racing line, drift, items, rubber-band) | Working, tuning ongoing |
| Item boxes, bolt / boost / shield | Working |
| HUD, minimap, menus, pause, results | Working |
| Nintendo 3DS backend (Citro3D) | Builds to `.3dsx`; boots and renders menus and full 3D races in Azahar, hardware untested |
| Audio (engine/mixer/settings) | Race theme music works (Ogg Vorbis); other themes/cues still placeholders |
| Real art assets, save data | Not started |

## Build

Requirements: CMake 3.20+, a C++17 compiler, and the vendored SDL2 development
files in `third_party/SDL2/x86_64-w64-mingw32` (already present).

The reference Windows toolchain is MinGW-w64 GCC 8.1 from Code::Blocks:

```sh
cmake -S . -B Build -G "MinGW Makefiles" \
  -DCMAKE_CXX_COMPILER=D:/Soft/CodeBlocks/MinGW/bin/g++.exe \
  -DCMAKE_MAKE_PROGRAM=D:/Soft/CodeBlocks/MinGW/bin/mingw32-make.exe \
  -DCMAKE_BUILD_TYPE=Release
cmake --build Build -j 4
```

The build copies `SDL2.dll` and the current `Content/` tree next to the
executable.

### Nintendo 3DS

Requirements: devkitPro with `devkitARM`, `libctru`, `citro3d`, and the 3DS SDL2
port (`pacman -S 3ds-sdl2`). The project supplies its own CMake toolchain so it
works from a normal Windows shell, not only MSYS2.

```sh
cmake -S . -B Build3DS -G "MinGW Makefiles" \
  -DCMAKE_TOOLCHAIN_FILE=Platforms/Nintendo3DS/toolchain.cmake \
  -DCMAKE_MAKE_PROGRAM=D:/Soft/CodeBlocks/MinGW/bin/mingw32-make.exe \
  -DCMAKE_BUILD_TYPE=Release
cmake --build Build3DS -j 4
```

Output: `Build3DS/Platforms/Nintendo3DS/ObjectKart3DS.3dsx`. `Content/` is
embedded as ROMFS, so copying the single `.3dsx` to the SD card is enough.

3DS controls: A accelerate/confirm, B brake/back, circle pad or D-pad steer,
R/ZR drift, L/ZL item, Y look behind, Start pause, Select restart, X debug.
Menus and HUD hints use device-specific glyphs (A/B/X/Y) instead of keyboard
key names, so confirm, back, overlay and restart are labelled correctly.

### Web (WebAssembly)

Requirements: an installed Emscripten SDK with `emcc` on `PATH` (or `EMCC`
pointing at it). The build emits WebGL2 + WebAssembly and preloads `Content/`
into the page's virtual filesystem, so the site is fully static and needs no
server-side code.

```sh
Platforms/Web/build_web.sh
python -m http.server 8000 --directory docs
```

Output lands in `docs/`, which is the GitHub Pages root (`.nojekyll` included so
Jekyll leaves the `.wasm`/`.data` payloads alone). Serve it over HTTP rather
than opening `index.html` directly: browsers refuse WebAssembly and data files
loaded from `file://`.

The web build is a port of the desktop build, sharing gameplay, content and the
`Renderer` interface; `Platforms/PC/GLRenderer.cpp` carries GLSL ES 3.00 shader
variants for WebGL2. Controls are auto-detected: keyboard and gamepads behave
exactly as on PC, and on a touch screen an on-screen pad appears with a steering
pad on the left and accelerate/brake/drift/item on the right, plus pause and
fullscreen buttons.

Audio is loaded one sound per frame after the menu appears. Load-time resampling
was removed: WAVs are decoded at their native rate and the mixer scales playback
with `SoundBuffer::rateScale`. This cut the worst startup stalls from roughly
870–1100 ms to 400–500 ms per early frame; the remaining `SDL_LoadWAV` read cost
is still being worked on.

## Run

```sh
Build/ObjectKart.exe
```

Useful non-interactive modes:

```sh
Build/ObjectKart.exe --validate-content
Build/ObjectKart.exe --headless-race
Build/ObjectKart.exe --smoke-test
Build/ObjectKart.exe --screenshot frame.png 240
Build/ObjectKart.exe --determinism-check
Build/ObjectKart.exe --perf-report
Build/ObjectKart.exe --race-debug
```

`--screenshot` renders the race for N frames, writes a PNG and prints camera /
racer diagnostics.

## Controls

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Accelerate | W / Up | A |
| Brake / reverse | S / Down | B |
| Steer | A / D or Left / Right | Left stick |
| Drift (hop on press, hold to slide) | Space / Left Shift | R1 / R2 |
| Use item | E | L1 / L2 |
| Pause | Esc | Start |
| Restart race | R | - |
| Debug overlay | F1 | - |

Steering stays camera-consistent even when rolling backwards, and analog stick
input only applies outside its deadzone when the keyboard is not steering.
Item presses are buffered for 0.35 s and holding the item button also activates
an item as soon as one is available, so activation cannot be lost on a frame
boundary.

Drifting is directional: press drift while steering to lock the drift side, then
hold it through the corner. Steering the opposite way cancels the drift without
a boost; releasing a charged drift after 0.75 s fires the exit boost. Charge is
capped at 1.5 s, so drifts cannot be farmed indefinitely.

## Free Battle

`FREE BATTLE` opens a setup screen where you choose:

* character (and therefore kart);
* difficulty — Easy (0.90x AI pace), Normal (1.0x) or Hard (1.08x, more
  aggressive cornering);
* track;
* number of opponents and laps (laps come from Settings).

Confirm with Enter/A to start. `QUICK RACE` on the main menu starts immediately
with the current selection. Grand Prix and Story modes are future work; the
current menu is Free Battle only.

## Content layout

```text
Content/
  Base/
    brand.json        # title/subtitle shown by the app
    input.json        # default key bindings
    packs.json        # optional list for packs outside Content/Packs
  Packs/BFATR/
    manifest.json     # pack metadata; definition lists are optional
    Characters/<id>/<id>.json  # sprites, emotions, mount point, AI traits
    Karts/<id>/<id>.json       # physics, collision, wheel anchors, colours
    Tracks/<id>/<id>.json      # centreline, width, laps, colours
    Items/<id>/<id>.json       # behaviour: projectile | boost | shield
    Sounds/*.ogg              # sound effects (Ogg Vorbis, mono 44.1 kHz)
```

Every folder directly under `Content/Packs/` with a `manifest.json` is loaded
automatically. JSON files under its `Characters/`, `Karts/`, `Tracks/` and
`Items/` folders are discovered recursively too, so adding a definition does
not require editing the manifest. Manifest lists still work for custom folder
layouts and load first.

```text
    Music/*.ogg               # music themes (Ogg Vorbis)
```

Music is **Ogg Vorbis** and effects are **WAV**. Drop themes into
`Content/Packs/<id>/Music/` named after the id `playMusic()` asks for (for
example `race_theme.ogg`); the loader registers them by file stem. Ogg decoding
uses the vendored public-domain `stb_vorbis.c` on both PC and 3DS, at the file's
native rate with mixer-side rate conversion.

The kart's `character_mount` is its seat point. A character's optional `mount`
is a small tweak applied on top of it (default `[0, 0, 0.1]`), and the sprite's
pivot is placed there, so characters sit in the kart instead of hovering above
the seat; raise it only for art whose pivot is not its seat contact.

The steering wheel is painted into the character art: there is no separate
animated wheel layer, and the sprite sheet is one body row plus one row per
emotion. `ObjectKartSDK/` exports `"wheel"`-less sheets with `"wheel"` omitted
entirely.

The manifest lists which character, kart, track and item files belong to the
pack. `Tools/generate_placeholder_content.py` regenerates the placeholder pack.
`ObjectKartContentValidator` (also run by `ctest`) checks that the content loads
without errors.

## Character sprites

A character sheet is 16 view directions x 4 emotions (Normal, Happy, Surprised,
Angry, Scared — five emotion rows), with frames packed back to back so a
character with only Normal art costs one row. Frames take the size of the largest
source image and each sprite is bottom-centred in its frame, so the feet stay on
one line.

Source art may be authored at different pixel sizes (for example 2000 px and 125 px
in the same sheet). The engine never resamples the art; instead the pack records a
per-cell `sprites.frame_scale` entry and the engine multiplies the billboard by it,
so every direction is drawn at the authored `height` rather than a size
proportional to its pixel resolution. The pivot is remapped for scaled frames, so
the feet stay on the ground point. Export warns when any sprite is smaller than
the frame.

## Item system

Ten spinning item boxes are placed around the track; touching one while empty
grants the next item in rotation and the box respawns after six seconds.

* **Boost canister** – applies its `duration` as a speed boost.
* **Shield shell** – protects for `duration` seconds and absorbs bolt hits.
* **Forward bolt** – fires a projectile forward at item `speed`; the first kart
  hit loses most of its speed unless shielded.

The player uses the held item with E; the HUD shows the item name and shield
state. AI racers fire bolts at rivals ahead, boost on straights and raise
shields when threatened.

## Character Sprite SDK

`ObjectKartSDK/` is a standalone C++/SDL2/Dear ImGui editor for **characters**:
16 viewing directions x 5 emotions imported as 64 independent images. It covers
the radial direction selector, individual and bulk import, pivot/alignment
editing, a 3D billboard preview, validation, the character's AI personality
(`ai_skill` / `ai_aggression`, the same fields and ranges the engine reads), and
export of a game-ready pack (one sprite sheet plus a manifest, installed into
`Content/Packs` from the editor) that the game's content loader reads directly,
and that `ok::CharacterSpriteSet` (`ObjectKartSDK/runtime`) can load too. Kart physics, tracks, items
and audio remain outside the SDK.

Build and usage: see `ObjectKartSDK/README.md`. Run with `ObjectKartSDK/Open SDK.bat`
after building (or in the editor, `ObjectKartSDK/Build/CharacterSDK.exe`).

## Tests

```sh
Build/ObjectKartTests.exe Content
cd Build && ctest --output-on-failure
```

The suite covers math, JSON, content parsing/fallbacks, track queries, kart
physics (including drift hop, air time, landing, direction lock and
counter-steer cancellation), race completion, difficulty scaling, and item
pickup/use. Current result: 500 checks, 0 failures; 3/3 CTest targets pass.

## Known limitations

* The 3DS build was tested in the Azahar emulator (menu, full 3D race render,
  audio and input), but not on physical hardware.
* On 3DS, `SDL_LoadWAV` still stalls the first seconds of play (roughly 400–500 ms
  on the worst early frames) even after removing load-time resampling. Race start is
  gated on audio readiness so a race cannot begin mid-load.
* Music (Ogg Vorbis) is disabled on 3DS: decoding the 92 s race theme in one frame
  blocked the main loop and dropped the frame rate to 0. Re-enabling needs an
  incremental/streaming decoder. PC plays the race theme normally.
* In-game frame rate on 3DS is still low during an 8-racer race; per-object
  frustum culling is disabled there to save ARM9 cycles, and `tan(fovY/2)` is cached.
* 3D sprite/billboard texture V orientation has not been verified on 3DS.
* Character billboards were depth-occluded on 3DS (only the eyes showed); fixed by
  raising the character mount slightly so sprites clear the kart mesh.
* Debug framebuffer dumps and diagnostic logs remain in the 3DS renderer; see
  `NINTENDO3DS_PORT_STATUS.md` for the cleanup list.
* The 3DS renderer uses Citro3D. Meshes are transformed and lit by a PICA200
  vertex shader; billboards and UI still use the CPU projection path.
* All art and audio are placeholders. Character atlases are generated if PNGs
  are missing.
* AI is much improved (signed apex, corner-speed plan, drafting, smarter item
  use, mistake model, rubber-band) but still being tuned: the field spreads
  about 6 s over a 3-lap race and one personality can still weave slightly.
* No runtime settings file, controller remapping UI, or save data.
* Placeholder character atlases reserve one spare sheet row that is never
  painted; it is harmless but wastes a little texture space.
