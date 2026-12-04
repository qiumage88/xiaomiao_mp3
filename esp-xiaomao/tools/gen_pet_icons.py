#!/usr/bin/env python3
"""Generate clearer 20x20 pet HUD icons (4 fill levels) as PNGs."""
from __future__ import annotations
from pathlib import Path
from PIL import Image, ImageDraw

SIZE = 20
OUT = Path(__file__).resolve().parents[1] / "img" / "img_pet" / "icons"

def blank():
    return Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))

def fill_mask(shape, level):
    out = blank()
    out.paste(shape, (0, 0), shape)
    sp = shape.load()
    px = out.load()
    def is_edge(x, y):
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                nx, ny = x + dx, y + dy
                if nx < 0 or ny < 0 or nx >= SIZE or ny >= SIZE or sp[nx, ny][3] < 128:
                    return True
        return False
    if level <= 0:
        for y in range(SIZE):
            for x in range(SIZE):
                if sp[x, y][3] < 128:
                    continue
                if not is_edge(x, y):
                    px[x, y] = (0, 0, 0, 0)
        return out
    frac = {1: 0.35, 2: 0.65, 3: 1.0}[level]
    cut = int(SIZE * (1.0 - frac))
    for y in range(SIZE):
        for x in range(SIZE):
            if sp[x, y][3] < 128:
                continue
            if y < cut:
                if not is_edge(x, y):
                    px[x, y] = (0, 0, 0, 0)
            else:
                px[x, y] = (255, 255, 255, 255)
    return out

def draw_fish():
    im = blank()
    d = ImageDraw.Draw(im)
    d.ellipse((1, 6, 14, 15), fill=(255, 255, 255, 255))
    d.polygon([(13, 10), (19, 4), (19, 16)], fill=(255, 255, 255, 255))
    d.polygon([(8, 6), (11, 2), (13, 7)], fill=(255, 255, 255, 255))
    for y in range(9, 12):
        for x in range(4, 7):
            im.putpixel((x, y), (0, 0, 0, 0))
    return im

def draw_heart():
    im = blank()
    d = ImageDraw.Draw(im)
    d.ellipse((1, 2, 10, 11), fill=(255, 255, 255, 255))
    d.ellipse((9, 2, 18, 11), fill=(255, 255, 255, 255))
    d.polygon([(1, 7), (18, 7), (9, 19)], fill=(255, 255, 255, 255))
    return im

def draw_drop():
    im = blank()
    d = ImageDraw.Draw(im)
    d.polygon([(10, 0), (2, 10), (18, 10)], fill=(255, 255, 255, 255))
    d.ellipse((2, 7, 18, 19), fill=(255, 255, 255, 255))
    for y in range(9, 13):
        for x in range(6, 9):
            im.putpixel((x, y), (0, 0, 0, 0))
    return im

def draw_cross():
    im = blank()
    d = ImageDraw.Draw(im)
    d.rectangle((1, 1, 18, 18), outline=(255, 255, 255, 255))
    d.rectangle((2, 2, 17, 17), outline=(255, 255, 255, 255))
    d.rectangle((8, 3, 11, 16), fill=(255, 255, 255, 255))
    d.rectangle((3, 8, 16, 11), fill=(255, 255, 255, 255))
    return im

def save_levels(kind, shape):
    OUT.mkdir(parents=True, exist_ok=True)
    for lv in range(4):
        img = fill_mask(shape, lv)
        path = OUT / ("pet_icon_%s_%d.png" % (kind, lv))
        img.save(path)
        print("wrote", path.name, img.size)

def main():
    save_levels("hunger", draw_fish())
    save_levels("mood", draw_heart())
    save_levels("clean", draw_drop())
    save_levels("health", draw_cross())

if __name__ == "__main__":
    main()