# 用 Metalio E-INK4 校准 Watch206 绘制速度

这个工具只执行一次临时测速。镜像 `build/reader-cal/watch206_ram.bin` 由 ESP32-S3 ROM 加载到 RAM。**禁止用烧录工具、OTA 或 `idf.py flash` 写入这个镜像。** 它没有 Flash 启动所需的布局。

## 2026-12-28 的校准结果

COM3 上的 Metalio 与本机设备记录匹配。ROM 报告 ESP32-S3 v0.2 和 8 MB 封装内 PSRAM。两轮 RAM 测速后均确认 CodeTalky `0dc4e4d0a3` 从 `ota_1` 启动。第二轮启动日志记录了触控识别、界面就绪、墨水屏全刷、灰阶刷新和 Wi-Fi 获得地址。没有手动操作触摸屏或逐项核对用户文件。

[第二轮原始测量](metalio-s3.txt)中，每个场景的九次微秒计时都相同。CPU 周期计数涵盖的区间稍长，换算后比微秒计时多约 13 至 26 µs。以下结果仅用于估算固定场景的绘制耗时，不能据此推断调度抖动或真表帧率。

| 场景 | S3 绘制 ms | 模型估算 ms | 用途 |
| --- | ---: | ---: | --- |
| 纯色填充 | 6.525 | 6.543 | 拟合 |
| 控制中心 | 22.333 | 22.044 | 拟合 |
| 应用网格 | 24.820 | 25.054 | 拟合 |
| Mono 表盘 | 18.630 | 18.644 | 拟合 |
| 滑动中间帧 | 39.999 | 40.368 | 校验 |
| 大号时间局部重绘 | 11.480 | 10.070 | 校验 |
| 电池图标局部重绘 | 0.527 | 0.488 | 校验 |
| 单个控制块 | 2.791 | 2.712 | 校验 |
| 网格覆盖表盘 | 22.182 | 22.357 | 校验 |
| 半透明叠加 | 29.153 | 29.745 | 校验 |

六个校验场景的平均绝对百分比误差为 4.37%，最大为 12.29%。结果按整帧工作量计算，模拟器逐块取整时会相差几微秒。滑动和局部重绘的首轮误差曾用于改进模型结构。

## 原系统如何保留

