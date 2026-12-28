# Watch206 S4/S4.1 分级省电与硬件功耗验证

适用：微雪 ESP32-S3-Touch-AMOLED-2.06（410×502），B16-TF4-MQ1 → S3 → S4。与 Watchy 墨水屏项目无关。沿用原分区和 Wi-Fi/BLE/ANCS/MQTT/TF 音乐、通知、闹钟逻辑。云端编译、未烧录或测电流。

## 镜像
| 文件 | 用途 |
|---|---|
| Watch206-S3-QSPI40-R38-Safe.bin | 上一轮保守回退点 |
| Watch206-S4-QSPI40-R38-Saver.bin | 基础省电版，原厂40 MHz QSPI |
| Watch206-S4-QSPI80-R38-Saver.bin | 基础省电版，80 MHz QSPI |
| Watch206-S4.1-QSPI40-R38-Saver.bin | 首选：S4+MQTT Wi-Fi worker 事件驱动，40 MHz |
| Watch206-S4.1-QSPI80-R38-Saver.bin | S4.1+80 MHz，需检查电气质量 |
| Watch206-S4-QSPI40-R38-PanelSleepTest.bin | 单项实验：关屏30秒后 CO5300 SLPIN；唤醒 SLPOUT |
| Watch206-S4-QSPI40-R38-UnusedRailsTest.bin | 单项实验：仅关闭 PMIC 未连接输出 |
| Watch206-S4-DeepBench-TEST-ONLY.bin | 独立电流基准，非日用、无表盘和通知功能；串口显式指令后定时深睡 |

## 烧录限制
先确认 B16 兼容的启动器及分区，启动 app0（0x10000，容量0x480000），确认没有不兼容的签名/加密，备份旧应用和用户数据，最好整片备份。仅写选定应用镜像，禁止写0x0、全片擦除、更改分区/OTA/NVS。分区表文件只供核对。
示例：确认后执行 py -m esptool --chip esp32s3 --port COM3 --baud 460800 write-flash 0x10000 Watch206-S4.1-QSPI40-R38-Saver.bin
COM口以设备管理器为准。先验证40 MHz，有屏幕错行、触摸失灵、连接或提醒异常立即回退。80 MHz指显示QSPI，不是Flash烧录时钟。

## 策略
- 原省电开关不增加复杂菜单。开启后亮度上限45%，息屏最长15秒（含原常亮设置），不覆盖用户原亮度/超时，关闭即恢复。保留原AOD、抬腕、秒针禁用和秒表降刷新策略。原AOD默认关闭，表盘选择页AOD是预览。原充电状态API仅模拟器驱动，未新增真实充电检测或改变充电行为。
- 息屏偏好先保存，普通5秒检查、省电10秒检查；运动25 Hz采样不变，UI队列消费周期80ms亮屏/120ms普通息屏/250ms省电息屏。
- 两个无线实际关闭、无连接/调试任务且省电黑屏，无线状态检查200→500ms；其他状态200ms。不会自动关闭或打开无线。
- S4.1：MQTT Wi-Fi连接完成且省电黑屏时，500ms后台空轮询改为至多5秒通知等待。发送队列、连接/订阅/断开/错误仍主动唤醒，积压立即处理；连接/重试保持500ms。原240s keepalive、TLS、TTL、防重放不改。
- 原有效配置已启用DFS80–240 MHz、BLE modem sleep、tickless idle与自动light sleep。未强改蓝牙连接参数/Wi-Fi DTIM。保持80ms触摸补偿和25Hz运动采样，避免未经真机验证的触摸丢失或计步退化；后续考虑GPIO38轻睡唤醒与IMU FIFO。
- 音频、语音、计时和提醒唤醒锁保持；普通深睡不能保持无线连接。

## PanelSleepTest：独立面板实验
相对基础S4，仅开 WATCH206_PANEL_SLEEP。省电模式、完全黑屏30秒后，暂停LVGL刷新，短SPI指令等待旧DMA完成，DISPOFF(0x28)、SLPIN(0x10)、120ms等待；不切PMIC轨。唤醒取得屏幕锁、SLPOUT(0x11)、120ms、DISPON(0x29)、恢复亮度/重绘；发送失败尝试BSP reset/init/偏移回退，记录失败。真机睡眠/电流/唤醒仍待测。
PANELSTAT 串口诊断：dormant、pending、sleep_count、wake_count、errors。

