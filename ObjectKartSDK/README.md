# ObjectKart SDK

A modern-C++ (C++17) desktop editor for **characters and content packs** for the
ObjectKart engine. The character workspace handles 64 directional images per
character, alignment, a 3D billboard preview, the character's **AI personality**
values and a clean exported package. The separate **Pack Editor** window creates
and edits `manifest.json` files, optional pack icons/covers and descriptions,
dependencies, and the character/kart/track/item lists — including packs already
under `Content/Packs` or `Content/Mods`.

```
+----------------------------------------------------------------------+
| Pack Editor  New  Open  Save  Save As  Export  Undo  Redo  Validate  42/64 |
+---------------------+-----------------------------+------------------+
| Normal 16/16        | [3D Preview] [2D Inspector] | [Sprite][AI] tabs|
| Happy  12/16        |                             | Normal - 04      |
| Scared  8/16        |      (camera-facing         | 128 x 192 px     |
| Sad   16/16         |       billboard, grid,      | [Import] [Remove]|
|                     |       ground, shadow)       | Pivot X/Y        |
|    16-direction     |                             | [Copy] [Paste]   |
|    radial selector  |  azimuth 90.0 -> sprite 04  | [Make default]   |
|                     |  Auto rotate | Reset camera | Bulk import      |
+---------------------+-----------------------------+------------------+
| Ready | 52/64 sprites | 0 errors, 3 warnings                        |
+----------------------------------------------------------------------+
```

## Build

Requirements: CMake 3.20+, a C++17 compiler, and the SDL2 package already
vendored at `third_party/SDL2/x86_64-w64-mingw32` in the repository root.
Dear ImGui and nlohmann/json live in `ObjectKartSDK/third_party`; if they are
missing run:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ObjectKartSDK/Tools/fetch_dependencies.ps1
```

Configure and build (reference toolchain is the same MinGW used by the game):

```sh
cmake -S ObjectKartSDK -B ObjectKartSDK/Build -G "MinGW Makefiles" \
  -DCMAKE_CXX_COMPILER=D:/Soft/CodeBlocks/MinGW/bin/g++.exe \
  -DCMAKE_MAKE_PROGRAM=D:/Soft/CodeBlocks/MinGW/bin/mingw32-make.exe \
  -DCMAKE_BUILD_TYPE=Release
