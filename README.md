# ESP32 小喵掌机 (XiaoMiao)

基于学而思 ESP32 小喵掌机的开源固件：LVGL 界面、本地音乐、蓝牙音频、电子书、传感器与系统设置。

---

# ⬇️ 快速开始（请先看这里）

## 1. 下载并烧录固件（v1.1.1）

**→ [`bin/xiaomiao_flash_4MB_v1.1.1.bin`](bin/xiaomiao_flash_4MB_v1.1.1.bin)**（烧录地址 **`0x0`**，Flash **4MB**，DIO / 40MHz）

## 2. 拷贝 SD 卡资源

**→ [`esp-xiaomao/sd_template/`](esp-xiaomao/sd_template/)**  
把该目录内容复制到 MicroSD（含音乐目录、`midi/`、`soundfonts/`、单词/成语/诗词及朗读音频）。

---

固件工程：[`esp-xiaomao/`](esp-xiaomao/)  
硬件改装：[`docs/硬件改装_PCM5102与背光.md`](docs/硬件改装_PCM5102与背光.md)  
原理图：[`sch/schematic.pdf`](sch/schematic.pdf) · 主频/功耗：[`docs/功耗与主频估算.md`](docs/功耗与主频估算.md)

![xiaomiao](img/xiaomiao.png)

> **AI 生成提示**：本仓库中的说明文档（代码，含本 README、操作手册与硬件改装文档）由 AI 辅助撰写与整理，可能存在疏漏或不适用你板子的情况。请以实际硬件、源码与测试结果为准；使用前自行核对引脚、接线与操作步骤。

---

## 目录

