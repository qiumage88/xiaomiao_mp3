# 预编译固件说明

当前版本：**v1.1.1**（`APP_SOFTWARE_VERSION`）

| 文件 | 烧录地址 | 说明 |
|------|----------|------|
| **`xiaomiao_flash_4MB_v1.1.1.bin`** | **0x0** | **推荐**：一键镜像（boot + 分区表 + app，**4MB Flash**） |
| `xiaomiao_flash_4MB_v1.1.0.bin` | 0x0 | 上一版一键镜像（4MB） |

## 一键烧录

用 [Flash 下载工具](https://www.espressif.com/zh-hans/support/download/other-tools)：

1. ChipType：**ESP32**，WorkMode：**Develop**，LoadMode：**UART**
2. 只勾选一行：文件选 `xiaomiao_flash_4MB_v1.1.1.bin`（或 v1.1.0）
3. 地址填 **`0x0`**
4. SPI MODE：**DIO**，Flash Size：**4MB**，SPEED：40MHz
5. 选 COM 口 → **START**

```bash
esptool.py --chip esp32 -p COMx write_flash 0x0 bin/xiaomiao_flash_4MB_v1.1.1.bin
```

源码默认 **`XIAOMIAO_FEATURE_TTS=0`**（无朗读）。本合并包不含 `voice_data` 语音文件。
