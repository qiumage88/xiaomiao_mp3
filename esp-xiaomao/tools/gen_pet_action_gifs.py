# -*- coding: utf-8 -*-
"""Generate one GIF per pet action + embed 4 keyframes/action for on-device playback."""
from __future__ import annotations

from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
PNG_DIR = ROOT / "img" / "img_pet"
GIF_DIR = PNG_DIR / "gif"
OUT_C = ROOT / "components" / "xiaomiao_pages" / "pet_act_anims.c"
OUT_H = ROOT / "components" / "xiaomiao_pages" / "pet_act_anims.h"

SIZE = 64
FRAME_W = 48
FRAME_H = 48
KEYFRAMES = 4  # embedded per action
CHROMA = 0x07E0  # RGB565 pure green


def load_pose(name: str) -> Image.Image:
    p = PNG_DIR / f"pet_{name}.png"
    img = Image.open(p).convert("RGBA")
    if img.size != (SIZE, SIZE):
        img = img.resize((SIZE, SIZE), Image.Resampling.LANCZOS)
    return img


def shift(img: Image.Image, dx: int, dy: int) -> Image.Image:
    out = Image.new("RGBA", img.size, (0, 0, 0, 0))
    out.paste(img, (dx, dy), img)
    return out


def compose(base: Image.Image, drawer) -> Image.Image:
    fr = base.copy()
    d = ImageDraw.Draw(fr)
    drawer(d, fr)
    return fr


def make_gif(frames: list[Image.Image], path: Path, duration: int = 110) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    bg = (232, 240, 255, 255)
    comps = []
    for fr in frames:
        base = Image.new("RGBA", fr.size, bg)
        base.alpha_composite(fr)
        comps.append(base.convert("P", palette=Image.Palette.ADAPTIVE, colors=96))
    comps[0].save(
        path,
        save_all=True,
        append_images=comps[1:],
        duration=duration,
        loop=0,
        disposal=2,
        optimize=True,
    )
    print(f"GIF {path.name} ({len(frames)}f)")


def to_rgb565(img: Image.Image) -> bytes:
    img = img.convert("RGBA").resize((FRAME_W, FRAME_H), Image.Resampling.LANCZOS)
    out = bytearray()
    for y in range(FRAME_H):
        for x in range(FRAME_W):
            r, g, b, a = img.getpixel((x, y))
            if a < 96:
                px = CHROMA
            else:
                px = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
                if px == CHROMA:
                    px = 0x06E0
            out.append(px & 0xFF)
            out.append((px >> 8) & 0xFF)
    return bytes(out)


# ---- action frame builders ----

def act_feed(idle, feed, blink):
    frames = []
    for i, (pose, dx, dy) in enumerate([
        (idle, 0, 0), (feed, 0, 0), (feed, 0, 1), (feed, 1, 0),
        (feed, 0, 0), (blink, 0, 0), (feed, 0, 1), (idle, 0, 0),
    ]):
        def draw(d, fr, i=i):
            # bowl
            d.ellipse((40, 48, 58, 60), fill=(120, 90, 70, 230))
            d.ellipse((43, 46, 55, 52), fill=(255, 160, 80, 240))
            if i % 2 == 0:
                d.ellipse((47, 42, 51, 46), fill=(255, 140, 60, 220))
        frames.append(compose(shift(pose, dx, dy), draw))
    return frames


def act_play(idle, play):
    frames = []
    hops = [0, -4, -8, -10, -6, -2, 0, -3]
    for i, dy in enumerate(hops):
        pose = play if i not in (0, 6) else idle
        lean = (i % 2) * 2 - 1 if i > 0 else 0
        def draw(d, fr, i=i):
            bx = 48 + ((i % 5) - 2)
            by = 46 - (i % 3)
            d.ellipse((bx, by, bx + 8, by + 8), fill=(255, 110, 160, 240))
            d.ellipse((bx + 2, by + 2, bx + 4, by + 4), fill=(255, 200, 220, 200))
        frames.append(compose(shift(pose, lean, dy), draw))
    return frames