cmake --build ObjectKartSDK/Build -j 4
```

Outputs:

* `ObjectKartSDK/Build/CharacterSDK.exe` — the editor (SDL2.dll is copied next to it)
* `ObjectKartSDK/Build/CharacterSDKTests.exe` — headless verification

Run the editor with `Open SDK.bat`, or run the tests:

```sh
cd ObjectKartSDK/Build && ctest --output-on-failure
```

## The five-minute workflow

1. **New** — give the character a name and a folder id. Only sprite metadata is
   stored.
2. Pick an **emotion** (Normal / Happy / Scared / Sad).
3. Click one of the 16 positions on the **radial selector** (Front at 12 o'clock,
   clockwise).
4. **Import** a PNG/TGA/BMP/JPEG. Double-clicking an empty position or dropping
   a file onto it does the same thing.
5. Drag on the 3D preview to orbit; the billboard shows the sprite for the
   current camera angle. Adjust the pivot in the **2D Inspector** if the feet do
   not sit on the ground line. Fill in **Character** (name, description, icon)
   and the **Personality & AI** tab, then **Save** and **Export**. Export writes
   one game pack with a single sprite sheet.

## Pack editor

Click **Pack Editor** in the toolbar to open the pack workspace. It is a separate
top-level window; the character workspace stays open behind it.

* Every pack with a `manifest.json` under `Content/Packs` or `Content/Mods` is
  listed (the editor finds the game's `Content` the same way the rest of the SDK
  does). **Open folder...** also opens a pack outside the game content tree.
* **New pack...** asks for a name, folder id and parent folder, creates the pack
  folder and writes `manifest.json`.
* Settings: id, display name, version, game version, author, description,
  dependencies, sounds folder and music folder.
* Optional **pack icon** and **pack cover** images are copied into the pack,
  previewed, and can be removed again. They are ordinary PNG/TGA/BMP/JPEG files;
  no re-encoding is performed.
* Content lists are one relative path per line for characters, karts, tracks and
  items. JSON files dropped into the standard folders are discovered
  automatically. A character row has **Edit** and **Remove** buttons, so existing
  engine characters can be opened directly from a pack.
* **Add current character to pack** exports the open character into the selected
  pack. If the character was opened from that pack, the export writes back to the
  same character JSON and atlas instead of creating a sanitised duplicate.
* Unknown `manifest.json` fields are preserved when saving, so a pack made by a
  newer editor (or by hand) is not flattened by an older SDK. Exporting a single
  character also merges into the existing manifest and never erases the pack's
  tracks, items, karts or description.

Editing an existing engine character imports its atlas into
`<pack>/.sdk/<character>/` as an ordinary SDK project. The importer splits the
body frames into `normal` and composites every other emotion over the body, so
the result can be edited direction by direction. Export writes the edited frames
back to the original pack path and atlas file name while keeping the character's
id, kart, icon and description.

## Kart editor

Click **Kart Editor** in the toolbar. The window lists every `kart.json` under
`Content/Packs` and can also open a file outside the content tree.

* **New kart...** asks for a save location and writes a complete starter JSON.
* **Save** writes the open file; **Save As...** writes a copy; **Reload** reads
  the file again from disk.
* Edit `id`, `display_name`, `description`, `visual_scale`, `model`,
  `body_color`, `accent_color`, `character_mount`, collision extents and radius,
  wheel positions and physics values. These are the same fields the engine reads.
* The 3D preview shows a red body box, the full collision box, the four wheels,
  the green seat point and the open character billboard on the seat. Drag to
  orbit and use the mouse wheel to zoom. It also reports whether the `model` file
  exists next to the kart JSON.

The preview uses a box proxy for the body. The game still draws the exported
`kart_model.obj`.

## Direction numbering

Index 0 is **Front** and the numbering advances clockwise in 22.5-degree steps.
The mapping is written into every `character.json` so it can never drift:

| Index | Name | Degrees | Index | Name | Degrees |
| --- | --- | --- | --- | --- | --- |
| 00 | Front | 0.0 | 08 | Back | 180.0 |
| 01 | Front-right | 22.5 | 09 | Back-left | 202.5 |
| 02 | Front-right | 45.0 | 10 | Back-left | 225.0 |
| 03 | Front-right | 67.5 | 11 | Back-left | 247.5 |
| 04 | Right | 90.0 | 12 | Left | 270.0 |
| 05 | Back-right | 112.5 | 13 | Front-left | 292.5 |
| 06 | Back-right | 135.0 | 14 | Front-left | 315.0 |
| 07 | Back-right | 157.5 | 15 | Front-left | 337.5 |

The 3D preview selects `round(azimuth / 22.5) % 16`, where the azimuth is
measured from the character's front axis and grows toward its right. **An engine
whose positive yaw turns the other way must negate the yaw before the lookup**,
rather than renumbering the exported files. `directionForAzimuth()` in
`src/core/Character.cpp` is the single place that knows this rule.

## What the editor guarantees about your images

* Each image is copied **byte for byte** into the project; the source file is
  never written to. `tests/SelfTest.cpp` compares source and copy byte-for-byte
  and compares decoded RGBA (including transparent pixels).
* No resizing, cropping, trimming, re-encoding or alpha removal. Different
  directions may have different sizes; the preview uses each image's own aspect
  ratio and validation only *warns* about mixed sizes.
* Zooming, panning and pivot editing change metadata only, never pixels.
* Thumbnails are GPU textures decoded on demand; the project `cache/` folder is
  never exported and can be deleted at any time.

## Bulk import

**Import 16 images** — pick any number of files for the selected emotion. Each
file is placed in the mapping window; a direction is suggested from the name,
and every assignment can be changed before confirming.

**Import character folder** — pick a folder (one level of subfolders is
scanned). Recommended names:

```
normal_00.png ... normal_15.png
happy_00.png  ... happy_15.png
scared_00.png ... scared_15.png
sad_00.png    ... sad_15.png
```

`00_normal.png`, `Happy-7.tga` and `sad 15.jpg` are also understood; the
extension is matched case-insensitively. The mapping window reports detected
files, unrecognised names, unsupported formats, duplicates, empty directions and
sprites that would be replaced. Import is blocked while duplicates exist, and
nothing is written until **Import** is pressed. Bulk import is a single undo
step.

## Project format

```
Characters/ExampleCharacter/
    character.json
    sprites/
        normal/normal_00.png ... normal_15.png
        happy/happy_00.png   ... happy_15.png
        scared/...  sad/...
    cache/thumbnails/        (optional, never exported)
