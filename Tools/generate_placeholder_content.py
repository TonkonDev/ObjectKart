"""Generates placeholder content for the BFATR pack.

These definitions exist so the engine has something to load before real art
arrives. They are ordinary content files: replace them with pack data without
touching engine code.
"""

import json
import os

ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "Content", "Packs", "BFATR")

CHARACTERS = [
    ("01", "circle", [0.92, 0.36, 0.30], 64, 1.12, "standard", 0.97, 1.00),
    ("02", "square", [0.30, 0.55, 0.92], 48, 1.02, "swift", 0.99, 1.04),
    ("03", "triangle", [0.95, 0.75, 0.25], 80, 1.22, "grip", 0.95, 0.95),
    ("04", "hexagon", [0.45, 0.85, 0.45], 64, 1.08, "standard", 1.01, 1.02),
    ("05", "star", [0.80, 0.45, 0.95], 64, 1.10, "swift", 0.96, 1.00),
    ("06", "blob", [0.95, 0.55, 0.75], 64, 1.14, "grip", 0.98, 1.01),
    ("07", "capsule", [0.35, 0.85, 0.85], 64, 1.06, "standard", 1.00, 1.03),
    ("08", "diamond", [0.95, 0.90, 0.90], 64, 1.16, "swift", 0.94, 0.97),
]

EMOTIONS = ["normal", "happy", "surprised", "angry", "scared"]

KARTS = {
    "standard": {
        "display_name": "STANDARD KART",
        "max_speed": 27.0, "acceleration": 20.0, "braking": 32.0, "reverse_speed": 8.0,
        "drag": 0.75, "grip": 8.5, "drift_grip": 2.2, "steer_rate": 2.0,
        "drift_steer_rate": 3.1, "offroad_speed_factor": 0.55, "boost_factor": 1.35,
        "body_color": [0.85, 0.25, 0.20], "accent_color": [0.20, 0.20, 0.22],
    },
    "swift": {
        "display_name": "SWIFT KART",
        "max_speed": 29.0, "acceleration": 22.0, "braking": 30.0, "reverse_speed": 8.0,
        "drag": 0.72, "grip": 7.4, "drift_grip": 2.0, "steer_rate": 2.2,
        "drift_steer_rate": 3.3, "offroad_speed_factor": 0.52, "boost_factor": 1.32,
        "body_color": [0.20, 0.45, 0.85], "accent_color": [0.90, 0.90, 0.95],
    },
    "grip": {
        "display_name": "GRIP KART",
        "max_speed": 25.5, "acceleration": 19.0, "braking": 34.0, "reverse_speed": 7.5,
        "drag": 0.80, "grip": 10.0, "drift_grip": 2.6, "steer_rate": 1.9,
        "drift_steer_rate": 2.8, "offroad_speed_factor": 0.60, "boost_factor": 1.38,
        "body_color": [0.25, 0.70, 0.35], "accent_color": [0.95, 0.80, 0.20],
    },
}


