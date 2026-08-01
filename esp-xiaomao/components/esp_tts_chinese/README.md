# Espressif Chinese TTS assets (Espressif esp-tts)

Full `xiaoxin` voice (~3.82MB) is flashed to `voice_data`, then **copied into PSRAM**
at boot (avoids ESP32 flash MMU limit). Requires SPIRAM + 16MB Flash.

- `include/` — public headers
- `lib/esp32/libesp_tts_chinese.a` — synthesizer
- `lib/esp32/esp_tts_voice_template.c.obj` — voice template (~49KB)
- `voice/esp_tts_voice_data_xiaoxin.dat` — full voice (~3.82MB)

```bash
python scripts/fetch_tts_assets.py
```

Source: https://github.com/espressif/esp-sr (Apache-2.0)
