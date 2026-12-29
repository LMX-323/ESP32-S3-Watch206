# Watch206 动画模拟器

双击 `build\sim\Watch206.exe`，在左侧用鼠标拖动手表。右侧点击 **滑动回放**，依次打开并退出控制中心、卡片、应用列表和通知页。点击 **导出 CSV**，逐帧数据会写到程序所在目录。首次启动默认选中 40 MHz，保持亮屏一小时。模拟器不连接真实无线设备，音乐使用桌面静音输出。

## 动画改版时怎么用

| 操作 | 快捷键 |
| --- | --- |
| 切换 S4.1 默认 40 MHz、实验 80 MHz、PC 原速 | `5`、`6`、`7` |
| 回放或停止、导出 CSV、清零 | `8`、`9`、`0` |
| 回到表盘、返回上一层、息屏或唤醒、切换亮屏锁 | `1`、`Esc`、空格、`L` |
| 应用列表、卡片、通知、控制中心、设置、表盘管理 | `A`、`K`、`I`、`P`、`T`、`F` |
| 切换调试层，打开后显示安全边界或轨迹 | `F1`，再按 `F2` 或 `F3` |

交互模式会读写工作目录的 `TF4-preferences`。回放从当前表盘出发，启动回放、切换档位或清零均会重置采样。若需比较两个版本，用固定的无窗口基准。基准使用相同的 Mono 表盘、时钟和手势，不读个人偏好。

在项目根目录运行以下命令。构建前关闭正在运行的模拟器。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/sim-build.ps1 -Run
```

已有模拟器在运行时，可以单独构建并比较动效，保留原窗口。若要复用原来的计时参数，并且 `build/sim/Watch206.ini` 存在，请在首次构建后复制到新目录。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/sim-build.ps1 -BuildDir build/sim-motion -Legacy
if (Test-Path build/sim/Watch206.ini) { Copy-Item build/sim/Watch206.ini build/sim-motion/Watch206.ini }
python tools/sim-check.py --build-dir build/sim-motion --legacy
```

