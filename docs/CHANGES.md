# ObjectKart Changes

Summary of recent changes to the ObjectKart engine, content, Blender plugin, and SDK.

## Engine and rendering

- Added a unified texture system: `TextureFormat` and `TextureDesc` in `Engine/Rendering/TextureFormat.h`.
- PC and Web GL backends now upload compressed textures (BC, ETC2, ASTC) through `glCompressedTexImage2D` and report support via `supportsTextureFormat`.
- 3DS and software renderers keep their native 16-bit / RGBA8 paths.
- `.oktex` container (magic `OKTX`, version 1) is preferred by `CharacterVisual` when present.
- Offline texture baking tool: `Tools/compress_textures.cpp`, using vendored `third_party/rgbcx.h`.
- Wavefront OBJ model loading via `Engine/Resources/ModelLoader.h/.cpp`; `KartVisual` falls back to procedural generation when no model is present.
- Kart JSON keeps its existing schema and gains a backward-compatible `description` field.

## Blender kart creator

- `BlenderPlugins/ObjectKartKartCreator` rebuilt as a box body with four wheels, a seat empty, and a front cone.
- Wheel and seat pointers are assigned automatically.
- Exporter uses `forward_axis='NEGATIVE_Z'`, `up_axis='Y'` to convert Blender Z-up to engine Y-up / Z-forward.
- Added `BlenderKartCreator.md` documentation.
- `ObjectKartKartCreator.zip` rebuilt without `__pycache__`.

## Content

- Added `blender.my_kart` (`kubich`) to `mnozhickPack`, with a copied kart package.
- Content validator reports `RESULT: OK` with 5 karts.
- Added kart sound effects under `Content/Base/Sound/SFX/BasicKart/`.

## SDK

- Added `sdk::Kart` (`ObjectKartSDK/src/core/Kart.h/.cpp`) mirroring the kart JSON schema.
- Added a Kart Editor window with kart list, New / Open / Save / Save As / Reload, full field editing, model-file status, and a 3D proxy preview with character-on-kart billboard positioning.
- Added `--render-kart-ui` render probe for headless capture.
- SDK tests: 555 checks passed; ctest 1/1 passed.

## Web build

- Fixed WebGL render failure: GLSL ES 3.0 fragment shaders now declare precision for sampler types (`precision highp sampler2D; precision highp sampler2DShadow;`), which WebGL requires.

## Platforms

- 3DS: Citro3D renderer gained texture compression support; SDL software renderer updated.
- PS Vita: model/texture loading paths updated.

## Tests

- Engine tests: 572 checks, 0 failures.
- `testModelLoader` passed.
- Content validator: `RESULT: OK`, 4 packs, 5 karts.
