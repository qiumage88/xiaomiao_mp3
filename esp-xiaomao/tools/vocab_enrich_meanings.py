#!/usr/bin/env python3
"""Enrich short vocab meanings from richer decks (senior/junior).

Keeps each deck's word list and order; upgrades phonetic/meaning columns when
the donor entry is clearly richer. Also regenerates *_shuf.tsv copies.
"""

from __future__ import annotations

import random
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / "sd_template" / "vocab"
POS_RE = re.compile(r"^(?:n|v|adj|adv|prep|conj|pron|art|num|int|aux|vt|vi)\.", re.I)


def clean_phone(s: str) -> str:
    s = (s or "").replace("\u200b", "").replace("\ufeff", "").strip()
    return s


def load_tsv(path: Path) -> tuple[str | None, list[tuple[str, str, str]]]:
    header = None
    rows: list[tuple[str, str, str]] = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        if line.startswith("#"):
            if header is None:
                header = line
            continue
        parts = line.split("\t")
        word = parts[0].strip() if parts else ""
        phone = clean_phone(parts[1] if len(parts) > 1 else "")
        meaning = (parts[2] if len(parts) > 2 else "").strip()
        if not word:
            continue
        rows.append((word, phone, meaning))
    return header, rows


def score_meaning(m: str) -> int:
    """Higher = richer gloss."""
    if not m:
        return 0
    score = len(m)
    if POS_RE.match(m):
        score += 20
    if "；" in m or ";" in m:
        score += 8
    if "，" in m or "," in m:
        score += 4
    return score


def build_map(paths: list[Path]) -> dict[str, tuple[str, str]]:
    """lowercase word -> (phone, meaning), later files win only if richer."""
    out: dict[str, tuple[str, str]] = {}
    for path in paths:
        if not path.is_file():
            continue
        _, rows = load_tsv(path)
        for word, phone, meaning in rows:
            key = word.lower()
            cur = out.get(key)
            if cur is None or score_meaning(meaning) > score_meaning(cur[1]):
                # Prefer non-empty phone when replacing
                if cur and not phone and cur[0]:
                    phone = cur[0]
                out[key] = (phone, meaning)
            elif cur and not cur[0] and phone:
                out[key] = (phone, cur[1])
    return out


def enrich_file(path: Path, donor: dict[str, tuple[str, str]]) -> tuple[int, int]:
    header, rows = load_tsv(path)
    upgraded_m = 0
    upgraded_p = 0
    new_rows: list[tuple[str, str, str]] = []
    for word, phone, meaning in rows:
        key = word.lower()
        d = donor.get(key)
        if d:
            d_phone, d_mean = d
            if score_meaning(d_mean) > score_meaning(meaning) + 2:
                meaning = d_mean
                upgraded_m += 1
            if (not phone) and d_phone:
                phone = d_phone
                upgraded_p += 1
            elif phone and d_phone and "\u200b" in phone:
                phone = clean_phone(d_phone) or clean_phone(phone)
        phone = clean_phone(phone)
        # Cap for UI buffer (VOCAB_MEAN_MAX=96)
        if len(meaning) > 90:
            meaning = meaning[:90].rstrip("；;，, ")
        new_rows.append((word, phone, meaning))

    lines: list[str] = []
    if header:
        lines.append(header)
    else:
        lines.append(f"# {path.stem}: word<TAB>phonetic<TAB>meaning")
    for word, phone, meaning in new_rows:
        lines.append(f"{word}\t{phone}\t{meaning}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return upgraded_m, upgraded_p


def write_shuf(src: Path, seed: int = 42) -> None:
    header, rows = load_tsv(src)
    rng = random.Random(seed ^ hash(src.stem) & 0xFFFFFFFF)
    shuf = rows[:]
    rng.shuffle(shuf)
    out = src.with_name(src.stem + "_shuf.tsv")
    lines: list[str] = []
    if header:
        lines.append(header.replace(src.stem, src.stem + "_shuf", 1))
    else:
        lines.append(f"# {src.stem}_shuf: word<TAB>phonetic<TAB>meaning")
    for word, phone, meaning in shuf:
        lines.append(f"{word}\t{phone}\t{meaning}")
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("shuf", out.name, len(shuf), flush=True)


def main() -> None:
    senior = ROOT / "senior.tsv"
    junior = ROOT / "junior.tsv"
    # Prefer senior richness, then junior (build_map later files don't auto-win unless richer)
    donor = build_map([junior, senior])
    print("donor entries", len(donor), flush=True)

    targets = ["primary", "junior", "cet4", "cet6"]
    for name in targets:
        path = ROOT / f"{name}.tsv"
        if not path.is_file():
            continue
        # For junior: still fill empty phones / strip ZWSP from senior
        um, up = enrich_file(path, donor)
        print(f"{name}: meaning+={um} phone+={up}", flush=True)

    # senior: only clean ZWSP
    if senior.is_file():
        um, up = enrich_file(senior, {})
        print(f"senior: cleaned meaning+={um} phone+={up}", flush=True)

    for name in ["primary", "junior", "senior", "cet4", "cet6"]:
        path = ROOT / f"{name}.tsv"
        if path.is_file():
            write_shuf(path)


if __name__ == "__main__":
    main()
