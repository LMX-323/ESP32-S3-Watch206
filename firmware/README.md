# Development firmware / 开发测试固件

## 动效 A/B 测试包

[下载 Watch206-S41-Motion-AB.zip](Watch206-S41-Motion-AB.zip) · [USB 采集与判断方法](../docs/FRAME_TEST.md) · [对应源码](https://github.com/xuys2025/ESP32-S3-Watch206/tree/9c304e2473a6761a8da7d595df17e6f5f7510206)

仅用于原 B16 兼容环境。压缩包共 4,790,235 字节，SHA-256 为 `a8c19b2c798fb16ed835ef6f31f274cb77a7821c4b8e11d563f690a26a2f011f`。解压后先核对包内校验值，备份整片 Flash 并确认 app0 偏移 `0x10000`、容量 `0x480000`。两个文件均为 app-only，切勿写到 `0x0` 或全片擦除。新渲染器等待真机验收。

| 文件 | 用途 | 字节 | SHA-256 |
| --- | --- | ---: | --- |
| A-native.bin | 原生渲染对照 | 3,714,560 | `480d373e4311a5c5ef1718b32e18d7539d5a7c23269fb18a0a18942bd54756fe` |
| B-compositor.bin | 新版合成器 | 3,722,352 | `4b72f342eac947099ee363a8f5b076814b86b2072a0930b1de9728c9d5e3cabd` |

## 旧版 Saver 镜像

[下载 S4.1 40 MHz 测试固件](Watch206-S4.1-QSPI40-R38-Saver.bin)

- SHA-256: `3f6c093546e72ea223c3e18f269c5f4fdf4e92ad2a23bdbe4119358758416252`
- Size: 3,585,536 bytes.
- Source: S4.1, ESP-IDF 5.5.5, 40 MHz QSPI, 38-row DMA buffer, normal power rails; experimental panel sleep/deep sleep disabled.
- Built successfully; no physical S4.1 acceptance or battery-life measurement yet.
- This is an **app-only** image, not a full flash image. Only for the original compatible B16 partition/boot environment (app0 0x10000, size 0x480000). Back up user data and verify before writing. Never use address 0x0 or full erase for this image.
- No private MQTT profile enabled in the public build; never distribute your own credential-containing build.

See [power and hardware test guide](../docs/POWER.md) for more context. Releases will be used for later hardware-validated builds.
