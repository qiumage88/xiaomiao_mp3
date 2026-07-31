#!/usr/bin/env python3
"""Download Espressif ESP-TTS ESP32 libs + full xiaoxin voice; extract template .obj."""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = "https://cdn.jsdelivr.net/gh/espressif/esp-sr@master/esp-tts/esp_tts_chinese"
LIBDIR = ROOT / "components/esp_tts_chinese/lib/esp32"

ASSETS = [
    (
        f"{BASE}/esp32/libesp_tts_chinese.a",
        LIBDIR / "libesp_tts_chinese.a",
        1_000_000,
    ),
    (
        f"{BASE}/esp_tts_voice_data_xiaoxin.dat",
        ROOT / "components/esp_tts_chinese/voice/esp_tts_voice_data_xiaoxin.dat",
        3_500_000,
    ),
]


def fetch(url: str, dest: Path, min_size: int) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists() and dest.stat().st_size >= min_size:
        print(f"OK exists {dest} ({dest.stat().st_size} bytes)")
        return
    print(f"GET {url}")
    print(f" -> {dest}")
    urllib.request.urlretrieve(url, dest)
    size = dest.stat().st_size
    if size < min_size:
        dest.unlink(missing_ok=True)
        raise SystemExit(f"Download too small ({size} bytes): {url}")
    print(f"OK {size} bytes")


def find_ar() -> str:
    which = shutil.which("xtensa-esp-elf-ar")
    if which:
        return which
    candidates = list(Path.home().joinpath(".espressif/tools/xtensa-esp-elf").glob("**/xtensa-esp-elf-ar.exe"))
    if candidates:
        return str(candidates[0])
    raise SystemExit("xtensa-esp-elf-ar not found; activate ESP-IDF first")


def ensure_template_obj() -> None:
    dest = LIBDIR / "esp_tts_voice_template.c.obj"
    if dest.exists() and dest.stat().st_size > 1000:
        print(f"OK exists {dest} ({dest.stat().st_size} bytes)")
        return

    xiaole = LIBDIR / "libvoice_set_xiaole.a"
    fetch(f"{BASE}/esp32/libvoice_set_xiaole.a", xiaole, 1_000_000)
    ar = find_ar()
    with tempfile.TemporaryDirectory() as td:
        td_path = Path(td)
        subprocess.check_call([ar, "x", str(xiaole)], cwd=td)
        src = td_path / "esp_tts_voice_template.c.obj"
        if not src.exists():
            raise SystemExit("esp_tts_voice_template.c.obj not found in libvoice_set_xiaole.a")
        shutil.copy2(src, dest)
        print(f"OK extracted {dest} ({dest.stat().st_size} bytes)")
    xiaole.unlink(missing_ok=True)
    print("Removed temporary libvoice_set_xiaole.a")


def main() -> int:
    for url, dest, min_size in ASSETS:
        fetch(url, dest, min_size)
    ensure_template_obj()
    return 0


if __name__ == "__main__":
    sys.exit(main())
