# 预编译固件说明

当前版本：**v1.1.0**（`APP_SOFTWARE_VERSION`）

| 文件 | 烧录地址 | 说明 |
|------|----------|------|
| **`xiaomiao_flash_16MB_v1.1.0.bin`** | **0x0** | **推荐**：一键镜像（boot + 分区表 + app，16MB Flash） |
| `xiaomiao_flash_16MB.bin` | 0x0 | 同上，指向最新一键镜像的副本 |
| `bootloader_v1.1.0.bin` / `bootloader.bin` | 0x1000 | 引导 |
| `partition-table_v1.1.0.bin` / `partition-table.bin` | 0x8000 | 分区表 |
| `xiaomiao_v1.1.0.bin` / `xiaomiao.bin` | 0x10000 | 应用固件 |
| `xiaomiao_flash_4MB.*` | 0x0 | 旧 4MB 包（历史保留，无 TTS） |

## 一键烧录（推荐）

用 [Flash 下载工具](https://www.espressif.com/zh-hans/support/download/other-tools)：

1. ChipType：**ESP32**，WorkMode：**Develop**，LoadMode：**UART**
2. 只勾选一行：文件选 `xiaomiao_flash_16MB_v1.1.0.bin`
3. 地址填 **`0x0`**
4. SPI MODE：**DIO**，Flash Size：**16MB**，SPEED：40MHz
5. 选 COM 口 → **START**

```bash
esptool.py --chip esp32 -p COMx write_flash 0x0 bin/xiaomiao_flash_16MB_v1.1.0.bin
```

源码默认 **`XIAOMIAO_FEATURE_TTS=0`**（无朗读）。本合并包不含 `voice_data` 语音文件。
