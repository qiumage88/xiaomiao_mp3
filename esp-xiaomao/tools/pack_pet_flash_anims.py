# -*- coding: utf-8 -*-
"""Pack aigengtu sheets into flash-embedded pet_act_anims + idle sprites + GIFs.

Outputs:
  components/xiaomiao_pages/pet_act_anims.c/.h
  components/xiaomiao_pages/pet_sprites.*
  img/img_pet/gif/pet_act_*.gif
"""
from __future__ import annotations

from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "img" / "img_pet" / "ref_sheets"
GIF_DIR = ROOT / "img" / "img_pet" / "gif"
PNG_DIR = ROOT / "img" / "img_pet"
OUT_C = ROOT / "components" / "xiaomiao_pages" / "pet_act_anims.c"
OUT_H = ROOT / "components" / "xiaomiao_pages" / "pet_act_anims.h"
SPR_C = ROOT / "components" / "xiaomiao_pages" / "pet_sprites.c"
SPR_H = ROOT / "components" / "xiaomiao_pages" / "pet_sprites.h"

FRAME = 56
KEYFRAMES = 12
CHROMA = 0x07E0
CELL_W, CELL_H = 640, 360
HOLD_TICKS = 2
ALPHA_ON = 96

# Order MUST match s_act_defs[] in pet_page.c
ACTIONS = [
    ("feed", "dsh", "吃午餐"),
    ("play", "dsh", "三球抛接"),
    ("clean", "dsh1", "拧干湿抹布"),
    ("medicine", "dsh", "原地小憩沉眠"),
    ("lights", "dsh", "原地小憩沉眠"),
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

SPRITE_SRC = {
    "idle": ("dsh1", "走路", 0.08),
    "blink": ("dsh1", "走路", 0.12),
    "play": ("dsh", "三球抛接", 0.45),
    "feed": ("dsh", "吃午餐", 0.40),
    "clean": ("dsh1", "拧干湿抹布", 0.35),
    "sad": ("dsh", "原地小憩沉眠", 0.55),
}


def sheet_path(pack: str, name: str) -> Path:
    return CACHE / f"{pack}_{name.replace('/', '_')}.webp"


def slice_sheet(path: Path) -> list[Image.Image]:
    im = Image.open(path).convert("RGBA")
    W, H = im.size
    cols, rows = W // CELL_W, H // CELL_H
    frames: list[Image.Image] = []
    for r in range(rows):
        for c in range(cols):
            cell = im.crop((c * CELL_W, r * CELL_H, (c + 1) * CELL_W, (r + 1) * CELL_H))
            alpha = cell.split()[-1]
            if alpha.getextrema()[1] < 20:
                continue
            bbox = alpha.getbbox()
            if not bbox:
                continue
            cropped = cell.crop(bbox)
            side = max(cropped.size)
            pad = int(side * 0.04)
            canvas = Image.new("RGBA", (side + pad * 2, side + pad * 2), (0, 0, 0, 0))
            canvas.paste(
                cropped,
                (pad + (side - cropped.size[0]) // 2, pad + (side - cropped.size[1]) // 2),
                cropped,
            )
            frames.append(canvas)
    return frames


def pick_indices(n: int, k: int) -> list[int]:
    if n <= 0:
        return []
    if n <= k:
        return list(range(n))
    lo = max(0, int(n * 0.02))
    hi = min(n - 1, int(n * 0.98))
    span = max(1, hi - lo)
    return [lo + int(i * span / (k - 1)) for i in range(k)]


def fit_frame(img: Image.Image, size: int = FRAME) -> Image.Image:
    return img.resize((size, size), Image.Resampling.LANCZOS)


def to_rgb565(img: Image.Image) -> bytes:
    img = fit_frame(img).convert("RGBA")
    out = bytearray()
    for y in range(FRAME):
        for x in range(FRAME):
            r, g, b, a = img.getpixel((x, y))
            if a < ALPHA_ON:
                px = CHROMA
            else:
                px = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
                if px == CHROMA:
                    px = 0x06E0
            out.append(px & 0xFF)
            out.append((px >> 8) & 0xFF)
    return bytes(out)


def to_rgb565_alpha(img: Image.Image) -> tuple[list[int], list[int]]:
    img = fit_frame(img).convert("RGBA")
    rgb: list[int] = []
    alpha_bits: list[int] = []
    byte = 0
    bit = 7
    for y in range(FRAME):
        for x in range(FRAME):
            r, g, b, a = img.getpixel((x, y))
            on = a >= ALPHA_ON
            px = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            if on and px == CHROMA:
                px = 0x06E0
            if not on:
                px = CHROMA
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


def make_blink(idle: Image.Image) -> Image.Image:
    fr = idle.copy().convert("RGBA")
    d = ImageDraw.Draw(fr)
    w, h = fr.size
    y0, y1 = int(h * 0.34), int(h * 0.42)
    x0, x1 = int(w * 0.30), int(w * 0.70)
    for y in range(y0, y1):
        for x in range(x0, x1):
            r, g, b, a = fr.getpixel((x, y))
            if a < 40:
                continue
            if b > r and b > 80:
                fr.putpixel((x, y), (r // 3, g // 3, b // 3, a))
    d.line(
        (int(w * 0.34), int(h * 0.38), int(w * 0.44), int(h * 0.38)),
        fill=(40, 40, 70, 220),
        width=max(1, h // 64),
    )
    d.line(
        (int(w * 0.56), int(h * 0.38), int(w * 0.66), int(h * 0.38)),
        fill=(40, 40, 70, 220),
        width=max(1, h // 64),
    )
    return fr


def make_gif(frames: list[Image.Image], path: Path, duration: int = 100) -> None:
    GIF_DIR.mkdir(parents=True, exist_ok=True)
    bg = (232, 240, 255, 255)
    comps = []
    for fr in frames:
        fitted = fit_frame(fr, 56)
        base = Image.new("RGBA", (64, 64), bg)
        base.alpha_composite(fitted, ((64 - 56) // 2, (64 - 56) // 2))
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


def emit_anims(all_keyframes: list[tuple[str, list[bytes]]]) -> None:
    lines = ['#include "pet_act_anims.h"', ""]
    for name, frames in all_keyframes:
        for fi, data in enumerate(frames):
            sym = f"pet_act_{name}_f{fi}"
            lines.append(f"const uint8_t {sym}[{FRAME * FRAME * 2}] = {{")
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
#define PET_ACT_FRAME_W     {FRAME}
#define PET_ACT_FRAME_H     {FRAME}
#define PET_ACT_HOLD_TICKS  {HOLD_TICKS}

typedef struct {{
    const uint8_t *frames[PET_ACT_ANIM_FRAMES]; /* RGB565 LE, chroma-keyed */
}} pet_act_anim_t;

extern const pet_act_anim_t pet_act_anims[PET_ACT_ANIM_COUNT];
"""
    OUT_H.write_text(hdr, encoding="utf-8")
    total = sum(len(b) for _, fs in all_keyframes for b in fs)
    print(f"Wrote {OUT_C.name} / {OUT_H.name} ({total / 1024:.1f} KB)")


def emit_sprites(fitted: dict[str, Image.Image]) -> None:
    names = ["idle", "blink", "play", "feed", "clean", "sad"]
    sprites = {n: to_rgb565_alpha(fitted[n]) for n in names}
    lines = [
        '#include "pet_sprites.h"',
        "",
        f"#define PET_SPRITE_W  {FRAME}",
        f"#define PET_SPRITE_H  {FRAME}",
        "",
    ]
    for name, (rgb, alpha) in sprites.items():
        lines.append(f"const uint8_t pet_spr_{name}_rgb[] = {{")
        for i in range(0, len(rgb), 16):
            chunk = ", ".join(f"0x{b:02x}" for b in rgb[i : i + 16])
            lines.append(f"\t{chunk},")
        lines += ["};", f"const uint8_t pet_spr_{name}_a[] = {{"]
        for i in range(0, len(alpha), 16):
            chunk = ", ".join(f"0x{b:02x}" for b in alpha[i : i + 16])
            lines.append(f"\t{chunk},")
        lines += ["};", ""]
    lines.append("const pet_sprite_t pet_sprites[PET_SPR_COUNT] = {")
    for name in names:
        lines.append(
            f"\t[PET_SPR_{name.upper()}] = {{ .rgb = pet_spr_{name}_rgb, "
            f".alpha = pet_spr_{name}_a }},"
        )
    lines += ["};", ""]
    SPR_C.write_text("\n".join(lines), encoding="utf-8")
    enum_lines = ",\n".join(f"    PET_SPR_{n.upper()}" for n in names)
    SPR_H.write_text(
        f"""#pragma once

#include <stdint.h>

#define PET_SPRITE_W  {FRAME}
#define PET_SPRITE_H  {FRAME}

typedef enum {{
{enum_lines},
    PET_SPR_COUNT
}} pet_sprite_id_t;

typedef struct {{
    const uint8_t *rgb;   /* RGB565 LE, W*H*2 */
    const uint8_t *alpha; /* 1bit MSB-first packed */
}} pet_sprite_t;

extern const pet_sprite_t pet_sprites[PET_SPR_COUNT];
""",
        encoding="utf-8",
    )
    print(f"Wrote {SPR_C.name} / {SPR_H.name}")


def main() -> None:
    PNG_DIR.mkdir(parents=True, exist_ok=True)
    sheet_cache: dict[tuple[str, str], list[Image.Image]] = {}
    keyframes_out: list[tuple[str, list[bytes]]] = []
    for act, pack, name in ACTIONS:
        key = (pack, name)
        if key not in sheet_cache:
            path = sheet_path(pack, name)
            if not path.exists():
                raise SystemExit(f"missing sheet {path}")
            sheet_cache[key] = slice_sheet(path)
            print(f"  sheet {name}: {len(sheet_cache[key])} frames")
        frames = sheet_cache[key]
        idxs = pick_indices(len(frames), KEYFRAMES)
        picked = [frames[i] for i in idxs]
        keyframes_out.append((act, [to_rgb565(fr) for fr in picked]))
        make_gif(picked, GIF_DIR / f"pet_act_{act}.gif", duration=100)
    emit_anims(keyframes_out)

    fitted: dict[str, Image.Image] = {}
    for spr, (pack, name, t) in SPRITE_SRC.items():
        key = (pack, name)
        if key not in sheet_cache:
            sheet_cache[key] = slice_sheet(sheet_path(pack, name))
        frs = sheet_cache[key]
        fitted[spr] = frs[int(t * (len(frs) - 1))]
    fitted["blink"] = make_blink(fitted["idle"])
    for name, img in fitted.items():
        fit_frame(img, 56).save(PNG_DIR / f"pet_{name}.png")
    emit_sprites(fitted)
    print("Done — anims embedded in flash (pet_act_anims.c)")


if __name__ == "__main__":
    main()