- 启动测试会复位阅读器。先保存正在编辑的内容，等阅读器空闲且没有进行系统升级或文件写入。复位会丢失未保存的运行状态。
- 加载器只向指定的 Espressif USB Serial/JTAG 端口连接，读取本地 CodeTalky 备份说明中的设备标识，同芯片返回的 MAC 和 PSRAM 规格比对。它不读取备份镜像、书库、配网信息或登录凭据。
- 通过 [esptool 的 RAM 加载功能](https://docs.espressif.com/projects/esptool/en/release-v4/esp32s3/esptool/advanced-commands.html)直接运行，保留当前 Flash 中的引导程序、分区表、两个应用槽和数据。固件不启动 NVS、存储卡、无线、充电管理或墨水屏驱动。测试期间墨水屏可能一直显示上一幅画面。
- 采集完成、报错或中止时，电脑端都尝试发出硬件复位。固件重复发送报告三次后也会尝试自行重启。若串口显示仍在下载模式，工具会复核设备身份并通过 ROM 再执行一次硬复位。启动检查要求看到 CodeTalky 项目名、版本与分区、界面就绪、触摸控制器和显示刷新，过滤后的记录保存在 `build/reader-cal/boot-*.txt`。
- 若 USB 断开或仍停在下载模式，松开 BOOT，用设备复位键或正常关机再开机。阅读器有电池，拔 USB 不一定触发复位。**不需要恢复出厂设置，也不要把旧备份覆盖到当前设备。** 日志可用于核对版本和分区，无法验证每本书的内容或手动触控体验。

## 已有镜像时

在仓库根目录的 Windows PowerShell 执行。第一条命令只验证文件，第二条列出 USB 串口。最后一条会复位并运行测试，下例的 COM3 应按当次枚举结果替换。

```powershell
python.exe -I calibration/reader.py check
uv.exe run --offline --no-project --with esptool==4.8.1 python -I -m serial.tools.list_ports -v
uv.exe run --offline --no-project --with esptool==4.8.1 python -I calibration/reader.py run --port COM3
```

这里沿用本机已缓存的 esptool 4.8.1。默认设备记录位于相邻项目 `../CodeTalky/backup/README.md`。若备份目录搬家，用 `--record` 指定该说明文件。工具没有跳过身份检查的参数。若检测到镜像或模拟器模型变化，先重新构建。

旧报告对应更新字体前的绘制负载。[同期主机数据](metalio-host.txt)保留了当时各场景的像素数、分块数、任务数、模型耗时和大字像素数。第一条命令离线复核历史结果。第二条命令中的路径需要换成与当前构建匹配的新报告，写入配置时只接受当前生成的 `build/reader-cal/host.txt`。两条命令均不访问设备。

```powershell
python.exe -I calibration/reader.py analyze calibration/metalio-s3.txt --host calibration/metalio-host.txt
python.exe -I calibration/reader.py analyze build/reader-cal/metalio-NEW.txt --apply
python.exe -I tools/sim-check.py
```

本次已创建 `build/sim/Watch206.ini`。重新打开模拟器后，面板显示「S3 绘制校准 · 估算」。拟合值为 `cpu_permille=1118`、`task_ns=87431`、`large_px_ns=160`，保留每块传输开销 `setup_us=185` 和 `fitted=0`。若已存在不同的配置，`--apply` 会停止并保留原文件。用 `.\build\sim\Watch206.exe --cpu=1000` 可临时对照原模型。移走此配置可恢复默认值。

## 测量口径

- S3 主频 240 MHz，UI 在核心 1，8 MB 八线 PSRAM 配置 80 MHz，LVGL 9.5.0，410 × 502 RGB565，38 行双 DMA 缓冲。用项目中的 `box`、`label`、`glyph`、字库子集和矢量图标构造固定场景。较大的字形数据在 PSRAM 中。
- 重绘前先单独运行一次模拟器的任务估算器。随后撤销计数钩子并预热，采集九次从 LVGL 刷新开始到最后一块 RGB565 字节交换完成的微秒数。计时不含串口打印、输入等待、墨水屏刷新或 QSPI 传输。
- 同时测量整个 `lv_refr_now` 的 CPU 周期数。与微秒计时相差超过 100 µs 且超过 5% 时拒绝拟合。电脑重放要求像素数、分块数、任务数和原模型耗时与设备一致。实测后在计时区间外增加了大字号像素统计，表中该项取自电脑重放。
- 用纯色填充、控制中心、应用网格的相对误差平方和拟合基础倍率与单任务开销。用 Mono 的剩余耗时估算行高至少 60 的标签每个裁剪后像素的附加成本。任一场景的中位绝对偏差超过中位数的 10%，或其余六个场景中任一估计误差超过 30%，均拒绝应用。旧版五场景报告只做诊断。
- 这是 CPU 近似校准。代码驻留片内 RAM，字形读取、编译配置、页面复杂度和后台负载与真实手表有差异。AMOLED 传输、触摸和实际帧率仍需手表实测。完整的手表流程见 [模拟器文档](../docs/SIMULATOR.md)。

## 重新构建和离线验证

本机使用 WSL、ESP-IDF v5.5.4、GCC、CMake、Ninja 和 rsync。依赖归档为 `local/lvgl-idf.zip`，与 `tools/sim-build.ps1` 的 LVGL 9.5.0 归档一致。脚本只在独立缓存目录和 `build/reader-cal` 构建，不修改阅读器工程。

```powershell
wsl.exe -- bash calibration/build.sh
uv.exe run --offline --no-project --with esptool==4.8.1 python -I calibration/test_reader.py
```

构建先在 Linux 主机实际重绘十个场景，再交叉编译并检查最终链接符号、RAM 段边界、入口和镜像校验值。主机自测输出标为 HOST，采集器会拒绝用主机耗时拟合 S3 参数。离线测试使用模拟端口和真实 esptool 加载逻辑，不连接任何硬件。