编译需要 Visual Studio x64 C++ 构建工具、Windows SDK、CMake ≥ 3.20、Ninja 和 clang-cl，可用 `-ClangCl` 传入路径。脚本优先使用 `local/lvgl-9.5.0`，也支持自动获取并校验乐鑫组件仓库的 LVGL 9.5.0 源码。只运行编译好的程序无需这些依赖。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/sim-build.ps1 -Legacy
python tools/sim-check.py --legacy
```

只验收 40 MHz 时使用 `python tools/sim-check.py --legacy --40-only`，会跳过 80 MHz 对比。局部刷新检查也可以在空目录单独运行 `Watch206.exe --test-refresh`，结果写入 `refresh.txt`。它检查亮度滑条的 20 次局部重绘、息屏唤醒、网络名滚动和 Codex 长消息滑动。模拟器在 Windows 预览层模拟屏幕亮度，调光本身不计入传输像素。

默认检查会在 `build/checks/<时间>/` 保存 40 MHz、重复运行和 80 MHz 的 `summary.csv` 与 `frames.csv`，检查目标页面、逐帧一致性、分块和双缓冲时序。把改版前的汇总文件传给 `python tools/sim-check.py --compare <旧版汇总文件路径>`，可比较 P95 和最长帧间隔的变化。两次运行应使用同一套计时参数。旧版 Mono 的布局检查和偏好恢复使用 `Watch206Legacy.exe`。完整界面新增了音乐图标和可滚动列表。更早的 `--test` 预设启动时有三条通知，当前源码的 Mono 首页为空，该历史用例不适合验收本版。

也可在独立输出目录运行 `Watch206.exe --bench`，会覆盖 `summary.csv`、`frames.csv` 和 `startup.csv`。最后一份单独记录启动整屏刷新。`--pair` 仅回放前两条手势，`--mhz=80` 改用 80 MHz。`--smoke` 使用 Windows 实时时钟和隐藏窗口，跑过面板按钮、八条手势和模式切换，写出 `preview.png` 与 `interactive.csv`，请使用空工作目录。

[动效说明和对照视频](MOTION.md)附带本次基准的计时配置。安装带 libx264 的 FFmpeg 后可运行 `python tools/sim-preview.py --build-dir build/sim` 生成无声演示。脚本按每次传输完成时间编码，并复核解码时间戳。已有 `--bench --showcase --capture-apps` 输出时，可通过 `--from-dir` 指定原始目录。

## 打开应用和返回

点击应用图标后，圆角边框从图标的实际位置展开。前几帧淡出图标，随后仅重绘新露出的内容和边框。文字、图标和应用内容保持原始分辨率，不分配全屏截图，也不做全屏缩放。按返回键时收回对应位置，左边缘右滑时页面直接跟手。进入二级页从右侧展开，原地更新数据不会反复触发转场。

展开和收起默认分别用 265 和 205 毫秒，省电模式将这两段时间缩短四分之一。四次曲线按已过时间计算，收尾时速度和加速度均为零。图标短暂放大，文字按可见范围分行淡入，共用的状态栏保持稳定。活动环独立完成扫动，实际显示时长还取决于刷新和传输耗时。

在不同空目录分别运行 `--bench --open-app --capture-apps` 和 `--bench --close-app --capture-apps`。两段都使用默认网格左上角的「今日活动」，分别从松手和调用返回开始计时，导出 `frames.csv` 和逐帧 PNG。去掉 `--capture-apps` 可仅导出 CSV。场景 9 和 10 记录打开和收起，第一帧的 `scene_us` 包含首帧绘制及传输。两段动画中活动页的根坐标保持不变，可通过 PNG 检查展开区域。

`--test-motion` 将每步的局部刷新结果与同一时刻重新绘制的整屏逐像素比较，并检查图标位置、快速返回、连续点击、侧滑接管、隐私锁和提醒打断。记录保存在 `motion.txt`，整屏对照缓冲只存在于桌面测试中。以上两段基准和动效测试已纳入 `sim-check.py`。

## 首页四向滑动和打断

从表盘向上拖动，竖向手势越过 12 px 后，表盘和应用列表按手指的完整位移一起移动。手指停住再松开，系统根据当前位置决定打开或回弹。快速甩动会考虑松手时的速度。过渡完成前再次按下可停住两页，继续拖动或反向都可以。应用列表向下滑时，只有从列表顶部起手才会返回首页。

下拉控制中心、左滑卡片、右滑通知也使用双页跟手。常规松手从表盘滑出 55 px 即可打开，从相邻页滑回 80 px 即可返回。快速甩动和反向拖动结合末段速度判断。拖动时保持手指与画面一一对应，松手后才应用缓动。列表滚动、拖动排序和左边缘返回各自保留原来的手势范围。

用空目录分别保存以下运行的结果，避免同名输出相互覆盖。

| 参数 | 输出 |
| --- | --- |
| `--bench --capture-apps` | 常规八条手势和第 5 段首页上滑的逐帧 PNG，文件名里的微秒数对应 `scene_us` |
| `--bench --catch-apps --capture-apps` | 短滑松手、接住回弹、上甩、再次接住并下拉的连续操作，输出 PNG 和 `frames.csv`。该段包含刻意停留，不参与常规帧率比较 |
| `--test-launcher` | 使用 LVGL 触摸事件检查位移、双页拼接、反向接管、图标点击、列表滚动、息屏和提醒打断，输出 `launcher.txt` |

## 如何读数据

模拟器的 FPS 取决于模型参数。新合成器把直接复制、写入缓存和填黑分别记为 `reused_px`、`stored_px`、`cleared_px`。对应每像素 8、8、2 周期是估值，尚未校准 PSRAM 争用或实际调度。请用[固定输入的工作量对照](MOTION.md)比较渲染路径，用[手表的 DMA 完帧日志](FRAME_TEST.md)验收流畅度。

- **平均 FPS** 取有效帧间隔平均值的倒数。P95 是按从小到大排列后第 95 百分位的帧间隔，橙色柱表示超过 33.33 ms。面板取最近 120 帧，导出保留最近 2048 帧。图表顶部约为 48 ms，完整数值见 CSV。
- `interval_us` 是连续两次整帧完成的间隔。每段首帧、回放开头预设按住的空档、手动模式中前帧无运动且间隔大于 150 ms 的空档记为 0，不计入统计。`scene` 为 1–8 的手势编号，手动操作为 0。`scene_us` 从本段手势起算。`end_us` 从采样重置起算。
- `frame_us` 是该帧从刷新开始到最后一个传输块完成的耗时。`draw_us` 和 `qspi_us` 可以重叠。`pixels`、`chunks`、`tasks` 分别记录实际刷新像素、分块数和绘制任务数。PC 档关闭模拟等待，记录主机的绘制与像素转换时间。统计不包含 Windows 最终合成和物理面板扫描。
- `x/y/pressed` 是最近一次 LVGL 输入采样，`root_x/root_y` 是该帧活动页面根对象的位置。只有画面更新才会记录一行。第 5 段打开应用列表时，`page=0` 的 `root_y` 是表盘位置，应用列表在其下方 502 px 处。切换完成后 `page=4`，此时 `root_y=0` 表示列表已经到位。控制中心在表盘上方 502 px，卡片和通知分别在表盘右侧和左侧 410 px。

## 时序模型与误差

沿用 `ui/`、`music/` 的界面和 LVGL 9.5.0 软件绘制，直接读取最终绘制任务及裁剪区域。参照 `idf/main/board.inc` 和 `idf/sdkconfig.s41`，分辨率 410 × 502，RGB565，偶数边界，38 行双缓冲，16 ms 刷新周期，定时器等待按 4 ms 取整。大块绘制与上块传输并行，按每块较晚的可提交时间开始传输，每帧等最后一块完成。交互模式用高精度计时器等待，仍可能受 Windows 调度影响。

40 MHz 四线传输 205820 个 RGB565 像素的纯数据时间是 20.582 ms，80 MHz 是 10.291 ms。初值参考[同型号面板的另一套驱动测量](https://github.com/chipguyhere/ESP32-S3-Touch-AMOLED-2.06_display/blob/main/README-engineering.md)，其 12 块填屏在 40 MHz 下约为 22.8 ms。将差值均摊为每块约 185 µs 的综合开销。S4.1 满屏分 14 块，实际驱动开销仍待测。80 MHz 只用于模拟对比。

`sim/timing.inc` 中各类绘制任务的周期权重是估计值，按活跃核心 240 MHz 换算。`--cpu=1000` 表示默认权重，`--setup=185` 表示每块开销 185 µs。模拟器没有逐指令模拟 Xtensa、PSRAM 缓存、动态调频、任务抢占、触摸中断或无线负载。大幅修改绘制方式后应重测。未取得本机数据时，只用结果比较改版趋势。

## 用实机校准 40 MHz

1. 使用支持 `FRAMETEST` 的 S4.1 测试固件。编译时在根 README 的 `idf.py` 参数中加 `-D WATCH206_FRAME_TEST=ON`，保持 40 MHz、38 行、MCP 和其他 S4.1 功能开启，并使用单独构建目录。默认发布镜像没有这个命令。模拟器和采集脚本都不会烧录设备。
2. 打开 Mono 表盘，关闭省电和弹窗，保持亮屏，采集期间不要触摸屏幕。关闭占用端口的串口工具。把示例端口改为手表实际 USB 串口。
3. 运行采集命令，每个方向默认采五次。采集程序仅向指定端口发送 `@编号 FRAMETEST`，保存时间戳和结束标记。已有同格式日志可直接用于拟合。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/sim-capture.ps1 -Port COM7
python tools/sim-calibrate.py <采集生成的日志路径>
python tools/sim-calibrate.py <采集生成的日志路径> --apply
```

每个方向至少需要三次有效记录。程序保留各方向最后一次用于验证，使用其余记录拟合绘制权重和传输开销。只有两个方向的 P50、P95 和帧数相对误差均不超过 10%，且指定了 `--apply` 时才会写入或替换 `build/sim/Watch206.ini`。重启生效。移走该文件可恢复初值。这个阈值只检验控制中心往返两段手势，不能证明其他页面、80 MHz 或所有负载下有相同精度。