```

`character.json` holds sprite data only:

```json
{
  "schema_version": 1,
  "id": "example_character",
  "name": "Example Character",
  "description": "Shown on the race setup screen.",
  "icon": "icon.png",
  "height": 1.15,
  "ai_skill": 0.98,
  "ai_aggression": 1.15,
  "default_pivot": { "u": 0.5, "v": 1.0 },
  "directions": [
    { "index": 0, "name": "Front", "degrees": 0.0 },
    { "index": 1, "name": "Front-right", "degrees": 22.5 }
  ],
  "sprites": {
    "normal": [
      { "index": 0, "file": "sprites/normal/normal_00.png",
        "width": 128, "height": 192,
        "pivot": { "u": 0.5, "v": 1.0 }, "pivot_override": false }
    ],
    "happy": []
  }
}
```

Paths are relative, so a character folder can be moved or copied anywhere.
Incomplete characters save and reopen normally; only `id` is required.

### Pivot coordinates

Normalised image coordinates with the origin at the **top-left** of the original
image: `u` grows to the right, `v` grows downward. The default bottom-centre
pivot is therefore `(0.5, 1.0)`. One shared default applies to every sprite and
each slot can override it. Nothing is baked into the image data.

## Personality and AI

The **Personality & AI** tab in the right panel authors how computer-controlled
racers using this character drive. The player's own kart is never scaled by
these values. They are written with the engine's own field names, so an exported
character is directly usable by `CharacterDef`.

| Field | Range | Effect in the engine |
| --- | --- | --- |
| `ai_skill` | 0.75 – 1.05 | AI top speed × `1 - (1 - skill) * 0.55` and acceleration × `1 - (1 - skill) * 0.40` |
| `ai_aggression` | 0.70 – 1.30 | AI steering gain, corner speed allowance (`0.99 + 0.03 * aggression`) and the risk/patience balance |

Both default to `1.0`. The panel shows the resulting multipliers underneath each
slider, offers Rookie / Balanced / Aggressive / Champion presets, and everything
is undoable with Ctrl+Z. Values outside the engine range are clamped when a
character is loaded (with a warning) and reported by validation, so the editor
never stores something the game would silently change.

## Exporting a game pack

**Export** does not write one file per direction. It writes a pack the ObjectKart
content loader reads directly:

```
<chosen folder>/<pack id>/
    manifest.json
    Characters/<id>/<id>.json
    Characters/<id>/<id>_atlas.png
    Characters/<id>/icon.png        (only when an icon is set)
