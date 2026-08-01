#!/usr/bin/env python3
"""Generate recite-style Chinese MP3s for idiom/poem decks via edge-tts.

Edge-TTS raw output is typically 24 kHz mono. The device I2S default (and
Bluetooth A2DP) expect ~44.1 kHz — playing 24 kHz PCM at 44.1 kHz sounds
pitch-shifted. After synthesis we always re-encode to 44100 Hz stereo.

Requires: pip install edge-tts, and ffmpeg on PATH.

Examples:
  python tools/fetch_recite_audio.py --all
  python tools/fetch_recite_audio.py --idiom
  python tools/fetch_recite_audio.py --poem --limit 10
  python tools/fetch_recite_audio.py --reencode-only   # fix existing files
"""

from __future__ import annotations

import argparse
import asyncio
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IDIOM_TSV = ROOT / "sd_template" / "idiom" / "idioms.tsv"
POEM_TSV = ROOT / "sd_template" / "poem" / "poems.tsv"
IDIOM_OUT = ROOT / "sd_template" / "idiom" / "audio"
POEM_OUT = ROOT / "sd_template" / "poem" / "audio"

VOICE = "zh-CN-YunxiNeural"
SPEECH_RATE = "-10%"  # tempo only (not sample rate)
TARGET_HZ = 44100
TARGET_BITRATE = "128k"


def find_ffmpeg() -> str:
    exe = shutil.which("ffmpeg")
    if exe:
        return exe
    raise SystemExit("ffmpeg not found on PATH (needed to resample to 44100 Hz)")


def mp3_sample_rate(path: Path) -> int | None:
    """Best-effort MPEG frame header probe."""
    try:
        data = path.read_bytes()[:8192]
    except OSError:
        return None
    i = 0
    while i + 4 < len(data):
        if data[i] == 0xFF and (data[i + 1] & 0xE0) == 0xE0:
            b1, b2 = data[i + 1], data[i + 2]
            ver = (b1 >> 3) & 3
            sr_idx = (b2 >> 2) & 3
            rates = {
                3: {0: 44100, 1: 48000, 2: 32000},
                2: {0: 22050, 1: 24000, 2: 16000},
                0: {0: 11025, 1: 12000, 2: 8000},
            }
            return rates.get(ver, {}).get(sr_idx)
        i += 1
    return None


def resample_mp3(src: Path, dest: Path, ffmpeg: str) -> None:
    """Rewrite MP3 as 44100 Hz stereo (in-place safe via temp file)."""
    tmp = dest.with_suffix(".res44.tmp.mp3")
    cmd = [
        ffmpeg,
        "-y",
        "-hide_banner",
        "-loglevel",
        "error",
        "-i",
        str(src),
        "-ar",
        str(TARGET_HZ),
        "-ac",
        "2",
        "-b:a",
        TARGET_BITRATE,
        str(tmp),
    ]
    subprocess.run(cmd, check=True)
    if tmp.stat().st_size < 500:
        tmp.unlink(missing_ok=True)
        raise RuntimeError(f"resample produced short file: {dest.name}")
    tmp.replace(dest)


def ensure_44100(path: Path, ffmpeg: str, force: bool = False) -> str:
    """Return 'ok' if converted, 'skip' if already 44100."""
    if not path.is_file() or path.stat().st_size < 500:
        return "missing"
    sr = mp3_sample_rate(path)
    if not force and sr == TARGET_HZ:
        return "skip"
    resample_mp3(path, path, ffmpeg)
    return "ok"


def load_idioms(path: Path) -> list[tuple[str, str]]:
    rows: list[tuple[str, str]] = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) < 4:
            continue
        iid, word, _py, mean = parts[0].strip(), parts[1].strip(), parts[2], parts[3].strip()
        text = f"{word}。{mean}"
        rows.append((iid, text))
    return rows


def load_poems(path: Path) -> list[tuple[str, str]]:
    rows: list[tuple[str, str]] = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) < 5:
            continue
        pid = parts[0].strip()
        title = parts[1].strip()
        author = parts[2].strip()
        body = parts[4].strip().replace("/", "，")
        text = f"{title}，{author}。{body}。"
        rows.append((pid, text))
    return rows


