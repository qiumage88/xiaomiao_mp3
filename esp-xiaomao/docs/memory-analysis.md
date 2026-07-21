# XiaoMiao 内存与蓝牙卡顿分析

> **注意（2026-07）：** 文中部分源文件路径已过时（`music_decode` / `xiaomiao_music` / `lyrics_lrc` 已移除，播放栈现为 `apps_music`）。堆/蓝牙结论仍可参考。
>
> 分析固件：`xiaomiao.bin`（构建于 ESP-IDF 5.5.1，目标 ESP32-D0WD，无 PSRAM）  
> 数据来源：`build/xiaomiao.map`、`idf.py size`、`sdkconfig`

---

## 1. 卡顿根本原因（结论）

**蓝牙播放卡顿的直接原因，不是 CPU 算力不足，而是运行时堆内存（Heap）耗尽。**

播放时 Bluedroid A2DP 源端在编码 SBC 帧并发送前，需要**动态申请约 4112 字节**（`BTC_MEDIA_AA_BUF_SIZE = 4096+16`）的发送缓冲。日志表现为：

```
E BT_OSI:  malloc failed (caller=0x4012f532 size=4112)
E BT_APPL: ERROR btc_media_aa_prep_sbc_2_send no buffer TxCnt 1
```

| 日志字段 | 含义 |
|---------|------|
| `malloc failed size=4112` | BT 协议栈 `osi_malloc()` 失败，差一块 ~4KB 连续堆内存 |
| `TxCnt 1` | 发送队列里只有 1 帧，**不是队列太深**，而是连 1 块 SBC 缓冲都分配不出来 |
| 每 20~30ms 重复 | A2DP 媒体定时器周期触发，每帧都失败 → 音频断续/卡顿 |

### 因果链

```mermaid
flowchart TD
    A[ESP32 无 PSRAM\n可用堆约 55KB] --> B[WiFi 仍编译进固件\n动态缓冲占用堆]
    B --> C[蓝牙 Classic 栈\nBTC/BTU 任务 + SBC 编码]
    C --> D[音乐解码 malloc\nOGG 32KB / MP3~20KB / APE 24KB]
    D --> E[播放任务栈 16KB\nLVGL/曲目列表堆分配]
    E --> F[播放时堆剩余 < 4KB]
    F --> G[osi_malloc 4112 失败]
    G --> H[SBC 帧发不出去\n声音卡顿或静音]
```

### 为何“有声音但卡”和“完全没声音”都会出现？

| 现象 | 原因 |
|------|------|
| **有声音但卡** | 堆偶尔够分配 4112，但频繁失败/重试，SBC 发送不连续 |
| **完全没声音** | 曾加入“堆 < 12KB 禁止写 PCM”的流控，解码写超时退出，A2DP 只读到零填充 |
| **当前版本（已去掉流控）** | 应恢复有声，但若 `malloc failed` 仍频繁，卡顿依旧 |

---

## 2. ESP32 芯片 SRAM 总览

ESP32（D0WD）内部 SRAM 约 **520 KB**，但并非全部给应用程序使用。

| 区域 | 大小（约） | 用途 |
|------|-----------|------|
| 蓝牙控制器保留区 | **56 KB** (`CONFIG_BTDM_RESERVE_DRAM=0xdb5c`) | BT 基带/控制器，应用不可用作堆 |
| 应用 DRAM 段 (`dram0_0_seg`) | **121.7 KB** | `.data` + `.bss` + **堆(Heap)** |
| IRAM | **128 KB** | 中断/热点代码（已用 71%） |
| RTC / 其他 | 数 KB | 睡眠保持等 |

**应用实际可用于 `malloc` 的堆，在启动后约 55 KB**（见下节），且播放时会被进一步占用。

---

## 3. 静态 SRAM（链接时确定）

来源：`idf.py size` / `xiaomiao.map`

| 类型 | 已用 | 总量 | 占用率 |
|------|------|------|--------|
| **DRAM**（.data + .bss） | **69,148 B (67.5 KB)** | 124,580 B (121.7 KB) | **55.5%** |
| → `.data` | 18,204 B (17.8 KB) | | |
| → `.bss` | 50,944 B (49.8 KB) | | |
| **启动后剩余堆** | **~55,432 B (54.1 KB)** | | |
| **IRAM** (.text + vectors) | 93,471 B (91.3 KB) | 131,072 B (128 KB) | **71.3%** |

### 3.1 静态 DRAM 主要占用（.bss TOP）

| 符号/模块 | 大小 | 说明 |
|-----------|------|------|
| `s_lines` (lyrics_lrc.c) | 6,400 B | 歌词行缓冲 |
| `s_io_buf` (i2s_pcm5102.c) | 4,096 B | I2S 读写/音量缓冲 |
| `s_ring_storage` (bt_a2dp.c) | 4,096 B | 蓝牙 PCM 环形缓冲（静态） |
| `libbt.a` 合计 .bss | ~25,575 B | Bluedroid 全局状态 |
| `libbt_audio.a` .bss | ~6,603 B | 扫描列表等 |
| `libbsp.a` .bss | ~4,270 B | 板级支持 |

