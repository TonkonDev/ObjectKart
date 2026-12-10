import bpy
import json
import os
import shutil


def _selected_objects(props):
    objs = []
    for o in (props.wheel_fl, props.wheel_fr, props.wheel_rl, props.wheel_rr, props.seat_point):
        if o is not None:
            objs.append(o)
    for o in bpy.data.objects:
        if o.name.startswith("Kart_"):
            objs.append(o)
    # de-dupe
    seen = set()
    out = []
    for o in objs:
        if o.name in seen:
            continue
        seen.add(o.name)
        out.append(o)
    return out


def export_kart(context, props):
    errors = __import__("BlenderPlugins.ObjectKartKartCreator.validation", fromlist=["validation"]).validate(props) if False else None
    # import local validation
    from . import validation
    errors = validation.validate(props)
    if errors:
        return False, "\n".join(errors)

    pack_root = props.content_pack_path
    kart_id = props.kart_id.strip()
    kart_dir = os.path.join(pack_root, "Karts", kart_id)
    tex_dir = os.path.join(kart_dir, "textures")
    os.makedirs(kart_dir, exist_ok=True)
    os.makedirs(tex_dir, exist_ok=True)

    # Select objects
    bpy.ops.object.select_all(action='DESELECT')
    for o in _selected_objects(props):
        o.select_set(True)
    # set active
    if _selected_objects(props):
        context.view_layer.objects.active = _selected_objects(props)[0]

    # Export OBJ
    obj_path = os.path.join(kart_dir, "kart_model.obj")
    try:
        bpy.ops.wm.obj_export(filepath=obj_path, export_selected_objects=True,
                              path_mode='RELATIVE', apply_modifiers=True,
                              forward_axis='NEGATIVE_Z', up_axis='Y')
    except Exception as e:
        # fallback
        try:
            bpy.ops.export_scene.obj(filepath=obj_path, use_selection=True, path_mode='RELATIVE',
                                    axis_forward='-Z', axis_up='Y')
        except Exception as e2:
            return False, "OBJ export failed: {}".format(e2)

    # Copy textures referenced by materials of selected objects, keeping each
    # image's Blender texture wrap mode (repeat/mirror/extend/clip).
    image_files = set()
    image_wrap = {}
    for o in _selected_objects(props):
        if o.type != 'MESH':
            continue
        for slot in o.data.materials:
            if slot is None:
                continue
            for node in (slot.node_tree.nodes if slot.node_tree else []):
                if node.type == 'TEX_IMAGE' and node.image is not None:
                    if node.image.filepath:
                        src = bpy.path.abspath(node.image.filepath)
                        image_files.add(src)
                        # Blender extension: REPEAT, MIRROR, EXTEND, CLIP
                        image_wrap[src] = getattr(node, "extension", "REPEAT")
    for src in image_files:
        if os.path.isfile(src):
            dst = os.path.join(tex_dir, os.path.basename(src))
            if os.path.abspath(src) != os.path.abspath(dst):
                shutil.copy2(src, dst)

    # Record texture files and their wrap modes in kart.json.
    texture_entries = []
    for src in sorted(image_files):
        if not os.path.isfile(src):
            continue
        texture_entries.append({
            "file": os.path.join("textures", os.path.basename(src)).replace(os.sep, "/"),
            "wrap": image_wrap.get(src, "REPEAT"),
        })

    # Auto hitboxes: derive collision extents (and refresh wheel offsets) from
    # the exported meshes instead of relying on hand-typed values.
    auto_half_extents = [float(x) for x in props.collision_half_extents]
    auto_radius = float(props.collision_radius)
    auto_wheels = None
    if getattr(props, "auto_hitbox", False):
        from mathutils import Vector
        wheels = {props.wheel_fl, props.wheel_fr, props.wheel_rl, props.wheel_rr}
        minv = [float("inf")] * 3
        maxv = [float("-inf")] * 3
        for o in _selected_objects(props):
            if o.type != 'MESH' or o in wheels:
                continue
            for corner in o.bound_box:
                wc = o.matrix_world @ Vector(corner)
                for i in range(3):
                    if wc[i] < minv[i]: minv[i] = wc[i]
                    if wc[i] > maxv[i]: maxv[i] = wc[i]
        if all(m != float("inf") for m in minv):
            auto_half_extents = [(maxv[i] - minv[i]) / 2.0 for i in range(3)]
            auto_radius = max(auto_half_extents[0], auto_half_extents[2]) + 0.1
        auto_wheels = []
        for w in (props.wheel_fl, props.wheel_fr, props.wheel_rl, props.wheel_rr):
            if w is not None:
                auto_wheels.append([float(x) for x in w.location])
            else:
                auto_wheels.append([0.0, 0.0, 0.0])

    # Build kart.json preserving existing values
    kart_json_path = os.path.join(kart_dir, "kart.json")
    data = {}
    if os.path.isfile(kart_json_path):
        try:
            with open(kart_json_path, "r", encoding="utf-8") as f:
                data = json.load(f)
        except Exception:
            data = {}
    # set fields only if missing (preserve edits)
    data.setdefault("schema", 1)
    data.setdefault("id", "blender.{}".format(kart_id))
    data.setdefault("display_name", props.display_name)
    data.setdefault("description", props.description)
    data.setdefault("visual_scale", float(props.visual_scale))
    data.setdefault("model", "kart_model.obj")
    data.setdefault("character_mount", [float(x) for x in props.character_mount])
    if getattr(props, "auto_hitbox", False):
        data["collision"] = {
            "half_extents": [float(x) for x in auto_half_extents],
            "radius": float(auto_radius),
        }
        if auto_wheels is not None:
            data["wheels"] = auto_wheels
    else:
        data.setdefault("collision", {
            "half_extents": [float(x) for x in props.collision_half_extents],
            "radius": float(props.collision_radius),
        })
    data.setdefault("wheels", [
        [float(x) for x in props.wheel_fl.location] if props.wheel_fl else [0, 0, 0],
        [float(x) for x in props.wheel_fr.location] if props.wheel_fr else [0, 0, 0],
        [float(x) for x in props.wheel_rl.location] if props.wheel_rl else [0, 0, 0],
        [float(x) for x in props.wheel_rr.location] if props.wheel_rr else [0, 0, 0],
    ])
    # But if re-export, preserve wheels from existing? Already setdefault, so preserve.
    data.setdefault("physics", {
        "max_speed": float(props.max_speed),
        "acceleration": float(props.acceleration),
    })
    # Always update model path
    data["model"] = "kart_model.obj"
    if texture_entries:
        data["textures"] = texture_entries
        data["texture_wrap"] = texture_entries[0]["wrap"]
    if "display_name" not in data or not data.get("display_name"):
        data["display_name"] = props.display_name

    with open(kart_json_path, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)

    # Update manifest.json
    manifest_path = os.path.join(pack_root, "manifest.json")
    manifest = {}
    if os.path.isfile(manifest_path):
        try:
            with open(manifest_path, "r", encoding="utf-8") as f:
                manifest = json.load(f)
        except Exception:
            manifest = {}
    manifest.setdefault("schema", 1)
    manifest.setdefault("id", os.path.basename(pack_root.rstrip("/\\")))
    manifest.setdefault("name", manifest.get("id", "pack"))
    manifest.setdefault("version", "0.1.0")
    manifest.setdefault("game_version", "0.1.0")
    manifest.setdefault("karts", [])
    rel = "Karts/{}/kart.json".format(kart_id)
    if rel not in manifest["karts"]:
        manifest["karts"].append(rel)
    with open(manifest_path, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)

    return True, "Exported kart '{}' to {}".format(kart_id, kart_dir)
