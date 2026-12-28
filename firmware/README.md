# Development firmware / 开发测试固件

[下载 S4.1 40 MHz 测试固件](Watch206-S4.1-QSPI40-R38-Saver.bin)

- SHA-256: `3f6c093546e72ea223c3e18f269c5f4fdf4e92ad2a23bdbe4119358758416252`
- Size: 3,585,536 bytes.
- Source: S4.1, ESP-IDF 5.5.5, 40 MHz QSPI, 38-row DMA buffer, normal power rails; experimental panel sleep/deep sleep disabled.
- Built successfully; no physical S4.1 acceptance or battery-life measurement yet.
- This is an **app-only** image, not a full flash image. Only for the original compatible B16 partition/boot environment (app0 0x10000, size 0x480000). Back up user data and verify before writing. Never use address 0x0 or full erase for this image.
- No private MQTT profile enabled in the public build; never distribute your own credential-containing build.

See [power and hardware test guide](../docs/POWER.md) for more context. Releases will be used for later hardware-validated builds.