1. [功能概览](#功能概览)
2. [操作手册](#操作手册)
3. [注意事项](#注意事项)
4. [硬件引脚](#硬件引脚)
5. [硬件改装](#硬件改装)
6. [编译与烧录](#编译与烧录)
7. [仓库结构](#仓库结构)

---

## 功能概览

| 模块 | 说明 |
|------|------|
| 显示 | ST7735 160×128，与 SD 共用 SPI2 |
| 存储 | MicroSD：音乐 / MIDI+SF2 / 歌词 / 电子书 / 文件浏览 |
| 音频 | PCM5102 I2S；可选蓝牙 A2DP；MIDI 用 TinySoundFont+SF2；电子书 TTS（默认关闭） |
| 输入 | 6 键（上 / 下 / 左 / 右 / A / B） |
| 背光 | GPIO14 PWM（需改装） |
| 传感器 | 光照、热敏温度 |
| 设置 | 语言、时间、主题、息屏、亮度、自动锁屏、蓝牙 |

> **Flash**：默认按 **4MB Flash** 构建（兼容多数小喵模组）。常见另有 16MB Flash + PSRAM 板。默认 **`XIAOMIAO_FEATURE_TTS=0`**（无朗读、无 `voice_data` 分区）。启用 TTS 见下文「启用电子书 TTS」。

---

## 操作手册

### 按键约定

| 物理键 | 作用（多数界面） |
|--------|------------------|
| **上 / 下** | 选择上一项 / 下一项；播放页调音量 |
| **左 / 右** | 设置弹窗内调节数值；播放页切歌 / 长按快进退 |
| **B** | 确认 / 进入 / 播放暂停 |
| **A** | 返回 / 取消 |

息屏后任意键先唤醒屏幕（本次按键不执行功能）。  
开启自动锁屏后：按键会提示已锁定；**长按 A 约 1.5 秒**解锁。

### 界面结构

```text
开机 → 主页（时间）
         └─ B → 主菜单
                  ├─ 音乐 → 播放器 →（长按 B）曲目列表
                  ├─ MIDI → 曲目列表 / 音色库
                  ├─ 设置 →（含蓝牙子页）
                  ├─ 传感器
                  ├─ 电子书 → 书目列表 → 阅读
                  ├─ 文件
                  └─ 关于
```

未插入 SD 卡时，进入「音乐 / MIDI / 电子书 / 文件」会提示缺少存储卡并自动返回。

### 主页

| 按键 | 功能 |
|------|------|
| B | 进入主菜单 |
| 上 / 下 | 音量 + / − |

### 主菜单 / 设置列表 / 文件 / 电子书书目 / 蓝牙页

| 按键 | 功能 |
|------|------|
| 上 / 下 | 移动光标 |
| B | 进入 / 确认 |
| A | 返回（文件页：返回上一级目录） |

### 设置项

进入「设置」后，B 打开该项调节弹窗，**左 / 右**改值，再按 B 或 A 关闭。

| 项目 | 说明 |
|------|------|
| 语言 | 中文 / English |
| 时间 | 左 / 右调节小时（按本地时钟增减） |
| 主题 | 多套配色主题 |
| 背光息屏 | 开 / 关 |
| 息屏时间 | 15 / 30 / 60 / 120 / 180 / 300 秒 |
| 背光亮度 | 5%～100%（步进 5%） |
| 自动锁屏 | 关，或 15 / 30 / 60 / 180 / 300 秒无操作后锁定 |
| 蓝牙 | 进入蓝牙页：开关、扫描、连接、断开 |

锁屏开启且处于锁定时，息屏会更快（约 10 秒），以省电。

### 音乐播放

1. SD 卡建立目录并把歌曲放入 `music/`（见下节）。
2. 主菜单 → **音乐** 进入播放器。
3. **长按 B** 打开曲目列表，上 / 下选择，B 播放并回到播放器。

| 按键 | 功能 |
|------|------|
| 上 / 下 | 音量 + / − |
| 左 / 右 短按 | 上一曲 / 下一曲 |
| 左 / 右 长按 | 快退 / 快进（约 5 秒步进） |
| B 短按 | 播放 / 暂停 |
| B 长按 | 曲目列表 |
| A | 返回菜单（暂停状态下会释放解码资源） |

支持格式：`.mp3` `.flac` `.wav` `.aac` `.m4a` `.ape` `.aif` `.aiff`  

可选歌词：同名 `.lrc` 放在 `lyrics/` 或与歌曲同目录。内存紧张时可能不加载歌词。

输出：默认 PCM5102；蓝牙连上后走 A2DP（需在设置中开启蓝牙并配对）。内存紧张时,蓝牙可能无法播放flac格式，也会引起I2S无法播放flac，把蓝牙关闭重启即可解决。

### 电子书

1. 将 `.txt`（UTF-8 或 GBK）放入 `book/`。
2. 主菜单 → **电子书** → 选书进入阅读。

| 按键 | 功能 |
|------|------|
| 上 / 下 | 上一页 / 下一页（翻页会停止朗读） |
| B | 阅读内设置（编码、章节、书签等；开启 TTS 后含连续朗读） |
| A | 关闭书籍，回到书目 |

**朗读（TTS）**：完整音库进 PSRAM。设置「连续朗读」→ 自动翻页；息屏可后台；「停止朗读」或手动翻页停止。

进度与书签保存在本机 NVS（有限槽位）。

### 传感器

显示板载热敏温度与光照百分比。板上无湿度传感器时湿度显示为不可用。按 **A** 返回。

### 单词斩

1. 将等级词库拷到 SD 的 `vocab/`（仓库已备）：
   - `primary.tsv` 小学 · `junior.tsv` 初中 · `senior.tsv` 高中 · `cet4.tsv` 四级 · `cet6.tsv` 六级  
   - 乱序副本：`primary_shuf.tsv` 等（与有序文件同目录；顺序阅读用有序，乱序优先用 `_shuf`）  
   - 格式：`单词<TAB>音标(ASCII)<TAB>释义`（兼容旧版两列 `单词<TAB>释义`）  
   示例目录：[`esp-xiaomao/sd_template/vocab/`](esp-xiaomao/sd_template/vocab/)
2. **读音**：`vocab/audio/us/<单词>.mp3`（美式）、`vocab/audio/uk/<单词>.mp3`（英式）。批量：
   ```text
   python esp-xiaomao/tools/vocab_fetch_audio.py --all-levels
   ```
3. **设置 → 单词设置**：选难度、乱序/顺序，查看生涯与段位。  
   段位按该等级累计认识数：菜鸟(<50) → 入门(50+) → 精通(150+) → 宗师(400+) → 王者(800+)。  
4. 主菜单 → **单词斩**：直接按设置难度开练。A 退出时弹出今日战绩（约 5 秒，或按 B/A 立即回菜单）。

| 按键 | 功能 |
|------|------|
| 难度页 上/下 | 选小学 / 初中 / 高中 / 四级 / 六级 |
| 难度页 B | 开始今日斩词 |
| B | 翻面 |
| 上 | 认识（写入 NVS，下一词） |
| 下 | 再看 |
| 左 | 美式读音 |
| 右 | 英式读音 |
| A | 返回（学习中回难度页） |

### 文件

从 `/sdcard` 根目录浏览文件夹。上 / 下选择，B 进入目录，A 返回上级或退出。

### 关于

显示版本等信息。按 **A** 返回。

### MIDI

1. SD 卡准备：
   - `midi/`：放入 `.mid` 文件
   - `soundfonts/`：放入至少一个 `.sf2`
   - **体积**：运行时 PSRAM 常只剩约 3.5–4MB，建议 SF2 **≤ 约 2.5–3MB**（TimGM6mb≈6MB / FluidR3≈140MB 放不下）。固件以 int16 零拷贝保留采样（不再整库转 float），`microgm-opt` 一类约 2.5MB 的库可以加载。
   - 小库参考：`microGM`（~2MB）、`PocketSongsGM`（~650KB）；见 `esp-xiaomao/sd_template/soundfonts/README.txt`
2. 主菜单 → **MIDI**：选音色 → **模式选择**（曲目播放 / 六键练习）。曲目播放中 **A** 回菜单可后台续播；六键练习：左/下/上/右/B/A = Do~La，长按 **B** 切换自由弹/跟奏，长按 **A** 回模式选择。暂停后离开、换音色或开始播音乐时卸载 SF2。
3. 退出且未在播放时会卸载音色。

### SD 卡目录

卡挂载点为 `/sdcard`。建议布局：

```text
/sdcard/
├── music/      # 歌曲（扁平目录扫描）
├── midi/       # MIDI 曲目（.mid）
├── soundfonts/ # SoundFont 音色（.sf2）
├── lyrics/     # 可选 LRC 歌词
├── book/       # TXT 电子书
├── vocab/      # 单词斩 TSV 词库 + progress.bin
│   └── audio/
│       ├── us/     # 美式：boat.mp3
│       └── uk/     # 英式：boat.mp3
└── …           # 其它文件可在「文件」中浏览
```

---

## 注意事项

### 使用前必读

1. **必须有 SD 卡**才能用音乐、MIDI、电子书、文件浏览；无卡可开机进设置 / 传感器 / 关于。
2. **背光改装**：未把背光改到 GPIO14 时，设置里的亮度 / 息屏可能几乎无效（屏常亮）。
3. **PCM5102**：须共地、3.3V 供电；模块 `XSMT` 常需拉高才有声音；BCK / LRCK 勿接反。
4. **首次烧录**后建议进设置核对时间、亮度、息屏与蓝牙开关。

### 硬件与引脚

| 注意点 | 说明 |
|--------|------|
| 仅输入脚 | GPIO34、35、36、39 **不能**作输出 |
| 启动敏感 | GPIO12（B 键）上电勿被外部拉高，否则可能影响启动 |
| SPI 共用 | TFT 与 SD 共用 GPIO18/23/19，读写 SD 时勿强行占用总线 |
| GPIO19 | TFT 复位与 SD MISO 硬件复用，属原厂设计 |
| 右键 / A 键 | GPIO35、34 无片内上拉，线材过长可能偶发误触，固件已做消抖 |
| I2S 扩展脚 | GPIO25/26/33 已给 PCM5102，勿再接冲突外设 |
| I2C | 板上协处理器等常用地址 `0x40` |

### 音频与内存

- 本机 Flash 方案、堆内存有限；**蓝牙 + 高码率解码 + 歌词**可能争抢内存。
- 连接蓝牙扬声器时，本地 I2S DMA 可能被释放以腾出空间；断开蓝牙后恢复本地播放。
- 快进退在解码任务中执行，部分格式（如 AAC）为近似定位，进度可能略有偏差。
- 蓝牙开启后约延迟数秒再初始化，属正常现象。

### 稳定性建议

- 使用合格 MicroSD；初始化失败时检查接触与格式（建议 FAT32）。
- 息屏 / 锁屏开启可降低发热与耗电；锁屏后记得长按 A 解锁。
- 播放页暂停后按 A 退出，有助于释放解码内存，便于再开蓝牙或电子书。
- **动态主频**：息屏/待机 80 MHz、本地解码 160 MHz、蓝牙推流 240 MHz（详见 [`docs/功耗与主频估算.md`](docs/功耗与主频估算.md)）。

---

## 硬件引脚

### 按键

| 按键 | GPIO |
|------|------|
| 上 | 2 |
| 下 | 13 |
| 左 | 27 |
| 右 | 35 |
| A | 34 |
| B | 12 |

### 显示（ST7735，SPI2）

| 信号 | GPIO | 备注 |
|------|------|------|
| SCK | 18 | 与 SD 共享 |
| MOSI | 23 | 与 SD 共享 |
| MISO | 19 | 与 SD / TFT RST 分时 |
| CS | 5 | |
| DC | 4 | |
| RES | 19 | 与 SD MISO 共享 |
| 背光 | 14 | PWM（改装后） |

### MicroSD（SPI2）

| 信号 | GPIO |
|------|------|
| SCK / MOSI / MISO | 18 / 23 / 19 |
| CS | 22 |

### PCM5102 I2S

| 信号 | GPIO |
|------|------|
| BCLK | 26 |
| WS / LRCK | 25 |
| DOUT | 33 |

### 传感器 / 总线

| 功能 | GPIO |
|------|------|
| 光照 ADC | 36 |
| 热敏 ADC | 39 |
| I2C SCL / SDA | 15 / 21 |
| UART0 TX / RX | 1 / 3 |

引脚宏：`esp-xiaomao/components/bsp/xiaomiao_board.h`

---

## 硬件改装

原厂常见情况：背光常亮、GPIO14 接蜂鸣器。本固件约定：

- **GPIO14** → 背光 PWM  
- **GPIO25 / 26 / 33** → PCM5102  

详细接线与焊接注意见 **[docs/硬件改装_PCM5102与背光.md](docs/硬件改装_PCM5102与背光.md)**。

相关资料：

| 文件 | 说明 |
|------|------|
| [`sch/schematic.pdf`](sch/schematic.pdf) | 原理图 |
| [`img/小猫掌机背光修改.png`](img/小猫掌机背光修改.png) | 背光改装参考图 |
| [`img/xiaomiao.png`](img/xiaomiao.png) | 整机外观 |

---

## 编译与烧录

### 当前默认（TTS 关闭）

- `XIAOMIAO_FEATURE_TTS`：**0**（电子书无朗读）
- 分区：`partitions.csv`（`factory` 2MB，无 `voice_data`）
- Flash Size：sdkconfig 默认 **4MB**（兼容多数板子；16MB TTS 见下节）
- SPIRAM：开启（BT/解码更稳；无 PSRAM 可关）
- CPU：**常驻 240 MHz**（不做动态降频）

```bash
cd esp-xiaomao
idf.py build
idf.py -p COMx flash
```

合并 4MB 镜像：

```bash
python -m esptool --chip esp32 merge_bin -o ../bin/xiaomiao_flash_4MB.bin \
  --flash_mode dio --flash_freq 40m --flash_size 4MB \
  0x1000 build/bootloader/bootloader.bin \
  0x8000 build/partition_table/partition-table.bin \
  0x10000 build/xiaomiao.bin
```

### 启用电子书 TTS（可选，需 16MB Flash）

- 将 `XIAOMIAO_FEATURE_TTS` 改为 **1**
- 分区改用 `partitions_tts_16mb.csv`（`factory` 2MB + `voice_data` 4MB）
- sdkconfig Flash Size 改为 **16MB**
- 模组需 **16MB Flash + PSRAM**；音库完整 **xiaoxin**（约 3.82MB）启动时读入 PSRAM

```bash
cd esp-xiaomao
python scripts/fetch_tts_assets.py   # 若缺少 lib / xiaoxin.dat
# sdkconfig: PARTITION_TABLE → partitions_tts_16mb.csv，Flash Size → 16MB
idf.py build
idf.py -p COMx flash                 # 烧 app + voice_data
```

自行合并 16MB TTS 镜像示例（`voice_data` 偏移常见 `0x210000`，仓库不提供预编译 16MB 包）：

```bash
python -m esptool --chip esp32 merge_bin -o ../bin/xiaomiao_flash_16MB_tts.bin \
  --flash_mode dio --flash_freq 40m --flash_size 16MB \
  0x1000 build/bootloader/bootloader.bin \
  0x8000 build/partition_table/partition-table.bin \
  0x10000 build/xiaomiao.bin \
  0x210000 components/esp_tts_chinese/voice/esp_tts_voice_data_xiaoxin.dat
```

### 一键烧录（4MB，v1.1.1）

推荐下载合并镜像（含 bootloader + 分区表 + app）：

- [`bin/xiaomiao_flash_4MB_v1.1.1.bin`](bin/xiaomiao_flash_4MB_v1.1.1.bin) → 地址 **`0x0`**

用 [Flash 下载工具](https://www.espressif.com/zh-hans/support/download/other-tools)：

1. ChipType 选 **ESP32**，WorkMode 选 **Develop**，LoadMode 选 **UART**
2. 只勾选一行：文件选 `xiaomiao_flash_4MB_v1.1.1.bin`
3. 地址填 **`0x0`**
4. SPI MODE：**DIO**，Flash Size：**4MB**，SPEED：40MHz
5. 选 COM 口 → **START**

命令行等价：

```bash
esptool.py --chip esp32 -p COMx write_flash 0x0 bin/xiaomiao_flash_4MB_v1.1.1.bin
```

### 分文件烧录（可选）

| 文件 | 地址 |
|------|------|
| `bin/bootloader_v1.1.1.bin` | `0x1000` |
| `bin/partition-table_v1.1.1.bin` | `0x8000` |
| `bin/xiaomiao_v1.1.1.bin` | `0x10000` |
| `bin/xiaomiao_flash_4MB_v1.1.1.bin`（合并包） | `0x0` |

### 从源码编译

需要 [ESP-IDF v5.x](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/get-started/)（本工程实测 **v5.5.1**）。

```bash
cd esp-xiaomao
python scripts/fetch_tts_assets.py   # 若缺少 TTS lib / xiaoxin.dat
idf.py set-target esp32
idf.py build
idf.py -p COMx flash monitor         # 含 voice_data
```

更多工程说明见 [`esp-xiaomao/README.md`](esp-xiaomao/README.md)。

---

## 仓库结构

```text
xiaomao-main/
├── README.md                          # 本手册
├── bin/                               # 预编译固件
│   ├── xiaomiao_flash_4MB_v1.1.1.bin  # 一键烧录（从 0x0，4MB）
│   ├── xiaomiao.bin                   # 仅 app（0x10000）
│   ├── bootloader.bin
│   └── partition-table.bin
├── docs/
│   └── 硬件改装_PCM5102与背光.md
├── img/                               # 外观 / 改装参考图
├── sch/                               # 原理图
│   └── schematic.pdf
└── esp-xiaomao/                       # ESP-IDF 固件
    ├── components/
    ├── main/
    ├── sd_template/                   # 拷到 MicroSD 的示例资源
    │   ├── midi/                      # 示例 .mid
    │   ├── soundfonts/                # 示例 .sf2（microgm-opt 等）
    │   ├── vocab/ / idiom/ / poem/    # 单词斩 / 成语 / 诗词（含 audio MP3）
    │   └── ...
    └── README.md
```

整卡资源可直接复制 `esp-xiaomao/sd_template/` 到 SD 卡根目录（或按子目录放入对应路径）。
---

## 许可证与致谢

本仓库为社区固件与文档整理，使用前请遵守相关开源协议与硬件厂商规定。

文档内容含 AI 辅助生成部分，不构成完整的安全或电气规范保证；改装与烧录风险自负。

### 致谢

本项目在开发过程中参考并受益于以下开源仓库，在此致谢：

| 仓库 | 说明 |
|------|------|
| [pysn2012/xueersi-xiaomiao](https://github.com/pysn2012/xueersi-xiaomiao) | 学而思 ESP32 小喵掌机硬件资料与开发参考（引脚、板级信息等） |
| [dydcyy-gh/MuseCube](https://github.com/dydcyy-gh/MuseCube) | Muse Cube 开源掌机工程；本仓库音乐播放、解码与部分 BSP/应用结构移植自其实现 |

硬件平台来自学而思 ESP32 小喵掌机。若上述项目有各自的许可证要求，二次分发时请一并遵循并保留原作者署名。
