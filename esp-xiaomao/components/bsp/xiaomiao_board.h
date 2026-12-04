#pragma once

/**
 * 学而思 ESP32 小喵掌机引脚定义
 * 位于 components/bsp/（对标 MuseCube 4-ware/BSP 板级配置）
 * 参考 image/xiaomiao.png 与 README.md
 */

/* ---- SPI2 共享总线 (TFT + SD 卡) ---- */
#define XIAOMIAO_SPI_HOST       SPI2_HOST
#define XIAOMIAO_PIN_SPI_SCK    18
#define XIAOMIAO_PIN_SPI_MOSI   23
#define XIAOMIAO_PIN_SPI_MISO   19

/* ---- TFT ST7735 (SPI2) ---- */
#define XIAOMIAO_PIN_TFT_CS     5
#define XIAOMIAO_PIN_TFT_DC     4
#define XIAOMIAO_PIN_TFT_RST    19   /* 与 SD MISO 共享，分时复用 */
#define XIAOMIAO_PIN_TFT_BL     14   /* 背光 PWM */
#define XIAOMIAO_TFT_WIDTH      160
#define XIAOMIAO_TFT_HEIGHT     128

/* ---- MicroSD 卡 (SPI2) ---- */
#define XIAOMIAO_PIN_SD_CS      22
#define XIAOMIAO_SD_MOUNT_POINT "/sdcard"
#define XIAOMIAO_MUSIC_DIR      "/sdcard/music"
#define XIAOMIAO_LYRICS_DIR     "/sdcard/lyrics"
#define XIAOMIAO_BOOK_DIR       "/sdcard/book"
#define XIAOMIAO_VOCAB_DIR      "/sdcard/vocab"
#define XIAOMIAO_VOCAB_AUDIO_DIR "/sdcard/vocab/audio"
#define XIAOMIAO_VOCAB_AUDIO_US_DIR "/sdcard/vocab/audio/us"
#define XIAOMIAO_VOCAB_AUDIO_UK_DIR "/sdcard/vocab/audio/uk"
#define XIAOMIAO_IDIOM_DIR      "/sdcard/idiom"
#define XIAOMIAO_IDIOM_AUDIO_DIR "/sdcard/idiom/audio"
#define XIAOMIAO_POEM_DIR       "/sdcard/poem"
#define XIAOMIAO_POEM_AUDIO_DIR "/sdcard/poem/audio"
#define XIAOMIAO_MIDI_DIR       "/sdcard/midi"
#define XIAOMIAO_SOUNDFONT_DIR  "/sdcard/soundfonts"
#define XIAOMIAO_WALLPAPER_DIR   "/sdcard/wallpaper"
#define XIAOMIAO_PET_DIR         "/sdcard/pet"
#define XIAOMIAO_SD_INIT_FREQ_KHZ  400    /* 初始化探测速率 */
#define XIAOMIAO_SD_RUN_FREQ_KHZ   15000  /* 12MHz caused CRC retries & timeouts on some cards */

/* ---- PCM5102 I2S 音频输出 ---- */
#define XIAOMIAO_PIN_I2S_BCLK   26
#define XIAOMIAO_PIN_I2S_WS     25
#define XIAOMIAO_PIN_I2S_DOUT   33
#define XIAOMIAO_I2S_SAMPLE_RATE 44100

/* ---- 按键 (上拉输入) ---- */
#define XIAOMIAO_PIN_KEY_UP     2
#define XIAOMIAO_PIN_KEY_DOWN   13
#define XIAOMIAO_PIN_KEY_LEFT   27
#define XIAOMIAO_PIN_KEY_RIGHT  35
#define XIAOMIAO_PIN_KEY_A      34
#define XIAOMIAO_PIN_KEY_B      12

/* ---- ADC 传感器 (仅输入) ---- */
#define XIAOMIAO_PIN_LIGHT      36
#define XIAOMIAO_PIN_BATTERY    39   /* VBAT—二极管—10k—ADC—10k—GND（原 NTC 焊盘） */
#define XIAOMIAO_PIN_THERMISTOR XIAOMIAO_PIN_BATTERY /* 兼容旧名 */

/* ---- I2C 总线 ---- */
#define XIAOMIAO_PIN_I2C_SCL    15
#define XIAOMIAO_PIN_I2C_SDA    21

/* ---- UART0 ---- */
#define XIAOMIAO_PIN_UART_TX    1
#define XIAOMIAO_PIN_UART_RX    3

/* ---- 扩展口 PH2.0 3P ---- */
#define XIAOMIAO_PIN_EXT_33     33
#define XIAOMIAO_PIN_EXT_32     32
#define XIAOMIAO_PIN_EXT_26     26
#define XIAOMIAO_PIN_EXT_25     25
