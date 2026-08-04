# 小喵掌机 ESP-IDF 工程

学而思 ESP32 小喵掌机 ESP-IDF 固件工程。

> **AI 生成提示**：本说明由 AI 辅助整理，请以源码与实际编译结果为准。操作手册见仓库根目录 [`../README.md`](../README.md)。

## 功能

- **SPI2 共享总线**：TFT 显示屏 (ST7735) + MicroSD 卡分时复用
- **PCM5102 I2S 音频**：GPIO25/26/33
- 屏幕状态显示 + 串口日志

## 引脚分配

| 功能 | 引脚 |
|------|------|
| SPI SCK | GPIO18 |
| SPI MOSI | GPIO23 |
| SPI MISO | GPIO19 |
| TFT CS / DC / RST | GPIO5 / 4 / 19 |
| SD CS | GPIO22 |
| I2S BCLK / WS / DIN | GPIO26 / 25 / 33 |

> GPIO19 在 TFT RST 与 SD MISO 之间共享，属硬件设计，通过 CS 分时复用。

## PCM5102 接线

| PCM5102 | 小喵掌机 |
|---------|---------|
| BCK | GPIO26 |
| LRCK | GPIO25 |
| DIN | GPIO33 |
| SCK | GND |
| FMT | GND |
| XSMT | 3.3V |
| VCC / GND | 3.3V / GND |

背光改 GPIO14、PCM5102 安装步骤与注意项见仓库文档：

[../docs/硬件改装_PCM5102与背光.md](../docs/硬件改装_PCM5102与背光.md)

## 编译与烧录

需要安装 [ESP-IDF v5.x](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/get-started/)。

默认：**4MB Flash**，电子书 TTS **关闭**（`XIAOMIAO_FEATURE_TTS=0`）。  
启用 TTS 须换 **16MB** Flash，见仓库根目录 README「启用电子书 TTS」。

```bash
cd esp-xiaomao
idf.py set-target esp32
idf.py build
idf.py -p COMx flash monitor
```

将 `COMx` 替换为实际串口。

## 运行效果

1. 初始化 SPI2、ST7735 屏幕
2. 挂载 SD 卡到 `/sdcard` 并列出根目录文件
3. 初始化 PCM5102，播放 440Hz 测试音 1 秒
4. 若 SD 卡根目录有 `test.wav`（16bit 立体声 44100Hz），自动播放

## 文件结构

```
esp-xiaomao/
│   ├── apps_music/          # MuseCube Apps_Music 移植（分格式解码 + 播放列表）
│   ├── xiaomiao_audio/      # audio_sink（I2S / BT 输出路由）
│   ├── musecube_music/      # 内置解码库（MP3/FLAC/AAC/APE）
│   │   ├── lib/
│   │   ├── adapter/
│   │   └── include/
│   └── bsp/                 # 板级支持（对标 MuseCube 4-ware/BSP）
│       ├── xiaomiao_board.h # 引脚与板级常量
│       ├── board_spi.c      # SPI2 共享总线
│       ├── st7735.c         # 显示屏驱动
│       ├── sd_card.c        # SD 卡 FatFS
│       ├── i2s_pcm5102.c    # PCM5102 I2S 音频
│       └── lvgl_port/       # LVGL 移植层
└── main/
    └── main.c               # 主程序入口
```

## 依赖说明

- ESP-IDF >= 5.0（使用新版 `i2s_std` API）
- 芯片：ESP32-D0WD-V3（4MB Flash）
- 音频解码：`apps_music` + `musecube_music`，支持 WAV / MP3 / FLAC / AAC / APE / AIFF
- MIDI：`tinysoundfont`（TinySoundFont + TinyMidiLoader），从 `/sdcard/midi` 播 `.mid`，音色库 `/sdcard/soundfonts/*.sf2`
