Place SoundFont 2 files (.sf2) in this folder.

Example on device:
  /sdcard/soundfonts/microGM.sf2

Memory limit (ESP32 + 8MB PSRAM):
  - Runtime free PSRAM is often only ~3.5–4MB (UI/app already using some).
  - Prefer SF2 size ≤ ~2.5–3MB. TimGM6mb (~6MB) / FluidR3 (~140MB) will NOT fit.
  - Firmware keeps SF2 samples as int16 (no full float copy), so ~2.5MB banks like microgm-opt can load.

Suggested small GM banks:
  - microGM / microgm-opt (~2–2.5MB): https://musical-artifacts.com/artifacts/2529
  - PocketSongsGM (~650KB): https://www.musical-artifacts.com/artifacts/6204
  - Super Small Font (~15KB, low quality): for smoke tests only

In Menu → MIDI, pick a soundfont first (saved to NVS), then choose a .mid to play.