async def synth_one(text: str, dest: Path, force: bool, ffmpeg: str, retries: int = 5) -> str:
    if dest.exists() and dest.stat().st_size > 1000 and not force:
        # Still fix sample rate if an older 24 kHz file is present.
        try:
            st = ensure_44100(dest, ffmpeg, force=False)
            return "skip" if st == "skip" else "ok"
        except Exception as exc:  # noqa: BLE001
            print(f"  resample {dest.name}: {exc}")
            return "fail"
    try:
        import edge_tts
    except ImportError:
        print("pip install edge-tts", file=sys.stderr)
        raise SystemExit(2)

    dest.parent.mkdir(parents=True, exist_ok=True)
    raw = dest.with_suffix(".raw.tmp.mp3")
    last_err: Exception | None = None
    for attempt in range(1, retries + 1):
        try:
            communicate = edge_tts.Communicate(text, VOICE, rate=SPEECH_RATE)
            await communicate.save(str(raw))
            if raw.stat().st_size < 500:
                raw.unlink(missing_ok=True)
                last_err = RuntimeError("short audio")
                await asyncio.sleep(min(8.0, 0.8 * attempt))
                continue
            resample_mp3(raw, dest, ffmpeg)
            raw.unlink(missing_ok=True)
            return "ok"
        except Exception as exc:  # noqa: BLE001
            last_err = exc
            raw.unlink(missing_ok=True)
            dest.with_suffix(".res44.tmp.mp3").unlink(missing_ok=True)
            print(f"  retry {dest.name} ({attempt}/{retries}): {exc}")
            await asyncio.sleep(min(10.0, 1.2 * attempt))
    print(f"  FAIL {dest.name}: {last_err}")
    return "fail"


async def run_jobs(
    jobs: list[tuple[str, str, Path]], force: bool, delay: float, ffmpeg: str
) -> tuple[int, int, int]:
    ok = skip = fail = 0
    for i, (_sid, text, dest) in enumerate(jobs, 1):
        status = await synth_one(text, dest, force, ffmpeg)
        if status == "ok":
            ok += 1
            print(f"  OK   {dest.name} ({dest.stat().st_size} bytes) [{i}/{len(jobs)}]")
        elif status == "skip":
            skip += 1
            if i <= 5 or i % 50 == 0:
                print(f"  skip {dest.name}")
        else:
            fail += 1
            print(f"  FAIL {dest.name}")
        if delay > 0:
            await asyncio.sleep(delay)
    return ok, skip, fail


def reencode_existing(force: bool) -> int:
    ffmpeg = find_ffmpeg()
    files = sorted(IDIOM_OUT.glob("*.mp3")) + sorted(POEM_OUT.glob("*.mp3"))
    ok = skip = fail = 0
    print(f"reencode {len(files)} files -> {TARGET_HZ} Hz stereo", flush=True)
    for i, path in enumerate(files, 1):
        try:
            st = ensure_44100(path, ffmpeg, force=force)
            if st == "ok":
                ok += 1
                if ok <= 5 or i % 50 == 0:
                    print(f"  OK   {path.name} [{i}/{len(files)}]")
            elif st == "skip":
                skip += 1
            else:
                fail += 1
                print(f"  FAIL {path.name}")
        except Exception as exc:  # noqa: BLE001
            fail += 1
            print(f"  FAIL {path.name}: {exc}")
    print(f"Done: ok={ok} skip={skip} fail={fail}", flush=True)
    return 1 if fail else 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--idiom", action="store_true")
    ap.add_argument("--poem", action="store_true")
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--delay", type=float, default=0.15)
    ap.add_argument(
        "--reencode-only",
        action="store_true",
        help="only resample existing MP3s to 44100 Hz (no TTS download)",
    )
    args = ap.parse_args()

    if args.reencode_only:
        return reencode_existing(force=args.force)

    ffmpeg = find_ffmpeg()
    do_idiom = args.all or args.idiom or (not args.poem and not args.idiom and not args.all)
    do_poem = args.all or args.poem or (not args.poem and not args.idiom and not args.all)
    if args.all:
        do_idiom = do_poem = True

    jobs: list[tuple[str, str, Path]] = []
    if do_idiom:
        if not IDIOM_TSV.is_file():
            print("missing", IDIOM_TSV, file=sys.stderr)
            return 1
        for iid, text in load_idioms(IDIOM_TSV):
            jobs.append((iid, text, IDIOM_OUT / f"{iid}.mp3"))
    if do_poem:
        if not POEM_TSV.is_file():
            print("missing", POEM_TSV, file=sys.stderr)
            return 1
        for pid, text in load_poems(POEM_TSV):
            jobs.append((pid, text, POEM_OUT / f"{pid}.mp3"))

    if args.limit > 0:
        jobs = jobs[: args.limit]
    print(
        f"jobs={len(jobs)} voice={VOICE} speech_rate={SPEECH_RATE} sample={TARGET_HZ}Hz",
        flush=True,
    )
    ok, skip, fail = asyncio.run(run_jobs(jobs, args.force, args.delay, ffmpeg))
    print(f"Done: ok={ok} skip={skip} fail={fail}", flush=True)
    return 1 if fail else 0


if __name__ == "__main__":
    raise SystemExit(main())
