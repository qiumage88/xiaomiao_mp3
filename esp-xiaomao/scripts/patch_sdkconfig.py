#!/usr/bin/env python3
"""Apply BT-only radio and LWIP sdkconfig patches before/after Kconfig."""

from __future__ import annotations

import re
import sys
from pathlib import Path

# menuconfig minimum for TCP snd/wnd is 2440 (2x MSS); 2880 ~= prior rx/tx shrink target.
_TRIM_REPLACEMENTS = [
    (r"CONFIG_LWIP_TCP_SND_BUF_DEFAULT=\d+", "CONFIG_LWIP_TCP_SND_BUF_DEFAULT=2880"),
    (r"CONFIG_LWIP_TCP_WND_DEFAULT=\d+", "CONFIG_LWIP_TCP_WND_DEFAULT=2880"),
    (r"CONFIG_LWIP_TCPIP_RECVMBOX_SIZE=\d+", "CONFIG_LWIP_TCPIP_RECVMBOX_SIZE=8"),
    (r"CONFIG_LWIP_IP_REASS_MAX_PBUFS=\d+", "CONFIG_LWIP_IP_REASS_MAX_PBUFS=10"),
    (r"CONFIG_LWIP_LOOPBACK_MAX_PBUFS=\d+", "CONFIG_LWIP_LOOPBACK_MAX_PBUFS=4"),
    (r"CONFIG_LWIP_TCP_OOSEQ_MAX_PBUFS=\d+", "CONFIG_LWIP_TCP_OOSEQ_MAX_PBUFS=2"),
    (r"CONFIG_LWIP_WND_SCALE=y", "# CONFIG_LWIP_WND_SCALE is not set"),
    (r"CONFIG_LWIP_DHCPS=y", "# CONFIG_LWIP_DHCPS is not set"),
]

_RADIO_DISABLE = [
    (r"CONFIG_ESP_WIFI_ENABLED=y", "CONFIG_ESP_WIFI_ENABLED=n"),
    (r"# CONFIG_ESP_WIFI_ENABLED is not set", "CONFIG_ESP_WIFI_ENABLED=n"),
    (r"CONFIG_ESP_COEX_SW_COEXIST_ENABLE=y", "CONFIG_ESP_COEX_SW_COEXIST_ENABLE=n"),
]

_CMAKE_DISABLE = {
    "CONFIG_ESP_WIFI_ENABLED": "",
    "CONFIG_ESP_COEX_SW_COEXIST_ENABLE": "",
    "CONFIG_ESP_WIFI_SW_COEXIST_ENABLE": "",
    "CONFIG_ESP32_WIFI_ENABLED": "",
    "CONFIG_ESP32_WIFI_SW_COEXIST_ENABLE": "",
    "CONFIG_SW_COEXIST_ENABLE": "",
}

_HEADER_DISABLE_PREFIXES = (
    "CONFIG_ESP_WIFI_ENABLED",
    "CONFIG_ESP32_WIFI_ENABLED",
    "CONFIG_ESP_WIFI_SW_COEXIST_ENABLE",
    "CONFIG_ESP32_WIFI_SW_COEXIST_ENABLE",
    "CONFIG_ESP_COEX_SW_COEXIST_ENABLE",
    "CONFIG_SW_COEXIST_ENABLE",
)


def _wifi_disabled(text: str) -> bool:
    return "CONFIG_ESP_WIFI_ENABLED=n" in text or "# CONFIG_ESP_WIFI_ENABLED is not set" in text


def _strip_orphan_wifi_coex(text: str) -> str:
    """Drop stale Wi-Fi/coex child options that would re-enable the parent."""
    if not _wifi_disabled(text):
        return text

    kept: list[str] = []
    for line in text.splitlines():
        if line.startswith("CONFIG_ESP_WIFI_"):
            continue
        if line.startswith("CONFIG_ESP32_WIFI_"):
            continue
        if line.startswith("# CONFIG_ESP_WIFI_") and line != "# CONFIG_ESP_WIFI_ENABLED is not set":
            continue
        if line.startswith("CONFIG_ESP_COEX_"):
            continue
        if line.startswith("# CONFIG_ESP_COEX_") and line != "# CONFIG_ESP_COEX_ENABLED is not set":
            continue
        kept.append(line)

    text = "\n".join(kept)
    if "CONFIG_ESP_WIFI_ENABLED=n" not in text and "# CONFIG_ESP_WIFI_ENABLED is not set" not in text:
        text += "\nCONFIG_ESP_WIFI_ENABLED=n\n"
    if "CONFIG_ESP_COEX_SW_COEXIST_ENABLE=n" not in text:
        text += "CONFIG_ESP_COEX_SW_COEXIST_ENABLE=n\n"
    return text


def _patch_sdkconfig_cmake(path: Path) -> None:
    if not path.is_file():
        return
    text = path.read_text(encoding="utf-8")
    for key, value in _CMAKE_DISABLE.items():
        text = re.sub(rf'set\({key} "[^"]*"\)', f'set({key} "{value}")', text)
    path.write_text(text, encoding="utf-8")


def _patch_sdkconfig_header(path: Path) -> None:
    if not path.is_file():
        return
    kept: list[str] = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if any(line.startswith(f"#define {prefix} ") for prefix in _HEADER_DISABLE_PREFIXES):
            continue
        kept.append(line)
    path.write_text("\n".join(kept) + "\n", encoding="utf-8")


def patch_sdkconfig(path: Path, config_dir: Path | None = None) -> None:
    text = path.read_text(encoding="utf-8")
    for pattern, repl in _TRIM_REPLACEMENTS + _RADIO_DISABLE:
        text = re.sub(pattern, repl, text)
    text = _strip_orphan_wifi_coex(text)
    if not text.endswith("\n"):
        text += "\n"
    path.write_text(text, encoding="utf-8")

    if config_dir is not None:
        _patch_sdkconfig_cmake(config_dir / "sdkconfig.cmake")
        _patch_sdkconfig_header(config_dir / "sdkconfig.h")


def main() -> int:
    if len(sys.argv) not in (2, 3):
        print("usage: patch_sdkconfig.py <sdkconfig path> [build/config dir]", file=sys.stderr)
        return 1
    config_dir = Path(sys.argv[2]) if len(sys.argv) == 3 else None
    patch_sdkconfig(Path(sys.argv[1]), config_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
