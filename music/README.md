# Watch206 本地音乐 · B16 MCP2 TF4

在 B16 Wrist（LAN1、LAB2、iPhone、MCP2）上新增可选编译项。仅在启用 WATCH206_MUSIC 时增加页面。保留已有页面编号、原九个应用排序数据和分区，使用独立位置记录 slot21、全局扬声器音量 slot22 和播放模式 slot23，不包含串口、下载音乐或烧录步骤。

## 使用

- 将自有 MP3 或 PCM WAV 放入 FAT32 卡的 Music 目录，也会扫描根目录及其他文件夹。默认跳过以点开头的项目和 System Volume Information。最多向下三层，遇到 4,096 项或 128 首就停止，路径含挂载点最多 255 个 UTF-8 字节。先按遍历顺序取样，再按完整路径排序。此配置不支持 exFAT，音乐与封面文件只读，手表仅在 Playlists 目录管理歌单，编译时禁止挂载失败自动格式化。
- 表盘上滑进入三列应用网格，默认第二排中间是「音乐」。上下滑动浏览，只有从顶部开始下滑才回表盘。从下方滑到顶后，需松手再下滑。长按图标可跨行排序，拖到边缘会自动滚动。应用页上滑从底部开始也只滚动网格。左边缘右滑仍然返回。
- 曲库上下连续滑动，一屏六行，支持惯性滚动和右侧位置指示。回到曲库时恢复滚动位置。选中曲目以青绿色高亮。播放页用中间圆键播放或暂停，左右键切歌，长按中间键停止。点右上角查看播放队列，从左边缘右滑回上一级。音乐页底边上滑回表盘。重扫会中止播放并重建列表。重新插卡后点重扫。
- 横拖播放进度条预览目标时间，松手定位，也可点按跳转。暂停时拖动不会自动播放。左上角依次切换列表播放、列表循环和单曲循环，重启保留。列表默认顺序播完停止。手动上一首和下一首可首尾切换。时长前的 ~ 表示按首帧码率估算，VBR 可能偏差较大。首次向后段跳转时，MP3 在音频任务分段扫帧建索引，显示「正在定位」，完成后校正时长。文件越长或卡越慢，首次等待越久。后续复用当前流的索引。WAV 直接定位。
- 从表盘下拉进入控制中心。上条横拖调亮度，下条横拖调全局扬声器音量。默认 35%，零音量静音，界面最大值映射到编解码器 70，未实测声压。调整时后台播放实时跟随，松开写入偏好，重启恢复，无需插卡或先打开音乐。该设置不改变话筒增益或振动强度。
- 熄屏或返回表盘继续播放，不持有亮屏锁。暂停时关闭功放输出并释放 I²S 和防浅睡眠锁。离开页面后，暂停状态最长保留约一分钟，之后关闭文件并卸载。停止后退出立即卸载。再次进入可控制仍在播放或暂停的曲目。语音按住和提醒弹层请求暂停，手动恢复。后台发生坏文件或掉卡时停止，不反复重试。
- 支持常用 MPEG Layer III、无压缩整数 PCM WAV，单声道或双声道，WAV 为 8/16/24/32 位，采样率 8、11.025、12、16、22.05、24、32、44.1、48 kHz。原采样率输出到单扬声器，两声道取平均并同时送到左右槽。专用字库覆盖 GB2312 汉字和常用标点，缺字替换为 ?，不改实际路径。超长显示用省略号。

## 封面和歌单

