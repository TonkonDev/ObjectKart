# ObjectKart Mod SDK (Character Editor)

A small GUI tool for creating and adjusting **character** mods for ObjectKart.

## Requirements
- Python 3.10+ with `tkinter` (bundled) and `Pillow` (`pip install Pillow`).

## Run
```
cd ObjectKartSDK
python sdk.py
```

## Features
- Edit all character JSON fields (identity, gameplay, appearance, sprites).
- Sliders + color picker for numeric/color fields; keyboard shortcuts (Ctrl+N/O/S/Z/Y/R).
- Undo/Redo (Ctrl+Z / Ctrl+Y) and Reset to template.
- Load an atlas PNG and preview it with a frame-grid overlay; hover shows frame index, click to assign.
- Create atlases from images, placeholder atlases, or slice an atlas into frames.
- Angle Slots editor: assign one image per view angle (16 slots), build atlas; emotions reuse default frames unless customized.
- Emotion frame editor with sequential fill.
- Validate frame indices against atlas dimensions.
- Live 3D preview of the character billboard on a kart (drag to orbit, wheel to zoom, turntable, screenshot, mount marker).
- Export a ready-to-install mod pack under `Content/Mods/<pack>/` with manifest.

## Installing a mod
Copy the exported pack folder into `Content/Mods/` of your ObjectKart installation. The game loads mods from `Content/Mods` automatically.

## Atlas format
PNG with `columns x rows` frames of `frame_width x frame_height` pixels. Frame index = `row * columns + col`. `body` lists the 16 view-direction frames; `emotions` map each emotion to 16 frames; `wheel` is the steering-wheel frame index.