def act_clean(idle, clean):
    frames = []
    for i in range(8):
        pose = clean if i % 2 else idle
        def draw(d, fr, i=i):
            for sx, sy in ((8 + i * 2, 10), (52 - i, 16), (40, 6 + i), (14, 38), (48, 28)):
                d.ellipse((sx, sy, sx + 3, sy + 3), fill=(255, 255, 255, 230))
                d.line((sx + 1, sy - 2, sx + 1, sy + 5), fill=(180, 230, 255, 200), width=1)
        frames.append(compose(shift(pose, (i % 2), 0), draw))
    return frames


def act_nap(idle, blink):
    frames = []
    for i in range(8):
        pose = blink if i in (2, 3, 4, 5) else idle
        def draw(d, fr, i=i):
            rise = i % 4
            for n, (x, y) in enumerate(((44, 12 - rise), (50, 8 - rise), (56, 4 - rise))):
                d.rectangle((x, y, x + 2, y + 2), fill=(80, 80, 100, 200))
        frames.append(compose(shift(pose, 2, 1 + (i % 2)), draw))
    return frames


def act_fish(idle, play):
    frames = []
    for i in range(8):
        pose = play if i in (3, 4, 5) else idle
        def draw(d, fr, i=i):
            d.line((46, 30, 60, 8), fill=(90, 70, 50, 255), width=2)
            fy = 18 + (i % 4)
            d.line((60, 8, 60, fy), fill=(120, 120, 140, 200), width=1)
            d.ellipse((54, fy, 62, fy + 5), fill=(255, 150, 70, 240))
            d.polygon([(62, fy + 2), (66, fy), (66, fy + 5)], fill=(255, 150, 70, 240))
            d.point((56, fy + 2), fill=(30, 30, 30, 255))
        frames.append(compose(shift(pose, -2, 0), draw))
    return frames


def act_read(idle, blink):
    frames = []
    for i in range(8):
        pose = blink if i in (3, 6) else idle
        open_ = i % 2
        def draw(d, fr, i=i, open_=open_):
            d.rectangle((40, 38, 58, 52), fill=(60, 100, 180, 240))
            d.rectangle((42, 39, 48, 51), fill=(245, 245, 230, 240))
            if open_:
                d.rectangle((50, 39, 56, 51), fill=(245, 245, 230, 240))
            d.line((49, 38, 49, 52), fill=(40, 70, 140, 255), width=1)
        frames.append(compose(shift(pose, 1, 0), draw))
    return frames


