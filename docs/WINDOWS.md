# Watch206 电脑端

这些工具按需独立运行。手表的 WF1 网页传输不需要安装电脑端程序。仓库不含已配对设备的密钥、用户证书、语音模型、SDK 或编译后的 PC 程序。

## 环境

Windows x64，Python 3.12（含 Tk），安装 pyserial、cryptography。需要手机扫码时加装 reportlab。B14、MCP 和微信启动器默认使用仓库根目录的 `local/pyidf/Scripts/python.exe`。运动 DLL 与固件模拟测试使用 `local/llvm-mingw-20250613-ucrt-x86_64`。部分测试还需要 ESP-IDF v5.5.5 源码、LVGL 9.5.0 和模拟器静态库。测试时可将环境变量 `WATCH206_DEPS` 设为已有 local 依赖目录的绝对路径。

## 一键测量 QUICK1

先运行 `./b14/check.ps1` 构建 steps.dll 并测试，再运行根目录的 B14.cmd。手表连入同一可信网络，停留在 Wi-Fi 设置页。点击一键测量，核对双方数字后在手表确认。传输期间请先退出 WF1。详见[运动面板](../b14/README.md)。电脑端比较算法保留 Espruino 的 MPL-2.0 声明。

## MQTT 桌面端

在根目录运行 `./desktop/prepare.ps1`，将校验过的 Mosquitto 2.1.4 和 Paho 2.1.0 等依赖解压到新建的 lab 目录。可用 -FromCache 指向已有下载缓存。不会安装系统服务。将 `WATCH206_PYTHON` 设为 Python 可执行文件的完整路径，否则启动器尝试本机 Codex Python。

- 01 启动本机回环模式，02 停止，03 查看状态。启动后会通过 wttr.in 获取天气。04 选择一个本机会话同步状态，05 发出交互消息。仅在有需要时选择会话。
- 06 在本机准备局域网凭据，输入固定私网 IPv4。07 启动 LAN 模式。08 显示手机使用的密码，09 在指定手机地址下载公开证书后或五分钟后关闭，10 临时显示密码二维码。务必核对证书指纹，勿分享屏幕。详见[连接说明](MQTT.md)。
- 可选的直连固件需要在停止桌面端后执行 `desktop\Watch206.cmd export-profile`，仅首次生成 desktop/private/private_profile.h。该文件含密码。只在个人构建中复制到 idf/main/mq/ 下并重新编译。保留原文件可让 LAN 模式接收直连快照回执。严禁分享此头文件、构建目录或含私有配置的固件。
- `desktop/smoke.py` 使用临时文件、回环 TLS、合成会话和模拟天气测试启动器及表端 C 协议。加 --live-weather 可测试在线天气。仅在独立测试环境显式运行 desktop/test_lan.py，它需要已配置的测试 LAN 并会发送测试包。

## MCP、语音与微信

- mcpwatch/bridge.py 提供 stdio 交互。可先用 `python -I -B -X utf8 mcpwatch/verify.py` 离线测试。可选的 install.py 会修改当前用户 Codex 配置和 hooks 文件，使用前请查看脚本、备份配置并自行决定是否启用。审批钩子需要单独审核，普通消息不能授权命令。
- 安装后用根目录 Watch206-Pair.cmd 检查唯一连接的设备并通过 USB 配对。仅在可信内网使用。配对信息在本机用户目录，临时 MCP 会话随重启失效。普通请求可包含明文工具参数。
- Windows 本地听写可用 .NET Framework 的 csc.exe 引用 System.Speech.dll 将 mcpwatch/Dictate.cs 编译为同目录 Dictate.exe。Paraformer 支持需要另备模型和 sherpa_onnx。upgrade_voice.py 和 install_paraformer.py 仅用于匹配指定旧版校验值的升级。doubao_asr.py 是独立的可选联网识别模块，调用时会上传语音。
- [微信中转原型](../wechat/README.md)需先运行 `./wechat/build.ps1`。请先使用演练模式。测试脚本 `./wechat/test.ps1` 使用本地模拟窗口。