```

Cells are packed back to back, so missing emotions cost nothing: a character
with only Normal art becomes one row of 16 frames instead of four rows with
three empty ones. Frames take the size of the largest source image and each
sprite is bottom-centred in its frame, so the feet stay on one line. A direction
an emotion does not have reuses the nearest frame that emotion does have, which
is how the engine still gets a full 16-view set without extra sheet space.

Sprites are never resampled, so a direction authored at a different pixel size
(mixing 2000 px and 125 px art, for example) sits smaller inside its frame. The
pack records a per-frame `sprites.frame_scale` entry for exactly that case: the
engine multiplies the frame's billboard by it, so every direction is drawn at
the authored `height` and never at a size proportional to the image's pixel
resolution. The pivot is remapped for scaled frames, so the feet stay on the
ground point. Export warns when any sprite is smaller than the frame.

The engine JSON uses the engine's own field names (`display_name`,
`description`, `icon`, `height`, `ai_skill`, `ai_aggression`,
`sprites.atlas_file`, ...), so nothing has to be converted by hand.

**Size** comes from the character's world height (Character tab, or the Height
slider under the 3D preview), exported as `"height"`. That is the height the
game draws the sprite at, and the preview uses the same number, so what you see
is what the kart will be carrying. The game puts the sprite's pivot (bottom
centre by default) on the kart's seat point, so the character sits in the kart
rather than floating above it. The amber wireframe box in the preview is a
kart body — 1.6 x 2.5 m and 1.0 m tall — as a yardstick for that height.

**No steering wheel is exported.** The steering wheel is painted into the
character art and stays static with it, so the sheet has no wheel frame at all
and the engine draws no separate animated wheel layer on top.

**Install into game Content/Packs** (on by default when a game build is found)
writes the pack to `<game>/Content/Packs/<pack id>`. Packs there are detected
automatically, so no registration file needs editing. The game reads the
`Content` folder next to its executable, and a build in `Build/` is detected
automatically. Restart the game and the character is in Free Battle.

A build of the game copies the repository `Content` over `Build/Content`, so
after rebuilding either export and install again, or keep the pack in the
repository `Content/Packs`.

Sheets are capped at 8192 x 8192 px. Frames that cannot fit fail the export with
an explanation; a sheet that fits but is very large (over 16 megapixels) still
exports with a warning, because some GPUs will not upload it.

## Using an exported package in the engine

`runtime/CharacterSpriteSet.h` is a dependency-free loader (only
nlohmann/json) that reads the same metadata, sheet or per-image package. Add
`runtime/CharacterSpriteSet.cpp` to the game target:

```cpp
#include "CharacterSpriteSet.h"

ok::CharacterSpriteSet character;
std::string error;
if (!character.Load("Content/Packs/my_pack/Characters/example_character", &error)) {
    // error explains whether the folder or JSON was the problem
}

// One texture for the whole character
if (character.HasAtlas()) texture = loadTexture(character.AtlasPath());

// Forward view, normal emotion
const ok::SpriteInfo& front = character.GetSprite(ok::Emotion::Normal, 0);
if (front.present) {
    // draw the atlas region (front.u0, front.v0) - (front.u1, front.v1) and put
    // (front.pivotU, front.pivotV) on the ground point: bottom-centre by default.
}

// Camera behind the character
const ok::SpriteInfo& back = character.GetSprite(ok::Emotion::Happy, 8);

