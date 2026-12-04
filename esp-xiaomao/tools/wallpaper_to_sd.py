#!/usr/bin/env python3
"""Convert wallpaper images to 160x128 RGB565 .bin for the SD card.

Usage:
  python tools/wallpaper_to_sd.py
  python tools/wallpaper_to_sd.py img/img_wallpaper/w06.jpg -o sd_template/wallpaper/w06.bin

Copy the generated .bin files to the card as:
  /sdcard/wallpaper/*.bin
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

from PIL import Image

# Reuse conversion from the C-array tool.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from png_to_lvgl_truecolor import convert  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SRC_DIR = ROOT / "img" / "img_wallpaper"
OUT_DIR = ROOT / "sd_template" / "wallpaper"
EXTS = {".png", ".jpg", ".jpeg", ".bmp", ".webp"}


def safe_stem(name: str) -> str:
    # Prefer ASCII; if Chinese/etc. wiped everything, keep a short hash suffix.
    s = re.sub(r"[^a-zA-Z0-9_-]+", "_", name).strip("_").lower()
    if s:
        return s
    h = abs(hash(name)) % 100000
    return f"wall_{h}"


def write_bin(src: Path, dst: Path, w: int = 160, h: int = 128) -> None:
    data = convert(src, w, h)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(bytes(data))
    print(f"{src.name} -> {dst} ({len(data)} bytes)")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("src", nargs="?", type=Path, help="Single image (default: batch img_wallpaper)")
    ap.add_argument("-o", "--out", type=Path, help="Output .bin path (single-file mode)")
    ap.add_argument("--width", type=int, default=160)
    ap.add_argument("--height", type=int, default=128)
    args = ap.parse_args()

    if args.src:
        out = args.out or (OUT_DIR / f"{safe_stem(args.src.stem)}.bin")
        write_bin(args.src, out, args.width, args.height)
        return

    if not SRC_DIR.is_dir():
        raise SystemExit(f"missing {SRC_DIR}")

    count = 0
    for path in sorted(SRC_DIR.iterdir()):
        if path.suffix.lower() not in EXTS:
            continue
        # Skip keeping a duplicate of the built-in default name if desired —
        # still convert so it can also live on SD.
        out = OUT_DIR / f"{safe_stem(path.stem)}.bin"
        write_bin(path, out, args.width, args.height)
        count += 1

    if count == 0:
        raise SystemExit(f"no images in {SRC_DIR}")
    print(f"Done: {count} file(s) in {OUT_DIR}")
    print("Copy *.bin to the SD card folder: /sdcard/wallpaper/")


if __name__ == "__main__":
    main()
