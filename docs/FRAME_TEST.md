# Watch206 应用列表与控制中心真机复测

[下载 A/B 测试包](../firmware/Watch206-S41-Motion-AB.zip) · [校验值](../firmware/SHA256SUMS.txt) · [渲染改动和主机回归](MOTION.md)

**只测新版就用 B。** 要测净提升，请在同一块表上先测 A 再测 B。两份都是 40 MHz QSPI、38 行双缓冲、带 WF1 和 QUICK1 的 S4.1 测试镜像。A 保留原生渲染，B 启用新合成器和滑动调度。两版都在内存记录数据，手势结束后才从 USB 输出。

## 交给测试者

1. 仅适用于微雪 ESP32-S3-Touch-AMOLED-2.06、原 B16 兼容启动环境。先备份整片 Flash，核实启动分区是 app0、偏移 `0x10000`、容量 `0x480000`。分区不符或不确定时请停止。
2. 在 Windows 解压完整测试包，在解压目录打开 PowerShell。用 `Get-FileHash ./*.bin` 比对包内 `SHA256SUMS.txt`。A 是 `A-native.bin`，B 是 `B-compositor.bin`。两者固件版本号相同，报告会自动识别渲染器。校验通过后按已有升级流程写入所选的 **app-only** 镜像，切勿写到 `0x0` 或全片擦除。
3. 连接 USB，退出占用该串口的程序。手表点亮并停在 Mono 表盘，打开 Wi-Fi，关闭省电、调试服务、配对、文件传输和音乐播放。两次保持蓝牙、网络、亮度和通知条件一致。记录实际条件。性能采样期间不要触屏。
4. 确保 PATH 可找到 Python 3.9+ 的 `python.exe`。将下方 COM7 换成手表串口。脚本使用 Windows 自带的串口接口，仅发送固定手势，不刷机。

~~~powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/motion-capture.ps1 -Port COM7 -Rounds 5
~~~

每轮依次打开应用列表、返回、打开控制中心、返回。默认五轮，支持 3 至 12 轮。五轮约需 20 秒。输出在 `build/traces/`，也可用 `-OutputDir` 指定目录。请保留每组的 **`.log`、`.frames.csv`、`.summary.csv`**，附上 Wi-Fi、蓝牙、播放状态和肉眼观察到的卡顿、残影、断触。无需发送设备备份。

- 脚本退出码 0 表示四个方向均通过 30 FPS 门槛，1 表示数据有效但未达标。两种都请保留结果。退出码 2 表示采集或日志异常。若看到 TOUCH、INTERRUPT、BUSY、PAGE、TRUNCATED、SWIPE 或超时，请保留失败日志，排除干扰后从表盘重跑完整一组。
- 有两组时，用实际文件名代替下面的 B.log 和 A.log。脚本会核对渲染器、屏幕时钟、缓冲行数、表盘、省电模式和轮数，另写出 `.ab.csv`。只复算一份时去掉 `--reference` 和后面的路径。

~~~powershell
python tools/motion-report.py build/traces/B.log --reference build/traces/A.log
~~~

复测结束后再用手指慢拖、快速甩动、中途接住反向、立即返回，并在来通知、切换分钟和熄屏唤醒后重试。自动回放测量最后一个 DMA 分块完成的节奏，无法直接测量光学刷新率、触摸中断延时或耗电。

## 判定与定位

每个方向合并有效轮次，用间隔个数除以总秒数计算 FPS。P95 取排序后第 ⌈0.95 × 间隔数⌉ 项。要求四个方向及总体平均均达到 30 FPS 且 P95 ≤ 1/30 秒。进阶目标为 40 FPS 且 P95 ≤ 25 ms。另看单轮最大间隔和超预算次数，避免均值掩盖停顿。

[PR #5 的历史记录](https://github.com/LMX-323/ESP32-S3-Watch206/blob/1f1bdb5bffcd28543fffbd4a10b9fb58883b830f/docs/motion/hardware-20261229/dma-observations.csv)来自开启 Wi-Fi、USB 轮询 PERF 的 Quick + Motion 镜像，合计 90 个间隔、4,529 ms。报告的 `delta_fps` 在汇总表中相对该历史记录，在 `.ab.csv` 中相对同机 A。原记录缺少手指轨迹，跨采集方式的差值只作参考。

- `reuse_pct` 是计分间隔终点帧中，取自缓存的像素总数占提交像素总数的百分比。A 应为 0。若 B 某方向为 0，检查可用 PSRAM、表盘及是否有滚动或打断。
- `mean_first_flush_us` 包含布局、首块准备及可能的缓冲等待。`mean_wait_us` 是 LVGL 等待缓冲的累计时间取帧平均。`mean_tail_us` 是末块提交到 DMA 完成的平均耗时，包含驱动调用和字节交换。双缓冲下各阶段可能重叠，不能直接相加。
- `.frames.csv` 保留所有帧。按住 60 ms，移动 360 ms 后松开。计分从起点后 60 ms 起的首个完帧到目标页首次完帧。若落定时没有重绘，则用最后一个完成帧，并核对最终页面。`interval_us=0` 表示没有计分的前序间隔。中途长帧全部保留，每段至少五个有效间隔，且松手后须有完帧。

## 构建与协议

按[完整构建说明](../README.md#build--编译)使用独立构建目录，在 `build` 前追加 `-D WATCH206_FRAME_TEST=ON`。A 加 `-D WATCH206_COMPOSITOR=OFF`，B 加 `-D WATCH206_COMPOSITOR=ON`。已有本地 SDK 的 Windows 环境可用 `./tools/idf-build.ps1 -Music -DmaRows 38 -FrameTest` 构建 B，加 `-NativeRenderer` 构建 A。常规构建关闭回放，保留 USB PERF。

USB 接受 `@编号 FRAMETEST APPS` 和 `@编号 FRAMETEST CONTROL`。从表盘打开指定页，从该页返回。裸命令 `@编号 FRAMETEST` 保留旧版 FRAME 行和四字段 OK。详细模式每帧一条 TRACE，每个手势一条 OK。

~~~text
!id TRACE start_us first_flush_us last_flush_us done_us pixels chunks wait_us page reused
!id OK source target release_us count compositor qspi_hz dma_rows face saver
~~~

时刻以本次回放起点为零，`wait_us` 为时长。页面编号 0、4、8 分别是表盘、应用列表、控制中心。`compositor` 表示渲染器已启用，实际复用量看 `reused`。离线单元测试为 `python tools/test_motion_report.py`，使用合成时间戳。
