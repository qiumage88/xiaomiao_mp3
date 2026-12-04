#!/usr/bin/env python3
"""Build pet sprites (RGB565+alpha) and GIF action loops from character art."""

from __future__ import annotations

import argparse
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter

SIZE = 64
WHITE_THRESH = 235  # near-white → transparent (apron white kept via sat check)
ALPHA_ON = 96


def is_backdrop(r: int, g: int, b: int, a: int) -> bool:
    if a < ALPHA_ON:
        return True
    # Near-white / light gray studio backdrop (not saturated white clothing highlights alone:
    # require low saturation AND high value)
    mx = max(r, g, b)
    mn = min(r, g, b)
    if mx >= WHITE_THRESH and (mx - mn) <= 18:
        return True
    if mx >= 250 and mn >= 230:
        return True
    return False


def knock_out_backdrop(img: Image.Image) -> Image.Image:
    img = img.convert("RGBA")
    px = img.load()
    w, h = img.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if is_backdrop(r, g, b, a):
                px[x, y] = (0, 0, 0, 0)
    return img


def defringe(img: Image.Image) -> Image.Image:
    """Drop semi-opaque fringe pixels left by resize against white."""
    img = img.convert("RGBA")
    px = img.load()
    w, h = img.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a == 0:
                continue
            if a < 180 and r > 200 and g > 200 and b > 200:
                px[x, y] = (0, 0, 0, 0)
            elif is_backdrop(r, g, b, a):
                px[x, y] = (0, 0, 0, 0)
    return img


def load_rgba(path: Path) -> Image.Image:
    return knock_out_backdrop(Image.open(path).convert("RGBA"))