def write_json(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as handle:
        json.dump(data, handle, indent=2)
        handle.write("\n")


def character_entry(number, silhouette, color, frame, height, kart, skill, aggression):
    # Six painted rows (body + five emotions) plus one spare row in the shipped
    # placeholder atlases; the engine treats the spare row as unused.
    atlas_rows = 7
    directions = 16
    return {
        "schema": 1,
        "id": "bfatr.character.racer_" + number,
        "display_name": "RACER " + number,
        "description": "PLACEHOLDER RACER - REPLACE WITH PACK CONTENT",
        "kart": "bfatr.kart." + kart,
        "default_emotion": "normal",
        "emotions": EMOTIONS,
        "color": color,
        "height": height,
        "mount": [0.0, 0.1, 0.12],
        "view_hysteresis": 0.55,
        "ai_skill": skill,
        "ai_aggression": aggression,
        "silhouette": silhouette,
        "sprites": {
            "atlas_width": frame * directions,
            "atlas_height": frame * atlas_rows,
            "frame_width": frame,
            "frame_height": frame,
            "columns": directions,
            "body": list(range(0, directions)),
            "emotions": {name: list(range(directions + index * directions,
                                          directions * 2 + index * directions))
                         for index, name in enumerate(EMOTIONS)},
            "pivot": [0.5, 0.95],
        },
    }


def main():
    characters = []
    for entry in CHARACTERS:
        number, silhouette, color, frame, height, kart, skill, aggression = entry
        relative = "Characters/racer_" + number + "/racer_" + number + ".json"
        write_json(os.path.join(ROOT, relative),
                   character_entry(number, silhouette, color, frame, height, kart, skill, aggression))
        characters.append(relative)

    karts = []
    for name, data in KARTS.items():
        relative = "Karts/" + name + "/" + name + ".json"
        kart = {
            "schema": 1,
            "id": "bfatr.kart." + name,
            "display_name": data["display_name"],
            "visual_scale": 1.0,
            "model": "",
            "body_color": data["body_color"],
            "accent_color": data["accent_color"],
            "character_mount": [0.0, 0.52, 0.05],
            "collision": {"half_extents": [0.8, 0.5, 1.25], "radius": 1.05},
            "wheels": [
                [-0.72, 0.30, 0.78],
                [0.72, 0.30, 0.78],
                [-0.78, 0.32, -0.72],
                [0.78, 0.32, -0.72],
            ],
            "physics": {key: value for key, value in data.items()
                        if key not in ("display_name", "body_color", "accent_color")},
        }
        write_json(os.path.join(ROOT, relative), kart)
        karts.append(relative)

    items = []
    item_defs = [
        ("boost", "BOOST CANISTER", "boost", {"duration": 1.6, "speed": 0.0, "count": 1}),
        ("bolt", "FORWARD BOLT", "projectile", {"duration": 2.0, "speed": 34.0, "count": 1}),
        ("shield", "SHIELD SHELL", "shield", {"duration": 4.0, "speed": 0.0, "count": 1}),
    ]
    for name, display, behaviour, values in item_defs:
        relative = "Items/" + name + "/" + name + ".json"
        write_json(os.path.join(ROOT, relative), {
            "schema": 1,
            "id": "bfatr.item." + name,
            "display_name": display,
            "icon": "",
            "model": "",
            "behaviour": behaviour,
            "duration": values["duration"],
            "speed": values["speed"],
            "count": values["count"],
        })
        items.append(relative)

    manifest = {
        "schema": 1,
        "id": "bfatr",
        "name": "B.F.A.T.R.",
        "version": "0.1.0",
        "game_version": "0.1.0",
        "dependencies": [],
        "characters": characters,
        "karts": karts,
        "tracks": ["Tracks/sunset_loop/sunset_loop.json"],
        "items": items,
    }
    # Sound effect and music placeholder folders.
    sound_names = ["engine_idle.wav", "engine_rev.wav", "skid.wav", "boost.wav",
                   "item_pickup.wav", "item_use.wav", "collision.wav", "wall_hit.wav",
                   "landing.wav", "menu_move.wav", "menu_confirm.wav", "countdown.wav",
                   "go.wav", "lap.wav", "finish.wav"]
    # Music is Ogg Vorbis; effects stay WAV. Do not synthesise placeholder Ogg
    # files here: a 44-byte header is not a valid Vorbis stream, and the loader
    # skips undersized files anyway. Packs drop real .ogg music into this folder.
    music_names = ["menu_theme.ogg", "race_theme.ogg", "results_theme.ogg"]
    import struct
    wav_header = (b"RIFF" + struct.pack("<I", 36) + b"WAVE" +
                  b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, 22050, 22050 * 2, 2, 16) +
                  b"data" + struct.pack("<I", 0))
    os.makedirs(os.path.join(ROOT, "Sounds"), exist_ok=True)
    for name in sound_names:
        path = os.path.join(ROOT, "Sounds", name)
        if not os.path.exists(path):
            with open(path, "wb") as handle:
                handle.write(wav_header)
    os.makedirs(os.path.join(ROOT, "Music"), exist_ok=True)

    manifest["sounds"] = "Sounds"
    manifest["music"] = "Music"
    write_json(os.path.join(ROOT, "manifest.json"), manifest)
    print("placeholder content written to", ROOT)


if __name__ == "__main__":
    main()
