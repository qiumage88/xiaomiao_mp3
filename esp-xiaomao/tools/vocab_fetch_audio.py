#!/usr/bin/env python3
"""Fetch US/UK vocabulary pronunciation MP3s for XiaoMiao.

Layout (matches firmware):
  vocab/audio/us/<word>.mp3   # Youdao type=2
  vocab/audio/uk/<word>.mp3   # Youdao type=1

Examples:
  python tools/vocab_fetch_audio.py --tsv sd_template/vocab/primary.tsv
  python tools/vocab_fetch_audio.py --all-levels
  python tools/vocab_fetch_audio.py --all-levels --limit 50
"""

from __future__ import annotations

import argparse
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_OUT = ROOT / "sd_template" / "vocab" / "audio"
LEVEL_TSVS = [
    ROOT / "sd_template" / "vocab" / "primary.tsv",
    ROOT / "sd_template" / "vocab" / "junior.tsv",
    ROOT / "sd_template" / "vocab" / "senior.tsv",
    ROOT / "sd_template" / "vocab" / "cet4.tsv",
    ROOT / "sd_template" / "vocab" / "cet6.tsv",
]
UA = "Mozilla/5.0 (compatible; XiaoMiaoVocab/1.2)"


def stem_word(word: str) -> str:
    return re.sub(r"[^a-z0-9]", "", word.strip().lower())


def load_words(tsv: Path) -> list[str]:
    words: list[str] = []
    for line in tsv.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        raw = line.split("\t", 1)[0].strip()
        s = stem_word(raw)
        if s and s not in words:
            words.append(s)
    return words


def fetch_youdao(word: str, out: Path, accent: int, retries: int = 4) -> bool:
    url = "https://dict.youdao.com/dictvoice?" + urllib.parse.urlencode(
        {"audio": word, "type": str(accent)}
    )
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    last_err: Exception | None = None
    for attempt in range(1, retries + 1):
        try:
            with urllib.request.urlopen(req, timeout=30) as resp:
                data = resp.read()
                ctype = (resp.headers.get("Content-Type") or "").lower()
            if len(data) < 200 or b"<html" in data[:200].lower() or "text/html" in ctype:
                print(f"  FAIL {out.name}: bad payload ({len(data)} {ctype})")
                return False
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_bytes(data)
            print(f"  OK   {out.relative_to(out.parents[1])} ({len(data)} bytes)")
            return True
        except (urllib.error.URLError, TimeoutError, ConnectionError, OSError) as exc:
            last_err = exc
            wait = min(8.0, 0.8 * attempt)
            print(f"  retry {out.name} ({attempt}/{retries}): {exc}")
            time.sleep(wait)
    print(f"  FAIL {out.name}: {last_err}")
    return False


def fetch_word(word: str, out_dir: Path, force: bool, delay: float) -> tuple[int, int, int]:
    ok = skip = fail = 0
    jobs = (
        (out_dir / "us" / f"{word}.mp3", 2),
        (out_dir / "uk" / f"{word}.mp3", 1),
    )
    for dest, accent in jobs:
        if dest.exists() and dest.stat().st_size > 200 and not force:
            print(f"  skip {dest.parent.name}/{dest.name}")
            skip += 1
            continue
        if fetch_youdao(word, dest, accent):
            ok += 1
        else:
            fail += 1
        time.sleep(delay)
    return ok, skip, fail


def migrate_legacy(out_dir: Path) -> int:
    """Move word.us.mp3 / word.uk.mp3 into us/ uk/ folders."""
    moved = 0
    for p in out_dir.glob("*.us.mp3"):
        stem = p.name[: -len(".us.mp3")]
        dest = out_dir / "us" / f"{stem}.mp3"
        dest.parent.mkdir(parents=True, exist_ok=True)
        if not dest.exists():
            p.replace(dest)
            moved += 1
            print(f"  move {p.name} -> us/{stem}.mp3")
        else:
            p.unlink(missing_ok=True)
    for p in out_dir.glob("*.uk.mp3"):
        stem = p.name[: -len(".uk.mp3")]
        dest = out_dir / "uk" / f"{stem}.mp3"
        dest.parent.mkdir(parents=True, exist_ok=True)
        if not dest.exists():
            p.replace(dest)
            moved += 1
            print(f"  move {p.name} -> uk/{stem}.mp3")
        else:
            p.unlink(missing_ok=True)
    return moved


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tsv", type=Path, action="append", help="TSV path (repeatable)")
    ap.add_argument("--all-levels", action="store_true", help="all primary..cet6")
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT)
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--delay", type=float, default=0.25)
    ap.add_argument("--limit", type=int, default=0, help="max words (0=all)")
    ap.add_argument("--migrate-only", action="store_true", help="only rearrange legacy files")
    args = ap.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "us").mkdir(exist_ok=True)
    (args.out / "uk").mkdir(exist_ok=True)

    moved = migrate_legacy(args.out)
    if moved:
        print(f"Migrated {moved} legacy files into us/ uk/")
    if args.migrate_only:
        return 0

    tsvs: list[Path] = []
    if args.all_levels:
        tsvs.extend(LEVEL_TSVS)
    if args.tsv:
        tsvs.extend(args.tsv)
    if not tsvs:
        tsvs = [ROOT / "sd_template" / "vocab" / "primary.tsv"]

    words: list[str] = []
    for tsv in tsvs:
        if not tsv.is_file():
            print(f"missing {tsv}", file=sys.stderr)
            continue
        for w in load_words(tsv):
            if w not in words:
                words.append(w)
    if args.limit > 0:
        words = words[: args.limit]

    print(f"Words: {len(words)}  ->  {args.out}/us|uk")

    ok = skip = fail = 0
    for w in words:
        a, b, c = fetch_word(w, args.out, args.force, args.delay)
        ok += a
        skip += b
        fail += c

    print(f"Done: downloaded={ok} skipped={skip} failed={fail}")
    return 0 if fail == 0 else 2


if __name__ == "__main__":
    raise SystemExit(main())