> 说明：曲目列表 `music_catalog` 已改为**堆上按需 `realloc`**，不计入静态 .bss，但播放前会占用堆。

### 3.2 蓝牙相关静态 SRAM（约 33 KB+）

| 部分 | 大小（约） |
|------|-----------|
| BT 控制器保留（芯片级） | 56,156 B |
| `libbt.a` .data + .bss | 30,298 B |
| `libbtdm_app.a` | 22,457 B（含 IRAM） |
| `libbt_audio.a` | 6,607 B |
| **合计（应用可见部分）** | **~60 KB 量级** |

---

## 4. 运行时动态 SRAM（播放时额外占用）

以下为**链接后不体现在 .bss**、但在播放时从堆分配的典型项：

| 来源 | 预估占用 | 配置/代码位置 |
|------|---------|--------------|
| **WiFi 动态 RX 缓冲** | 32 × ~1.6 KB ≈ **51 KB** | `CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM=32` |
| **WiFi 动态 TX 缓冲** | 32 × ~1.6 KB ≈ **51 KB** | `CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER_NUM=32` |
| **LWIP / esp_netif** | 数 KB ~ 十余 KB | `CONFIG_LWIP_ENABLE=y` |
| **播放任务栈** | **16,384 B** | `music_player_app.c` `16*1024` |
| **BTC 任务栈** | 2,560 B | `CONFIG_BT_BTC_TASK_STACK_SIZE` |
| **BTU 任务栈** | 3,584 B | `CONFIG_BT_BTU_TASK_STACK_SIZE` |
| **MP3 解码缓冲** | ~16–24 KB | `malloc` read_buf + out_buf |
| **OGG 解码池** | **32,768 B** | `OGG_MEM_POOL_SIZE` |
| **APE 解码缓冲** | **~24 KB+** | `APE_FILE_BUF_SZ` 等 |
| **曲目列表** | ~0.2–24 KB | 按曲目数 `realloc` |
| **LVGL** | 不定 | `CONFIG_LV_MEM_CUSTOM=y` → `malloc` |
| **A2DP SBC 发送缓冲** | **4,112 B/帧** | BT 栈运行时 `osi_malloc` |

### 4.1 播放时堆预算估算（MP3 + 蓝牙）

```
启动可用堆                    ≈  55 KB
- WiFi 动态缓冲（若已初始化）   ≈  40~100 KB  ← 当前 sdkconfig 仍启用 WiFi
- 播放任务栈                    ≈  16 KB
- MP3 解码 malloc               ≈  20 KB
- 其他（LVGL/列表/BT 内部）     ≈  10~20 KB
─────────────────────────────────────────
剩余                          ≈  负数 ~ 数十 KB  → malloc(4112) 失败
```

**这就是为什么 `TxCnt` 只有 1 也会失败：不是队列问题，是堆已经不够一块 4KB。**

---

## 5. Flash 占用

| 项目 | 大小 | 说明 |
|------|------|------|
| **应用二进制 `xiaomiao.bin`** | **1,440,544 B (1.41 MB)** | `0x15FB20` |
| 分区 `factory` 容量 | 2 MB | `partitions.csv` |
| 分区内剩余 | **655,072 B (640 KB, 31%)** | 还可增大固件 |
| 芯片 Flash 容量 | 4 MB | `CONFIG_ESPTOOLPY_FLASHSIZE_4MB` |
| Bootloader | 26,240 B | `0x6680` |

### 5.1 Flash 组成（ELF 镜像）

| 段 | 大小 |
|----|------|
| `.text`（代码） | 756,948 B (739 KB) |
| `.rodata`（只读数据） | 571,520 B (558 KB) |
| **镜像合计** | **~1.41 MB** |

### 5.2 各组件 Flash 贡献（TOP）

| 库 | Flash 合计 | 说明 |
|----|-----------|------|
| `liblvgl.a` | **358 KB** | UI 最大头 |
| `libbt.a` | **239 KB** | 蓝牙 Bluedroid + A2DP |
| `libfatfs.a` | **194 KB** | SD 卡 FAT |
| `libmusecube_music.a` | **106 KB** | 解码器 |
| `libesp_app_format.a` | **101 KB** | 应用描述等 |
| `libc.a` | **87 KB** | C 库 |
| `libbtdm_app.a` | **82 KB** | BT 控制器应用层 |
| `libphy.a` | **45 KB** | WiFi/BT 共用 PHY |
| `libmain.a` | **14 KB** | 业务逻辑 |

> WiFi 协议栈（`libnet80211.a`、`libwpa_supplicant.a`）以预编译库形式链接，未完全体现在 `size-components` 的 Flash 行中，但 **`CONFIG_ESP_WIFI_ENABLED=y` 时会在运行时占用大量堆**。

---

## 6. 当前 sdkconfig 中与卡顿相关的配置

