"""Builds a throwaway character with 16 numbered, colour-coded sprites.

Used with `CharacterSDK.exe --render-preview` to check the billboard preview
offscreen (which sprite is shown for a given camera azimuth, and that the
scene geometry is sane).

    python Tools/make_probe_character.py C:/Temp/sdk_probe/demo_char
"""
import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

WIDTH, HEIGHT = 128, 192


def main():
    base = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.environ.get("TEMP", "."), "sdk_probe", "demo_char")
    sprite_dir = os.path.join(base, "sprites", "normal")
    os.makedirs(sprite_dir, exist_ok=True)

    try:
        font = ImageFont.truetype("C:/Windows/Fonts/arialbd.ttf", 64)
    except OSError:
        font = ImageFont.load_default()

    sprites = []
    for direction in range(16):
        image = Image.new("RGBA", (WIDTH, HEIGHT), (0, 0, 0, 0))
        draw = ImageDraw.Draw(image)
        hue = direction * 255 // 16
        body = (255 - hue, 90, hue, 255)
        draw.rounded_rectangle([8, 8, WIDTH - 8, HEIGHT - 8], radius=14, fill=body,
                               outline=(255, 255, 255, 255), width=3)
        draw.rectangle([WIDTH // 2 - 2, 12, WIDTH // 2 + 2, HEIGHT - 12], fill=(255, 255, 255, 120))
        draw.text((WIDTH / 2, HEIGHT / 2), str(direction), fill=(255, 255, 255, 255),
                  font=font, anchor="mm")
        image.save(os.path.join(sprite_dir, f"normal_{direction:02d}.png"))
        sprites.append({
            "index": direction,
            "file": f"sprites/normal/normal_{direction:02d}.png",
            "width": WIDTH,
            "height": HEIGHT,
            "pivot": {"u": 0.5, "v": 1.0},
            "pivot_override": False,
        })

    document = {
        "schema_version": 1,
        "id": "demo_char",
        "name": "Preview Probe",
        "default_pivot": {"u": 0.5, "v": 1.0},
        "directions": [{"index": i, "name": str(i), "degrees": i * 22.5} for i in range(16)],
        "sprites": {"normal": sprites, "happy": [], "scared": [], "sad": []},
    }
    with open(os.path.join(base, "character.json"), "w", encoding="utf-8") as handle:
        json.dump(document, handle, indent=2)
    print(base)


if __name__ == "__main__":
    main()
