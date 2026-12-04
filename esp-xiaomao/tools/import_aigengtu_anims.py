# -*- coding: utf-8 -*-
"""Download aigengtu.com whale-maid action sheets and rebuild pet GIFs + keyframes."""
from __future__ import annotations

import urllib.request
from io import BytesIO
from pathlib import Path
from urllib.parse import quote

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
GIF_DIR = ROOT / "img" / "img_pet" / "gif"
CACHE = ROOT / "img" / "img_pet" / "ref_sheets"
OUT_C = ROOT / "components" / "xiaomiao_pages" / "pet_act_anims.c"
OUT_H = ROOT / "components" / "xiaomiao_pages" / "pet_act_anims.h"

FRAME_W = 48
FRAME_H = 48
KEYFRAMES = 4
GIF_FRAMES = 8
CHROMA = 0x07E0
CELL_W = 640
CELL_H = 360

# Map our action id -> (pack, Chinese action name on aigengtu)
ACTIONS = [
    ("feed", "dsh", "吃午餐"),
    ("play", "dsh", "三球抛接"),
    ("clean", "dsh1", "拧干湿抹布"),
    ("nap", "dsh", "原地小憩沉眠"),
    ("fish", "dsh1", "钓鱼"),
    ("read", "dsh", "轻快记录"),
    ("bath", "dsh1", "洗脸"),
    ("shop", "dsh1", "收纳行李箱"),
    ("picnic", "dsh1", "搭帐篷"),
    ("sing", "dsh1", "唱歌-清唱"),
    ("stretch", "dsh", "超大伸懒腰"),
    ("fit", "dsh1", "开合跳"),
    ("travel", "dsh1", "走路"),
]


def download(pack: str, name: str) -> Path:
    CACHE.mkdir(parents=True, exist_ok=True)
    safe = name.replace("/", "_")
    path = CACHE / f"{pack}_{safe}.webp"
    if path.exists() and path.stat().st_size > 10000:
        return path
    url = f"https://img.aigengtu.com/pets/{pack}/{quote(name)}.webp"
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": "Mozilla/5.0",
            "Referer": "https://aigengtu.com/pet-anims",
        },
    )
    print(f"GET {name} ...")
    data = urllib.request.urlopen(req, timeout=180).read()
    path.write_bytes(data)
    print(f"  saved {path.name} ({len(data)} bytes)")
    return path


def slice_sheet(path: Path) -> list[Image.Image]:
    im = Image.open(path).convert("RGBA")
    W, H = im.size
    cols = W // CELL_W
    rows = H // CELL_H
    frames: list[Image.Image] = []
    for r in range(rows):
        for c in range(cols):
            cell = im.crop((c * CELL_W, r * CELL_H, (c + 1) * CELL_W, (r + 1) * CELL_H))
            # skip nearly empty
            alpha = cell.split()[-1]
            if alpha.getextrema()[1] < 20:
                continue
            # bbox trim then pad square
            bbox = alpha.getbbox()
            if not bbox:
                continue
            cropped = cell.crop(bbox)
            side = max(cropped.size)
            canvas = Image.new("RGBA", (side, side), (0, 0, 0, 0))
            canvas.paste(cropped, ((side - cropped.size[0]) // 2, (side - cropped.size[1]) // 2), cropped)
            frames.append(canvas)
    return frames


def pick_indices(n: int, k: int) -> list[int]:
    if n <= k:
        return list(range(n))
    return [int(i * (n - 1) / (k - 1)) for i in range(k)]


def make_gif(frames: list[Image.Image], path: Path, duration: int = 120) -> None:
    GIF_DIR.mkdir(parents=True, exist_ok=True)
    bg = (232, 240, 255, 255)
    comps = []
    for fr in frames:
        fitted = fr.resize((64, 64), Image.Resampling.LANCZOS)
        base = Image.new("RGBA", (64, 64), bg)
        base.alpha_composite(fitted)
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


def emit_c(all_keyframes: list[tuple[str, list[bytes]]]) -> None:
    lines = ['#include "pet_act_anims.h"', ""]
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
    total = sum(len(b) for _, fs in all_keyframes for b in fs)
    print(f"Wrote {OUT_C.name} / {OUT_H.name} ({total/1024:.1f} KB)")


def main() -> None:
    keyframes_out: list[tuple[str, list[bytes]]] = []
    for act, pack, name in ACTIONS:
        sheet = download(pack, name)
        frames = slice_sheet(sheet)
        print(f"  {act}: {len(frames)} frames from {name}")
        if len(frames) < 2:
            raise SystemExit(f"too few frames for {act}")
        gif_idx = pick_indices(len(frames), min(GIF_FRAMES, len(frames)))
        make_gif([frames[i] for i in gif_idx], GIF_DIR / f"pet_act_{act}.gif")
        kf_idx = pick_indices(len(frames), KEYFRAMES)
        keyframes_out.append((act, [to_rgb565(frames[i]) for i in kf_idx]))
        frames[kf_idx[min(2, len(kf_idx) - 1)]].resize((64, 64)).save(
            GIF_DIR / f"pet_act_{act}_preview.png"
        )
    emit_c(keyframes_out)


if __name__ == "__main__":
    main()