| 配置项 | 当前值 | 影响 |
|--------|--------|------|
| `CONFIG_ESP_WIFI_ENABLED` | **y（启用）** | 占用大量**堆**，对音乐机无用 |
| `CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM` | 32 | 堆压力大 |
| `CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER_NUM` | 32 | 堆压力大 |
| `CONFIG_LWIP_ENABLE` | y | 额外 TCP/IP 任务与缓冲 |
| `CONFIG_BT_A2DP_ENABLE` | y | 必需，~4KB/帧 堆分配 |
| `CONFIG_BT_AVRCP_ENABLED` | y（A2DP 强制 select） | 无法单独关闭 |
| `CONFIG_BTDM_RESERVE_DRAM` | 0xdb5c (56KB) | 减少可用 DRAM |
| `CONFIG_LV_MEM_CUSTOM` | y | LVGL 走堆 |
| 播放任务栈 | 16 KB | 偏大 |

`sdkconfig.defaults` 中虽写了关闭 WiFi，但 **`sdkconfig` 被 Kconfig 重新生成后仍为 `CONFIG_ESP_WIFI_ENABLED=y`**，导致实际烧录固件仍带 WiFi 堆开销。

---

## 7. 问题定位对照表

| 你的日志 | 技术解释 |
|---------|---------|
| `malloc failed size=4112` | A2DP SBC 发送缓冲分配失败 |
| `TxCnt 1` | 发送队列几乎空，仍失败 → **堆耗尽** |
| 每 ~30ms 一条 | 与 `BTC_MEDIA_TIME_TICK_MS=30` 媒体节拍一致 |
| I2S 模式正常 | I2S 不走 BT SBC 堆分配路径 |
| 仅蓝牙卡 | BT + 解码 + WiFi 堆叠加 |

---

## 8. 优化建议（按收益排序）

### P0 — 必须做（预计释放 40~100 KB 堆）

1. **彻底关闭 WiFi**  
   - 确保 `CONFIG_ESP_WIFI_ENABLED` 在最终 `sdkconfig` 中为 `n`  
   - 删除所有 `CONFIG_ESP_WIFI_*` 子项，避免 Kconfig 自动重新打开  
   - 验证：`build/config/sdkconfig.h` 中无 `CONFIG_ESP_WIFI_ENABLED 1`

2. **播放前释放非必要堆**  
   - 蓝牙播放开始时 `free` 曲目列表缓存（路径已拷贝到播放任务）  
   - 播放结束或切回 I2S 时再 `music_catalog_scan()`

### P1 — 强烈建议（预计释放 20~40 KB 堆）

3. **缩小播放任务栈**：`16*1024` → `10*1024` 或 `12*1024`  
4. **蓝牙模式下缩小编解码缓冲**（仅 BT 时）：OGG 32→16KB，APE 24→12KB  
5. **降低 WiFi/LWIP 相关组件链接**（关闭 WiFi 后 LWIP 可能仍可裁剪）

### P2 — 可选

6. 歌词 `s_lines[6400]` 改为按需加载或缩小  
7. 评估 `CONFIG_BT_A2DP_USE_EXTERNAL_CODEC`（工作量大，可减 BT 内部路径）  
8. 硬件升级：选用带 **PSRAM** 的 ESP32 模组（如 WROVER）

---

## 9. 验证方法

烧录优化固件后，在串口观察：

```
I bt_a2dp: BT play start, free heap=XXXXX min=YYYYY
```

| 指标 | 健康参考 | 当前（估） |
|------|---------|-----------|
| `free heap` 播放前 | > 80,000 | 可能 < 30,000 |
| `free heap` 播放中 | > 20,000 | 可能 < 4,000 |
| `malloc failed 4112` | **0 条** | 频繁出现 |

也可用 ESP-IDF 示例在 `audio_sink_begin_play()` 打印：

```c
ESP_LOGI(TAG, "heap free=%lu largest=%lu",
         esp_get_free_heap_size(),
         heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
```

若 `largest_free_block` < 4112，即可确认根因。

---

## 10. 总结

| 维度 | 数值 |
|------|------|
| **Flash 已用** | 1.41 MB / 2 MB 分区（70%） |
| **Flash 芯片** | 4 MB |
| **静态 SRAM 已用** | 67.5 KB / 121.7 KB（55%） |
| **启动时可用堆** | **~54 KB** |
| **蓝牙控制器保留 SRAM** | **56 KB**（额外） |
| **卡顿根因** | 播放时堆内存不足，BT SBC `malloc(4112)` 失败 |
| **最大浪费项** | **WiFi 动态缓冲仍启用** + 解码大块 `malloc` + 16KB 播放栈 |

**一句话：ESP32 在同时跑 WiFi 栈、蓝牙 A2DP、音乐解码和 UI 时，剩余堆不够 BT 协议栈分配 4KB 的 SBC 发送缓冲，导致卡顿。**

---

*文档生成依据：`build/xiaomiao.map`、`idf.py size`、`sdkconfig`、运行时日志 `BT_OSI/BT_APPL`。*
