# 预编译固件说明

| 文件 | 烧录地址 | 说明 |
|------|----------|------|
| `xiaomiao_flash_4MB.bin` / `.img` | **0x0** | 一键镜像（**4MB，无 TTS**） |
| `bootloader.bin` | 0x1000 | 引导 |
| `partition-table.bin` | 0x8000 | 分区表 |
| `xiaomiao.bin` | 0x10000 | 应用固件 |

当前源码默认 **`XIAOMIAO_FEATURE_TTS=0`**（无朗读）。请用 `esp-xiaomao` 下 `idf.py build && idf.py flash`。

旧 4MB 包：DIO，40MHz，芯片 ESP32，无朗读。