## UnusedRailsTest：独立未连接电源轨实验
相对基础S4，仅开 WATCH206_UNUSED_RAILS；AXP2101 ID0x4A，同型号V1.0原理图中未连接的DCDC2–4、ALDO4、BLDO/CPU/DLDO；0x80 mask0x0E、0x90 mask0xF8、0x91 mask0x01读改写并回读。失败尝试恢复当前寄存器、不继续。DCDC1、ALDO1/2/3、RTC、充电、油量计不改。第三方测关NC输出节省0.43mA，非本固件实测。PMIC设置可能跨ESP32重启保留；比较时记下状态，不能把切刷等同于PMIC彻底复位。不要盲目切音频或面板供电（同板实验反而增耗约3mA/13mA并可能锁死I2C）。

## DeepBench：仅独立深睡仪表验证，勿作日用
黑屏、USB串口，启动时不启用Wi-Fi/BLE/日用UI、不读写用户NVS。默认等待命令，不自动睡。仅用于有功耗计的人测量底线：
1. 备份日用固件；确认app0后烧入DeepBench。黑屏正常。连接USB并打开115200串口，例如 py -m serial.tools.miniterm COM3 115200。
2. 发送 DEEPTEST 60（允许30–300秒）。收到 ARMED 后15秒内拔USB；仍有VBUS/无电池则取消。测试前将外置功耗计串联电池，禁止短接；无仪表不必刷此版。
3. 先关IMU采样、功放/振动输出；CO5300 DISPOFF/SLPIN/0x4F深待机，复位线保持高。30–300秒定时唤醒，并尝试GPIO10/PWR短按唤醒；定时保底。配置失败不进入并重启。长按PWR可能硬关机。
4. 醒来自动重启仍黑屏等待命令；USB重连查看wake reason。不要在测试计时期间烧录其他固件，先等唤醒解除hold，再刷S4.1应用恢复原全部功能。
5. 深睡的CPU与无线停止，离线期间不能正常计步/实时通知。此独立测试不等于日用深睡策略。

## 测试与诊断
- POWERPOLICY 返回 saver、requested、effective awake brightness、timeout sec、mode、asleep。有效亮度指亮屏上限，不是黑屏瞬时亮度。
- PERF/MEM/POWERSTAT沿用S3。可通过115200串口读取诊断结果。
- USB可能妨碍light sleep，需断USB、外置电流计量真实电流。串口只验证状态/累计事件，不能证明续航。
- 固定亮度和使用方式，分别测S3、S4.1省电开关前后：亮屏、离线黑屏、BLE通知、Wi-Fi MQTT、音乐、闹钟及反复触摸唤醒，单状态至少30分钟。两种独立实验单独比对。错误立即回退。
- 真实长离线模式需先做硬件GPIO21运动唤醒、RTC/PWR唤醒、闹钟截止时间、步数恢复的验收，再引入自动深睡。触摸GPIO38不能唤醒深睡。在线优先BLE modem sleep + 自动light sleep、用户按需启Wi-Fi。不能宣称已实测2–3天日用或4–5天离线。

## 参考
同板第三方PPK2：亮屏约48.5mA，深睡2.7–3.2mA，未用轨关闭加面板深待机后1.9–2.4mA；400mAh纯深睡约7–9天理论值，而非本固件结果。
https://github.com/chipguyhere/ESP32-S3-Touch-AMOLED-2.06_power/blob/main/README.md
https://github.com/chipguyhere/ESP32-S3-Touch-AMOLED-2.06_power/blob/main/README-engineering.md
https://github.com/chipguyhere/ESP32-S3-Touch-AMOLED-2.06_display/blob/main/README-engineering.md
https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06
https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/system/sleep_modes.html
仅参考技术机制，保留原项目许可证，未复制上述项目完整代码。
