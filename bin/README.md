# 预编译固件说明

| 文件 | 烧录地址 | 说明 |
|------|----------|------|
| `xiaomiao_flash_4MB.bin` / `.img` | **0x0** | 一键完整镜像（bootloader + 分区表 + app） |
| `bootloader.bin` | 0x1000 | 引导 |
| `partition-table.bin` | 0x8000 | 分区表 |
| `xiaomiao.bin` | 0x10000 | 应用固件 |

Flash：4MB，DIO，40MHz。芯片：ESP32。

乐鑫 Flash 下载工具：只选合并包，地址填 `0x0` 即可。