- 点封面空白处隐藏控制按钮，再点恢复。沉浸显示保留状态栏、歌名和 3 像素进度线，自动换曲时保持。细线不响应拖动，点一下恢复正常界面再拖动进度条。
- 先读 MP3 ID3v2.3/2.4 的 TIT2、TPE1 和 APIC，优先正面图片。其次找同名 .jpg、.png、.jpeg，再找同目录 cover.jpg、folder.jpg、cover.png、folder.png。缺图或超限时显示唱片，缺标题时使用文件名。暂不处理压缩、加密和去同步标签。图片居中裁切到 410 × 502，原文件不改写。标签大小上限 8 MiB，单张压缩图上限 1.5 MiB，最长边 4096 像素。普通 JPEG 用 TJpgDec 分块绘制，最多 4194304 像素。其余 JPEG 和 PNG 用 stb_image 解码，最多 160 万像素，解码工作区上限 4.5 MiB。内存不足时优先确保音频运行。
- 打开「歌单 → 新建」，选自动编号、中文预设或英文数字键盘输入，确定后按想听的顺序点选歌曲。点「完成」进入编辑页，长按行拖动排序，停在边缘可跨屏。点右侧「移除」去掉单项，编辑页也可添加、改名、清空、删除。点「保存」提交，直接返回放弃草稿。清空后仍需保存，删除确认后立即生效。音乐文件始终保留。
- 每张卡最多列出 32 个歌单，每个最多 128 项。电脑端编辑 TF 根目录 Playlists 下的 UTF-8 .m3u8 文件，文件名就是歌单名，支持中文（名称最长 95 个 UTF-8 字节）。一行一个相对路径，建议使用下例的格式，允许 BOM、CRLF、正反斜线和 # 注释。手表重写时输出标准头及路径，其他注释不保留。只允许引用这张卡上已扫描的音乐，缺失项保留路径并跳过，无法完整读入的歌单禁止在手表编辑。电脑修改后安全弹出，再在手表「全部」中重扫。保存期间请勿拔卡。

~~~text
#EXTM3U
../Music/曲目 B.wav
../Music/曲目 A.mp3
~~~

- 临时文件使用 .tf4-tmp 后缀，提交时将旧版转为 .tf4-bak，再将临时文件改为正式名称。上次写入在两个改名步骤间中断时，下次扫描会尝试恢复缺失的旧歌单。FAT32 不提供完整断电事务保证，临时文件可能保留。请为重要歌单另存备份。

## 编译与复测

在独立项目目录中使用 PowerShell 7。SDK 参数只定位既有工具，输出、约束副本、组件缓存和测试目录均在本副本 local。已有完整工具的独立项目可省略 -SdkRoot。若从源码包重建，先创建 local，复用相同基线的 idf/managed_components 与 local/idf-cache，或让 IDF 组件管理器按 dependencies.lock 获取依赖。源码包不含 SDK。Windows 测试使用项目已有 B14-ui 的 LVGL 9.5.0 静态库和 LLVM-MinGW。合成信号生成器依赖 Codex Python 3.12 和仅保存在 local/encoder 的 lameenc 1.8.1，解压便携包直接复测不需要编码器。

~~~powershell
./tools/idf-build.ps1 -Music -SdkRoot ../watch206/local -Jobs 7
./tools/test-music.ps1 -SdkRoot ../watch206/local
./tools/test-music-fat.ps1 -SdkRoot ../watch206/local
./tools/test-music-b16.ps1 -SdkRoot ../watch206/local
~~~

默认 -Music 启用 iPhone、Daily、Wireless、Smooth 和 MCP2 Voice。产物在 local/build-s3-wireless-daily-ios-music。单独使用原 -iPhone 入口仍构建原配置。

## 合并契约

- 从原始 B16 Wrist 合并选 Watch206-TF4.patch。已合入 TF3 时只用 TF3-to-TF4.patch。两份补丁二选一，勿叠加。如果其他会话也扩展了应用网格，合并时一起核对 GRID_COUNT、grid_order、位置键和手势归属。
- slot7 仍存原始 19 字节布局，slot21 以 1 字节保存音乐插入位置 0 至 9。无效或缺失时使用 4。slot22 单字节保存音量 0 至 100。固件通过 system_volume() 读取主音量，当前扬声器输出为音乐，后续新增输出也应读取该接口。slot23 保存播放模式，取值 0 至 2。旧固件忽略新增键。普通应用与音乐共用点击、长按拖动和排序流程，应用网格偏移与功能卡片偏移独立。返回应用网格时恢复位置，回表盘后清零。