def fit_square(img: Image.Image, size: int = SIZE) -> Image.Image:
    # Trim transparent / near-empty bounds
    bbox = img.split()[-1].getbbox()
    if bbox:
        img = img.crop(bbox)
    # Pad to square
    w, h = img.size
    side = max(w, h)
    canvas = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    canvas.paste(img, ((side - w) // 2, (side - h) // 2), img)
    out = canvas.resize((size, size), Image.Resampling.LANCZOS)
    return defringe(knock_out_backdrop(out))


def to_rgb565_alpha(img: Image.Image) -> tuple[list[int], list[int]]:
    img = img.convert("RGBA")
    rgb: list[int] = []
    alpha_bits: list[int] = []
    byte = 0
    bit = 7
    w, h = img.size
    chroma = 0x07E0  # RGB565 pure green — reserved transparent key on device
    for y in range(h):
        for x in range(w):
            r, g, b, a = img.getpixel((x, y))
            on = a >= ALPHA_ON and not is_backdrop(r, g, b, a)
            px = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            if on and px == chroma:
                px = 0x06E0  # nudge off pure chroma green
            rgb.append(px & 0xFF)
            rgb.append((px >> 8) & 0xFF)
            if on:
                byte |= 1 << bit
            bit -= 1
            if bit < 0:
                alpha_bits.append(byte)
                byte = 0
                bit = 7
    if bit != 7:
        alpha_bits.append(byte)
    return rgb, alpha_bits


def shift(img: Image.Image, dx: int, dy: int) -> Image.Image:
    out = Image.new("RGBA", img.size, (0, 0, 0, 0))
    out.paste(img, (dx, dy), img)
    return out


def make_gif(frames: list[Image.Image], path: Path, duration: int = 120) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    # Composite on soft pastel so GIF viewers look nice
    bg = (232, 240, 255, 255)
    comps = []
    for fr in frames:
        base = Image.new("RGBA", fr.size, bg)
        base.alpha_composite(fr)
        comps.append(base.convert("P", palette=Image.Palette.ADAPTIVE, colors=64))
    comps[0].save(
        path,
        save_all=True,
        append_images=comps[1:],
        duration=duration,
        loop=0,
        disposal=2,
        optimize=True,
    )
    print(f"GIF {path.name}: {len(frames)} frames")


def emit_c(sprites: dict[str, tuple[list[int], list[int]]], out_c: Path, out_h: Path) -> None:
    names = list(sprites.keys())
    lines = [
        '#include "pet_sprites.h"',
        "",
        f"#define PET_SPRITE_W  {SIZE}",
        f"#define PET_SPRITE_H  {SIZE}",
        "",
    ]
    for name, (rgb, alpha) in sprites.items():
        u = name.upper()
        lines += [
            f"const uint8_t pet_spr_{name}_rgb[] = {{",
        ]
        for i in range(0, len(rgb), 16):
            chunk = ", ".join(f"0x{b:02x}" for b in rgb[i : i + 16])
            lines.append(f"\t{chunk},")
        lines += [
            "};",
            f"const uint8_t pet_spr_{name}_a[] = {{",
        ]
        for i in range(0, len(alpha), 16):
            chunk = ", ".join(f"0x{b:02x}" for b in alpha[i : i + 16])
            lines.append(f"\t{chunk},")
        lines += ["};", ""]

    lines += [
        "const pet_sprite_t pet_sprites[PET_SPR_COUNT] = {",
    ]
    for name in names:
        lines.append(
            f"\t[PET_SPR_{name.upper()}] = {{ .rgb = pet_spr_{name}_rgb, "
            f".alpha = pet_spr_{name}_a }},"
        )
    lines += ["};", ""]

    out_c.write_text("\n".join(lines), encoding="utf-8")

    enum_lines = ",\n".join(f"    PET_SPR_{n.upper()}" for n in names)
    hdr = f"""#pragma once

#include <stdint.h>

#define PET_SPRITE_W  {SIZE}
#define PET_SPRITE_H  {SIZE}

typedef enum {{
{enum_lines},
    PET_SPR_COUNT
}} pet_sprite_id_t;

typedef struct {{
    const uint8_t *rgb;   /* RGB565 LE, W*H*2 */
    const uint8_t *alpha; /* 1bit MSB-first packed */
}} pet_sprite_t;

extern const pet_sprite_t pet_sprites[PET_SPR_COUNT];
"""
    out_h.write_text(hdr, encoding="utf-8")
    print(f"Wrote {out_c} / {out_h}")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", type=Path, required=True)
    ap.add_argument("--gif-dir", type=Path, required=True)
    ap.add_argument("--out-c", type=Path, required=True)
    ap.add_argument("--out-h", type=Path, required=True)
    ap.add_argument("--png-dir", type=Path, required=True)
    args = ap.parse_args()

    mapping = {
        "idle": "Q___-64bb9b63-27a8-492e-8780-ea7037d7f57c.jpg",
        "blink": "pet_blink.jpg",
        "play": "pet_play.jpg",
        "feed": "pet_feed.jpg",
        "clean": "pet_clean.jpg",
        "sad": "pet_sad.jpg",
    }

    fitted: dict[str, Image.Image] = {}
    args.png_dir.mkdir(parents=True, exist_ok=True)
    for name, file in mapping.items():
        src = args.assets / file
        if not src.exists():
            raise SystemExit(f"missing {src}")
        img = fit_square(load_rgba(src))
        fitted[name] = img
        img.save(args.png_dir / f"pet_{name}.png")

    # --- GIF action sets ---
    idle = fitted["idle"]
    blink = fitted["blink"]
    play = fitted["play"]
    feed = fitted["feed"]
    clean = fitted["clean"]
    sad = fitted["sad"]

    idle_frames = [
        shift(idle, 0, 0),
        shift(idle, 0, -1),
        shift(idle, 0, -2),
        shift(idle, 0, -1),
        shift(idle, 0, 0),
        shift(idle, 0, 1),
        shift(blink, 0, 0),
        shift(idle, 0, 0),
    ]
    make_gif(idle_frames, args.gif_dir / "pet_idle.gif", 140)

    happy_frames = [
        shift(idle, 0, 0),
        shift(idle, 0, -2),
        shift(idle, 1, -3),
        shift(idle, 0, -2),
        shift(idle, -1, 0),
        shift(blink, 0, -1),
    ]
    make_gif(happy_frames, args.gif_dir / "pet_happy.gif", 110)

    play_frames = [
        shift(idle, 0, 0),
        shift(play, 0, -4),
        shift(play, 2, -8),
        shift(play, 0, -10),
        shift(play, -2, -6),
        shift(play, 0, -2),
        shift(idle, 0, 0),
    ]
    make_gif(play_frames, args.gif_dir / "pet_play.gif", 100)

    feed_frames = [
        shift(idle, 0, 0),
        shift(feed, 0, 0),
        shift(feed, 0, 1),
        shift(feed, 0, 0),
        shift(blink, 0, 0),
        shift(feed, 0, 0),
        shift(idle, 0, 0),
    ]
    make_gif(feed_frames, args.gif_dir / "pet_feed.gif", 150)

    # Clean: idle + sparkle dots drawn over
    clean_frames = []
    for i in range(6):
        fr = shift(clean if i % 2 else idle, (i % 2) * 1 - 0, 0)
        d = ImageDraw.Draw(fr)
        # sparkles
        for sx, sy in ((8 + i * 2, 10), (50 - i, 18), (40, 8 + i), (12, 40)):
            d.ellipse((sx, sy, sx + 2, sy + 2), fill=(255, 255, 255, 220))
        clean_frames.append(fr)
    make_gif(clean_frames, args.gif_dir / "pet_clean.gif", 130)

    sad_frames = [
        shift(sad, 0, 1),
        shift(sad, 0, 2),
        shift(sad, 0, 1),
        shift(sad, 0, 2),
        shift(sad, 0, 1),
    ]
    make_gif(sad_frames, args.gif_dir / "pet_sad.gif", 220)

    sprites = {name: to_rgb565_alpha(img) for name, img in fitted.items()}
    args.out_c.parent.mkdir(parents=True, exist_ok=True)
    emit_c(sprites, args.out_c, args.out_h)


if __name__ == "__main__":
    main()
