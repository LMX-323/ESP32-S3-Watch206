# Watch206

非官方的微雪 2.06 英寸 AMOLED 手表固件 / Unofficial smartwatch firmware for the Waveshare ESP32-S3-Touch-AMOLED-2.06.

**开发预览（S4.1） / Development preview.** 适配 410 × 502 CO5300 QSPI AMOLED、ESP32-S3、8 MB PSRAM、32 MB Flash。本版本通过云端编译与主机测试，尚未进行 S4.1 真机续航、唤醒和无线稳定性验收。不是微雪官方固件，也不支持其他型号。

当前源码已整合 WF1 无线传输和 QUICK1 一键测量。旧版 Saver 开发镜像不含这两项更新。完整构建使用下方配置，Windows 也可运行 `./tools/idf-build.ps1 -Music -DmaRows 38`。

**动效真机复测**请用[专用 A/B 测试包和 USB 采集说明](docs/FRAME_TEST.md)。[绘制量与画面对照](docs/MOTION.md)已完成，手表上的 30 / 40 FPS 目标待测。

## 特性

- [Windows 配套工具](docs/WINDOWS.md) 含运动调试台、MQTT 桌面端、MCP 配对、语音和微信中转原型。
- 中文表盘与应用界面、触摸手势、运动计步、RTC、计时与提醒。
- iPhone ANCS 通知、BLE/Wi-Fi、MQTT 消息接口、MCPWatch 交互。
- TF 卡 MP3/PCM WAV 播放、封面、歌单管理。
- [无线传输 WF1](transfer/README.md) 支持局域网和临时 WPA2 热点。手机或电脑浏览器可管理文件、续传和编辑 M3U8 歌单。网页采用 HTTP，请只在可信网络使用。
- 局部刷新与内存优化；省电模式亮度上限45%、息屏最长15秒；MQTT 事件驱动等待。
- 40 MHz QSPI 为默认保守配置，80 MHz 与独立电源轨、面板睡眠优化需额外实机验证。

## Build / 编译

Install [ESP-IDF v5.5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/get-started/), activate its environment, then from the repository root:

```sh
cd idf
idf.py -B build-s41 -D IDF_TARGET=esp32s3 -D SDKCONFIG=sdkconfig.s41 \
  -D WATCH206_MCP=ON -D WATCH206_VOICE=ON -D WATCH206_SMOOTH=ON \
  -D WATCH206_WIRELESS=ON -D WATCH206_DAILY=ON -D WATCH206_IOS=ON \
  -D WATCH206_MUSIC=ON -D WATCH206_MQTT=ON -D WATCH206_QSPI_HZ=40000000 \
  -D WATCH206_DMA_ROWS=38 build
```

The component manager resolves dependencies from `idf/dependencies.lock`. The supplied effective S4.1 config is the build seed. The integrated WF1 and QUICK1 build was tested on one Watch206. For the existing Windows SDK layout, see `tools/idf-build.ps1`.

## Flash / 烧录注意

本项目是原 B16 兼容的 app-only 固件。全新原厂板卡的启动器、分区及 NVS 兼容性尚未验证。请先备份整片 Flash，核对启动 app0 地址（0x10000）和容量（0x480000），不要把 app-only 镜像写到 0x0 或全片擦除。请勿公开任何设备备份或含私有 MQTT 凭据的固件。详见 [功耗和硬件实验说明](docs/POWER.md)。[下载 S4.1 开发测试镜像](firmware/README.md)。现阶段不提供未经真机验证的正式发行版。

## 文档

- [S4.1 全局动效、前后对照视频和性能数据](docs/MOTION.md)
- [Windows 动画模拟器、逐帧对比与实机校准](docs/SIMULATOR.md)
- [MQTT 接口](docs/MQTT.md) · [通信契约](docs/CONTRACT.md) · [PC 端协议](docs/PC-v1.md)
- [TF 音乐](music/README.md) · [电源策略](docs/POWER.md)
- PC 适配器及完整桌面 SDK 不包含在本次固件源码快照中。部分模拟器、测试脚本需另外准备已注明的依赖。

## License / 许可证

Watch206 原创部分按 Apache-2.0 发布，已有第三方组件、字体、资源按各自原始许可授权，保留版权声明。详见 [THIRD_PARTY.md](THIRD_PARTY.md) 与 `licenses/`。本项目与 Waveshare、Espressif、Apple 或 OpenAI 无官方隶属关系。
