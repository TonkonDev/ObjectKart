# Blender Kart Creator & Exporter

## Installation
1. Open Blender 4.0+.
2. Edit > Preferences > Add-ons > Install.
3. Select the `BlenderPlugins/ObjectKartKartCreator` folder (or zip it first).
4. Enable "ObjectKart Kart Creator".

## Usage
1. Open the 3D Viewport sidebar (N) and select the "ObjectKart" tab.
2. Click "Import Placeholder Kart" to generate a basic kart.
3. Edit meshes/materials as needed.
4. Assign Wheel FL/FR/RL/RR and Seat Point using the object pickers.
5. Set Kart ID, display name, colors, mount, collision, and content pack folder.
6. Click "Validate", then "Export Kart".

## Export layout
```
<content_pack>/Karts/<KartId>/
  kart_model.obj
  textures/
  kart.json
```
The manifest.json karts list is updated automatically.

## Engine support
The engine loads Wavefront OBJ models referenced by the `model` field in kart JSON. Paths are resolved relative to the kart JSON folder. Missing models fall back to the procedural kart.

## SDK
The SDK includes a minimal kart loader/saver (`sdk::Kart`) using the same JSON fields.