def act_bath(idle, clean):
    frames = []
    for i in range(8):
        pose = clean if i % 2 else idle
        def draw(d, fr, i=i):
            d.rounded_rectangle((10, 42, 54, 60), radius=6, fill=(100, 180, 220, 200))
            d.ellipse((14, 40, 50, 52), fill=(140, 210, 240, 160))
            for bx, by, s in ((18 + i, 36, 4), (28, 34 + (i % 2), 5), (40 - i // 2, 37, 3)):
                d.ellipse((bx, by, bx + s, by + s), fill=(220, 245, 255, 200))
        # draw tub under by pasting pose on top after tub on empty - order: tub then pose
        fr = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
        d = ImageDraw.Draw(fr)
        d.rounded_rectangle((10, 42, 54, 60), radius=6, fill=(100, 180, 220, 220))
        d.ellipse((14, 40, 50, 52), fill=(140, 210, 240, 180))
        for bx, by, s in ((18 + (i % 3), 36, 4), (28, 34 + (i % 2), 5), (40 - i // 2, 37, 3)):
            d.ellipse((bx, by, bx + s, by + s), fill=(220, 245, 255, 210))
        fr.alpha_composite(shift(pose, (i % 2) - 0, 2))
        frames.append(fr)
    return frames


def act_shop(idle, play):
    frames = []
    for i in range(8):
        pose = play if i % 3 == 1 else idle
        sway = (i % 2) * 2 - 1
        walk = (i % 4) - 1
        def draw(d, fr, i=i, sway=sway):
            d.rounded_rectangle((46 + sway, 34, 58 + sway, 50), radius=2, fill=(140, 90, 200, 240))
            d.line((49 + sway, 34, 49 + sway, 30), fill=(80, 80, 80, 255), width=1)
            d.line((55 + sway, 34, 55 + sway, 30), fill=(80, 80, 80, 255), width=1)
            d.line((49 + sway, 30, 55 + sway, 30), fill=(80, 80, 80, 255), width=1)
        frames.append(compose(shift(pose, walk, abs(walk) % 2), draw))
    return frames


def act_picnic(idle, feed):
    frames = []
    for i in range(8):
        pose = feed if i in (2, 3, 4, 5) else idle
        fr = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
        d = ImageDraw.Draw(fr)
        d.rectangle((6, 50, 58, 58), fill=(255, 120, 150, 200))
        d.rectangle((8, 52, 18, 56), fill=(255, 200, 80, 230))
        d.ellipse((28, 48, 36, 56), fill=(255, 100, 100, 230))
        fr.alpha_composite(shift(pose, 0, 2))
        if i % 2 == 0:
            d2 = ImageDraw.Draw(fr)
            d2.ellipse((44, 44, 50, 50), fill=(255, 160, 60, 230))
        frames.append(fr)
    return frames


def act_sing(idle, play, blink):
    frames = []
    poses = [idle, play, play, blink, play, play, idle, play]
    for i, pose in enumerate(poses):
        jump = -((i % 4) if i % 4 < 3 else 1)
        def draw(d, fr, i=i):
            rise = i % 5
            d.rectangle((46, 14 - rise, 48, 22 - rise), fill=(255, 100, 160, 230))
            d.ellipse((47, 20 - rise, 52, 24 - rise), fill=(255, 100, 160, 230))
            d.rectangle((54, 8 - rise // 2, 56, 16 - rise // 2), fill=(120, 180, 255, 230))
            d.ellipse((55, 14 - rise // 2, 60, 18 - rise // 2), fill=(120, 180, 255, 230))
        frames.append(compose(shift(pose, (i % 2) * 2 - 1, jump), draw))
    return frames


def act_stretch(idle, play):
    frames = []
    for i in range(8):
        lean = -4 if i < 4 else 4
        pose = play if i in (2, 3, 5, 6) else idle
        def draw(d, fr, i=i, lean=lean):
            if lean < 0:
                d.line((8, 32, 18, 20), fill=(100, 200, 120, 255), width=2)
            else:
                d.line((56, 32, 46, 20), fill=(100, 200, 120, 255), width=2)
        frames.append(compose(shift(pose, lean // 2, -1), draw))
    return frames


def act_fit(idle, play):
    frames = []
    for i in range(8):
        up = (i % 2) == 0
        pose = play if up else idle
        dy = -5 if up else 0
        def draw(d, fr, i=i):
            d.ellipse((44, 18, 47, 24), fill=(160, 120, 255, 220))
            d.ellipse((50, 22, 53, 26), fill=(160, 120, 255, 200))
        frames.append(compose(shift(pose, (1 if up else -1), dy), draw))
    return frames


def act_travel(idle, play):
    frames = []
    for i in range(8):
        pose = play if i in (2, 3, 4) else idle
        lean = min(i, 8 - i)
        fr = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
        d = ImageDraw.Draw(fr)
        px = 4 + i
        d.rectangle((px, 10, px + 10, 13), fill=(70, 160, 230, 240))
        d.rectangle((px + 5, 7, px + 8, 16), fill=(70, 160, 230, 240))
        d.rounded_rectangle((4 + i // 2, 46, 16 + i // 2, 56), radius=2, fill=(90, 90, 100, 240))
        fr.alpha_composite(shift(pose, lean // 2, 0))
        frames.append(fr)
    return frames


ACTIONS = [
    ("feed", act_feed, 130),
    ("play", act_play, 100),
    ("clean", act_clean, 120),
    ("nap", act_nap, 180),
    ("fish", act_fish, 130),
    ("read", act_read, 160),
    ("bath", act_bath, 140),
    ("shop", act_shop, 120),
    ("picnic", act_picnic, 140),
    ("sing", act_sing, 110),
    ("stretch", act_stretch, 130),
    ("fit", act_fit, 100),
    ("travel", act_travel, 120),
]


def emit_c(all_keyframes: list[tuple[str, list[bytes]]]) -> None:
    lines = [
        '#include "pet_act_anims.h"',
        "",
    ]
    for name, frames in all_keyframes:
        for fi, data in enumerate(frames):
            sym = f"pet_act_{name}_f{fi}"
            lines.append(f"const uint8_t {sym}[{FRAME_W * FRAME_H * 2}] = {{")
            for i in range(0, len(data), 16):
                chunk = ", ".join(f"0x{b:02x}" for b in data[i : i + 16])
                lines.append(f"\t{chunk},")
            lines.append("};")
            lines.append("")

    lines.append("const pet_act_anim_t pet_act_anims[PET_ACT_ANIM_COUNT] = {")
    for name, frames in all_keyframes:
        ptrs = ", ".join(f"pet_act_{name}_f{fi}" for fi in range(len(frames)))
        lines.append(f"\t{{ .frames = {{ {ptrs} }} }},")
    lines.append("};")
    lines.append("")
    OUT_C.write_text("\n".join(lines), encoding="utf-8")

    hdr = f"""#pragma once

#include <stdint.h>

#define PET_ACT_ANIM_COUNT  {len(all_keyframes)}
#define PET_ACT_ANIM_FRAMES {KEYFRAMES}
#define PET_ACT_FRAME_W     {FRAME_W}
#define PET_ACT_FRAME_H     {FRAME_H}

typedef struct {{
    const uint8_t *frames[PET_ACT_ANIM_FRAMES]; /* RGB565 LE, chroma-keyed */
}} pet_act_anim_t;

extern const pet_act_anim_t pet_act_anims[PET_ACT_ANIM_COUNT];
"""
    OUT_H.write_text(hdr, encoding="utf-8")
    print(f"Wrote {OUT_C.name} / {OUT_H.name}")


def main() -> None:
    idle = load_pose("idle")
    blink = load_pose("blink")
    play = load_pose("play")
    feed = load_pose("feed")
    clean = load_pose("clean")

    builders = {
        "feed": lambda: act_feed(idle, feed, blink),
        "play": lambda: act_play(idle, play),
        "clean": lambda: act_clean(idle, clean),
        "nap": lambda: act_nap(idle, blink),
        "fish": lambda: act_fish(idle, play),
        "read": lambda: act_read(idle, blink),
        "bath": lambda: act_bath(idle, clean),
        "shop": lambda: act_shop(idle, play),
        "picnic": lambda: act_picnic(idle, feed),
        "sing": lambda: act_sing(idle, play, blink),
        "stretch": lambda: act_stretch(idle, play),
        "fit": lambda: act_fit(idle, play),
        "travel": lambda: act_travel(idle, play),
    }

    keyframes_out: list[tuple[str, list[bytes]]] = []
    for name, _fn, dur in ACTIONS:
        frames = builders[name]()
        make_gif(frames, GIF_DIR / f"pet_act_{name}.gif", dur)
        # pick 4 evenly spaced keyframes for device
        idxs = [0, len(frames) // 3, (2 * len(frames)) // 3, len(frames) - 1]
        kfs = [to_rgb565(frames[i]) for i in idxs]
        keyframes_out.append((name, kfs))
        # also save preview strip png of keyframe 2
        frames[idxs[2]].save(GIF_DIR / f"pet_act_{name}_preview.png")

    emit_c(keyframes_out)
    total = sum(len(b) for _, fs in keyframes_out for b in fs)
    print(f"Embedded anim data: {total} bytes ({total/1024:.1f} KB)")


if __name__ == "__main__":
    main()