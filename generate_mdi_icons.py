"""Convert @mdi/font glyphs into 2-bit LVGL alpha masks for Home Assistant."""

import argparse
from base64 import b64encode
import gzip
import json
from pathlib import Path
import re

from PIL import Image, ImageDraw, ImageFont


def generate(package, output, size=24):
    css = (package / "css/materialdesignicons.css").read_text(encoding="utf-8")
    glyphs = re.findall(
        r'\.mdi-([a-z0-9-]+)::before\s*\{\s*content:\s*["\']\\([0-9a-fA-F]+)',
        css,
    )
    if len(glyphs) < 7000:
        raise ValueError("Expected the complete Material Design Icons font")
    font = ImageFont.truetype(str(package / "fonts/materialdesignicons-webfont.ttf"), size=96)
    icons = {}
    for name, code in glyphs:
        glyph = chr(int(code, 16))
        left, top, right, bottom = font.getbbox(glyph)
        image = Image.new("L", (96, 96))
        ImageDraw.Draw(image).text(
            ((96 - left - right) // 2, (96 - top - bottom) // 2),
            glyph, font=font, fill=255,
        )
        pixels = image.resize((size, size), Image.Resampling.LANCZOS).tobytes()
        packed = bytes(
            sum(round(pixels[index + offset] * 3 / 255) << (6 - 2 * offset) for offset in range(4))
            for index in range(0, len(pixels), 4)
        )
        icons[f"mdi:{name}"] = b64encode(packed).decode("ascii")
    encoded = json.dumps(icons, sort_keys=True, separators=(",", ":")).encode("ascii")
    output.write_bytes(gzip.compress(encoded, mtime=0))
    print(f"Generated {len(icons)} MDI icon masks at {size} px")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--size", type=int, choices=(24, 48), default=24)
    args = parser.parse_args()
    generate(args.package, args.output, args.size)
