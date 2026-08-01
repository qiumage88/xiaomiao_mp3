#!/usr/bin/env python3
"""Build level TSVs with real IPA phonetics from KyleBing json-sentence packs.

Output columns: word<TAB>phonetic<TAB>meaning
Phonetics keep Unicode IPA (needs lv_font_ipa_12 on device).
"""

from __future__ import annotations

import json
import re
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / "sd_template" / "vocab"
CACHE = Path(__file__).resolve().parent / "_vocab_json"
UA = {"User-Agent": "xiaomiao"}

PACKS = {
    "primary": [
        "PEPXiaoXue3_1.json",
        "PEPXiaoXue3_2.json",
        "PEPXiaoXue4_1.json",
        "PEPXiaoXue4_2.json",
        "PEPXiaoXue5_1.json",
        "PEPXiaoXue5_2.json",
        "PEPXiaoXue6_1.json",
        "PEPXiaoXue6_2.json",
    ],
    "junior": ["ChuZhong_2.json"],
    "senior": ["GaoZhong_2.json"],
    "cet4": ["CET4_1.json"],
    "cet6": ["CET6_1.json"],
}

BASE = (
    "https://cdn.jsdelivr.net/gh/KyleBing/english-vocabulary@master/"
    "json_original/json-sentence/"
)


def clean_phone(s: str) -> str:
    if not s:
        return ""
    # Prefer first variant when source uses "a; b"
    s = s.split(";")[0].strip()
    s = s.strip("/[]")
    # KyleBing mixes ASCII stress/length with IPA marks — normalize.
    s = s.replace("'", "ˈ").replace(":", "ː")
    s = s.replace("\u200b", "").replace("\ufeff", "")
    return s.strip()


def mean_of(item: dict) -> str:
    parts: list[str] = []
    for t in (item.get("translations") or [])[:3]:
        typ = (t.get("type") or "").strip()
        trn = (t.get("translation") or "").strip()
        if not trn:
            continue
        parts.append(f"{typ}. {trn}" if typ else trn)
    return "；".join(parts)[:90]


def load_json(name: str):
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / name
    if path.exists() and path.stat().st_size > 1000:
        print("local", name, flush=True)
        raw = path.read_bytes()
    else:
        url = BASE + name
        print("GET", name, flush=True)
        req = urllib.request.Request(url, headers=UA)
        raw = urllib.request.urlopen(req, timeout=180).read()
        path.write_bytes(raw)
        print(" saved", path.stat().st_size, flush=True)
    data = json.loads(raw.decode("utf-8"))
    if isinstance(data, dict) and "wordList" in data:
        data = data["wordList"]
    if isinstance(data, dict):
        data = list(data.values())
    return data


def format_phone(us: str, uk: str) -> str:
    us = clean_phone(us)
    uk = clean_phone(uk)
    if us and uk and us != uk:
        text = f"/{us}/ /{uk}/"
    elif us:
        text = f"/{us}/"
    elif uk:
        text = f"/{uk}/"
    else:
        return ""
    # Keep short for 160px screen; UTF-8 so count chars not bytes.
    if len(text) > 40:
        # Prefer US only when too long
        if us:
            text = f"/{us}/"
        text = text[:40]
    return text


def main() -> None:
    ROOT.mkdir(parents=True, exist_ok=True)
    word_re = re.compile(r"^[A-Za-z][A-Za-z\-']*$")
    all_symbols: set[str] = set()

    for level, files in PACKS.items():
        seen: dict[str, tuple[str, str, str]] = {}
        for name in files:
            try:
                arr = load_json(name)
            except Exception as exc:  # noqa: BLE001
                print(" fail", name, exc)
                continue
            if not isinstance(arr, list):
                print(" unexpected", type(arr))
                continue
            for item in arr:
                if not isinstance(item, dict):
                    continue
                w = (item.get("word") or "").strip()
                if not w or not word_re.match(w):
                    continue
                key = w.lower()
                if key in seen:
                    continue
                phone = format_phone(item.get("us") or "", item.get("uk") or "")
                meaning = mean_of(item)
                if not meaning:
                    continue
                seen[key] = (w, phone, meaning)
                all_symbols.update(phone)

        lines = [f"# {level}: word<TAB>phonetic<TAB>meaning (Unicode IPA from KyleBing)"]
        for key in sorted(seen.keys()):
            w, p, m = seen[key]
            lines.append(f"{w}\t{p}\t{m}")
        out = ROOT / f"{level}.tsv"
        out.write_text("\n".join(lines) + "\n", encoding="utf-8")
        print(level, len(seen), "->", out, flush=True)
        for row in list(seen.values())[:3]:
            print(" ", row, flush=True)

    # Symbols file for font converter (ASCII + collected IPA)
    for c in range(0x20, 0x7F):
        all_symbols.add(chr(c))
    sym = "".join(sorted(all_symbols, key=ord))
    sym_path = Path(__file__).resolve().parent / "fonts" / "ipa_symbols.txt"
    sym_path.parent.mkdir(parents=True, exist_ok=True)
    sym_path.write_text(sym, encoding="utf-8")
    print("symbols", len(sym), "->", sym_path, flush=True)


if __name__ == "__main__":
    main()