// AI personality authored in the editor: assign straight into the racer def.
def.aiSkill = character.AiSkill();           // 0.75 .. 1.05
// (the player's kart ignores these values)
```

`SpriteInfo` carries `present`, `frameIndex`, the normalized atlas rectangle
(`u0`, `v0`, `u1`, `v1`), the frame `width`/`height`, `scale` (the drawn-size
multiplier from `frame_scale`, `1.0` for art that matches the frame size) and
the effective `pivotU`/`pivotV`. For an engine pack every direction of a packed emotion is
present because missing views point at a neighbour frame; a per-image package
reports only the slots that exist, and its rectangle is the whole image.

## Notes on paths

All file access goes through a UTF-8 path layer that converts to wide Windows
calls, and images are decoded from memory instead of letting stb_image call
`fopen`. Character projects therefore work in folders with Cyrillic, accented or
other non-ASCII characters (for example a Cyrillic `Desktop` or user profile).

## Command reference

| Action | Shortcut |
| --- | --- |
| New character | Ctrl+N |
| Open | Ctrl+O |
| Save / Save As | Ctrl+S / Ctrl+Shift+S |
| Undo / Redo | Ctrl+Z / Ctrl+Y |
| Next / previous direction | Right / Left arrow |
| Previous / next emotion | Up / Down arrow |
| Remove selected sprite | Delete |

Right-clicking a direction offers Replace, Remove, View Image and copying the
sprite or pivot to the same direction in every emotion. Validation separates
warnings (incomplete character, mixed image sizes) from errors (missing or
corrupted file, unsupported format, out-of-range pivot, duplicate file) and
never blocks saving.

## Offscreen preview probe

The editor can render the 3D preview without showing a window, which is handy for
checking the camera-to-sprite mapping:

```sh
python ObjectKartSDK/Tools/make_probe_character.py C:/Temp/sdk_probe/demo_char
ObjectKartSDK/Build/CharacterSDK.exe --render-preview C:/Temp/sdk_probe/demo_char 0 4 C:/Temp/sdk_probe/right.png
```

Arguments are `<characterFolder> <emotion 0-3> <direction 0-15> <out.png>
[azimuthOverride]`. Camera azimuth 90 degrees must show direction 04.
`make_probe_character.py` needs Pillow and is a developer tool only.

The whole editor window can be captured the same way (no visible window):

```sh
CharacterSDK.exe --render-ui C:/Temp/sdk_probe/demo_char C:/Temp/sdk_probe/ui.png 1
```

`-` instead of a folder captures the empty start state; the last argument picks
the right-panel tab (`0` = Sprite, `1` = Character, `2` = Personality & AI).

## Headless pack export

```sh
CharacterSDK.exe --export-pack <characterFolder> <outputFolder> [packId] [packName] [--install]
```

Converts an existing character folder into a game pack, which is also how old
per-image projects get their sprite sheet:

```sh
ObjectKartSDK/Build/CharacterSDK.exe --export-pack \
    Build/Content/Packs/BFATR/Characters/my_character \
    Build/Content/Packs my_character_pack "My Character" --install
```

## Verification status

`CharacterSDKTests.exe` runs 555 headless checks covering: direction/azimuth
mapping for all 16 directions, create, individual import, replace, remove, all
64 sprites, both bulk modes, duplicate detection, byte-exact and pixel-exact
image preservation, untouched source files, pivot overrides surviving
save/reopen, incomplete-project save/reopen, missing-file detection, corrupted
image rejection, import and preview from non-ASCII (Cyrillic) folders, AI
personality round-trip and range clamping, sprite-sheet packing (one row for a
Normal-only character, no empty emotion rows, frames sized to the largest
drawing, nearest-frame fill for missing views), per-cell `frame_scale` records
and the engine's resolution-independent draw size, engine JSON + manifest
contents, installing into a `Content` folder without duplicating the
`packs.json` entry, name/description/icon and world-height round trip, export
without `cache/`, undo/redo, pack manifest round trip and content discovery,
preserving unknown manifest fields, importing an engine character from its
atlas, merging a linked character export back into an existing manifest without
losing tracks/metadata, and loading the exported sheet through
`ok::CharacterSpriteSet`.

The engine suite (`Build/ObjectKartTests.exe`, 500 checks) additionally covers
the same per-cell `frame_scale` draw size and pivot remapping, plus the mount
anchor sitting on the kart seat point.

The engine side was checked with the game's own tools: after exporting and
installing a character, `ObjectKartContentValidator.exe Content` reports the new
character (9 total) and `RESULT: OK` from `Build/Content`.

The 3D preview was verified offscreen with the probe above: sprites load, the
billboard shows direction 00 / 02 / 04 / 12 for camera azimuth 0 / 45 / 90 /
270 degrees, alpha and aspect are correct, and the grid, axes, pivot marker and
shadow draw without stray geometry.

The editor layout was reviewed from `--render-ui` captures with a populated
character (Sprite and Personality & AI tabs) and from the empty start state:
toolbar, emotion buttons, radial selector with thumbnails, 3D preview controls,
sprite inspector and the personality sliders/presets all render in place.
Interactive behaviour (clicking, dragging, dialogs) has not been exercised by a
human.