- 仅在对方独立集成副本执行 git apply --check --whitespace=nowarn <补丁>，无冲突再执行 git apply --whitespace=nowarn <补丁>。无需 git init。还原前先执行 git apply -R --check --whitespace=nowarn <补丁>，确认上下文一致后执行 git apply -R --whitespace=nowarn <补丁>。若共享文件已有新改动则人工合并对应片段，切勿整包覆盖。原文件压缩包仅覆盖本补丁修改的基线文件，新增文件由反向补丁移除。
- music/music.h 定义命令、快照、歌单与播放队列。曲库代号、播放实例号、歌单修订号和写入回执分别防止换卡、切歌和编辑时误用旧数据。music_choose 选择歌单及行号，music_sheet_get 读取快照，music_save 异步提交草稿。只有保存成功才更新队列。音乐任务保留独占挂载、卸载及音频控制权，优先级 5，外部栈 16 KiB。低优先级 2 的媒体任务按需启动，外部栈 24 KiB，串行读取封面和提交歌单，卸载前等待在途 I/O 完成。RGB565 封面缓冲约 402 KiB，页面销毁时释放。播放器仅在显示播放页时请求封面。
- 新页面 MUSIC 追加在 PAGE_COUNT 之前，动作占用 350 至 385。共享触点为 ui/watch.h、internal.h、apps.c、watch.c、deck.inc、inbox.inc、shell.c、alerts.inc 和 mcpwatch/voice.inc。music_voice_acquire 和 music_voice_release 由 MCP2 录音任务调用，避免录音与变采样率播放同时重配总线。没有修改上游 audio_hw。构建触点为两个 CMakeLists、sdkconfig.music、tools/idf-build.ps1。桌面入口在 sim/desktop.c，单独测试脚本位于 tools。
- Windows 模拟器使用当前工作目录 sdcard 文件夹。它在虚拟输出端真实解码、合并声道和统计帧数，保持静音，不模拟 FreeRTOS 队列延迟、I²S 和实际电源。桌面预览在当前目录的 TF4-preferences 保存设置，与原版模拟器隔离。测试模式请放在独立可写目录，会生成 PNG 与 music-test.txt。测试脚本另生成一段 440 秒变码率信号，放在 sdcard 旁供 --test-music-seek 进行线性解码比对，不随便携包分发。

## 来源与授权

[微雪官方板卡仓库](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06/tree/3de8684cc3b27a8b6aa920157ecf399287528181/examples/arduino/examples/07_LVGL_SD_Test) 与项目自检的 SD_MMC 单线接法一致。实用依赖为项目锁定的微雪 BSP 2.0.1 的 bsp_sdcard_mount/unmount、GPIO 2/1/3（CLK/CMD/D0）、ESP-IDF 5.5.5 FatFs、MCPWatch 的 MIT audio_hw 及 esp_codec_dev 的 ES8311 驱动。I²S 的 MCLK/BCLK/LRCK/DOUT 为 16/41/45/40，功放使能为 46。

[dr_libs 固定快照](https://github.com/mackron/dr_libs/tree/dfbebc36e7a17a0f9511798c1bd77d96f0e74413) 采用 MIT-0 选项。vendor 中两个单头文件原样保留，包括 minimp3 来源说明，版本为开发快照。无外部音频样本。music_21.c 来自项目缓存的 NotoSansCJKsc-Medium.otf，用 lv_font_conv 以 21 px、2 bpp、无压缩无字距生成，保留 ui/Noto-OFL.txt。桌面包附 LVGL、MCPWatch、运动模块与字体授权。

封面解码使用项目现有 LVGL 9.5.0 中的 ChaN TJpgDec R0.03 与 Sean Barrett stb_image 2.30（MIT），保留原许可证。music/demo-cover.jpg 是为本次功能生成的原创测试图缩略版，模拟器将它嵌入本地合成信号，不随固件写入设备。
