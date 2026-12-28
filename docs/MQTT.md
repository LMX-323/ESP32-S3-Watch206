# Watch206 数据同步 · MQ1 UI2

## 日常使用

1. **应用 → Codex**。首页保留原有深蓝任务卡和剩余额度条。实机版显示 PC 所选会话的状态和额度。缺少或过期数据显示「暂无数据」和「--」。离线演示版仍能切换三个模拟任务。表盘组件与功能卡片继续使用同一份状态。
2. **有消息待回复**。点开查看问题，选择按钮或用键盘输入，勾选后提交。文字回复最多 48 个 UTF-8 字节，屏幕键盘主要支持英文和数字。按「拒绝回答」向 PC 返回拒绝，左缘右滑只返回上一级。通知需点「已读」。表盘的「Codex 有新消息」也能直接打开问题。隐私锁、勿扰、息屏和闹钟会抑制快捷提示，消息不会强行唤醒屏幕。
3. **设置 → 数据同步**。也可从 Codex 底部进入。勾选「通过 iPhone 中转」「Wi-Fi 直连」或「关闭同步」。开机默认关闭。选中 iPhone 时可开启蓝牙，仍保留原配对和通知逻辑。此页不自动关闭 Wi-Fi。手表还没联网时，选择 Wi-Fi 会进入配网页，连接后返回再选直连。交付固件未配置服务器，Wi-Fi 直连需私有重编。
4. **让手机重新搜索手表**。先在手机 Bridge 应用打开扫描。若系统已连接，手表会提示暂时断开蓝牙通知，点「断开并重新搜索」才开启 60 秒窗口，不删除绑定。蓝牙配对及通知授权仍在原「设置 → 蓝牙」。
5. **连接详情**。在数据同步页底部查看接收、提交发送、丢弃、单次蓝牙通知上限和 MTU。已连接 iPhone 仅表示已建立安全连接并有通知订阅，不能确认 broker 在线。已提交发送也不等于 PC 已接收，需核对同一消息 ID。所有计数从本次开机开始。

手工配置三个精确下行和对应上行主题。只使用校验证书、认证并启用设备 ACL 的私有 broker。先使用合成数据验证手机应用原样转发。手表不会下发 CONFIG、账号、密码、MAC 或 ANCS 正文。

|路径|手表或手机订阅|手表或手机发布|
|---|---|---|
|MBB 桥接|watch206/v1/demo01/down/weather、watch206/v1/demo01/down/codex、watch206/v1/demo01/down/message|watch206/v1/demo01/up/reply|
|ESP-MQTT 直连|同上|watch206/v1/demo01/up/ack 和 watch206/v1/demo01/up/reply|

[手表协议](CONTRACT.md)与 [PC 契约快照](PC-v1.md)一致。PC 端程序另行提供。不要用 mbb/bluetooth/command 或通配订阅替代本表。BLE 无主题，空快照不路由，依赖 TTL。唤醒、掉线或跨通道后不补发旧问答。

## 扫描不到手表的定位

[App Store 1.2.0](https://apps.apple.com/cn/app/mqtt-ble-bridge/id6754366224) 与[开发者支持页](http://wildq.com/mbb/)指向的 [ESP32 示例](https://github.com/tavdog/esp32_ble_mbb/blob/60e82b8bf1fd07fd12d83315cc2341d13c0c21f6/esp32_ble_mbb.ino)是接口依据。支持页 HTTPS 测试返回托管站错误，HTTP 页仅用于找到 GitHub 链接。未执行下载内容。示例未给出可直接移植代码的许可，本实现独立使用 NimBLE。服务为 6E400001-B5A3-F393-E0A9-E50E24DCCA9E，手机写 6E400002，手机订阅 6E400003，后两者沿用相同后缀。样例没有普通 READ，也没有规定通用分帧，GETCONFIG 在本实现中只确认写入，不返回配置。App 真实过滤条件、主题前缀、QoS、加密选项及转发格式仍需实测。

- 原 B16 连接数上限为 1，连上后 phone_poll 返回 BLE_LINK，已停止发可连接广播。原广播包含 ANCS solicitation、电量服务和扫描响应中的名称，没有 NUS 服务。iOS 系统连接与特定 App 的服务发现、订阅是分开的。Apple 提供[查询已连接外设](https://developer.apple.com/documentation/corebluetooth/cbcentralmanager/retrieveconnectedperipherals%28withservices%3A%29)，尚未证实 Bridge 使用。已连 ANCS 不足以判断 App 能在扫描列表中看见设备。
- 新 GATT 服务在 NimBLE 启动前注册，ANCS 客户端和 NUS 服务端共用同一连接与同一宿主任务。仍用原安全配对，校验当前连接句柄、加密、认证、绑定和 16 字节密钥。拒绝自动替换已绑定手机。单个受信手机并不能限制手机上的具体 App。未选择 BLE 模式时拒绝 NUS 数据写入。未配对的附近设备仍可观察到广播。
- 选择 BLE 或主动重新广播后的 60 秒，广播放 NUS，扫描响应放全名，间隔约 100–120 ms。窗口后未连接时降至约 200–250 ms，主广播 3+18+10 字节放标志、NUS 和短名 Watch206，扫描响应恢复 ANCS solicitation。关闭 MQTT 恢复 B16 广播。已连接时无第二路广播。自动回连可能抢在 App 前面，重新广播不能保证 iOS 选择哪个客户端。
- 先查 iPhone 蓝牙权限、局域网权限、应用前台与 UUID。若有老绑定缓存，可先在同一手机用 GATT 浏览器确认 0001/2/3、写和通知属性，退出浏览器后再重新发现。禁止降级为无认证写入。只有用户决定清除旧信任关系时才在两端解除并重新配对。
- 发一条当前时间的天气探针，从 接收数、温度和丢弃数 判断是否原样到达。再测短文本问答。若 接收数不变，区分未订阅、MTU、时钟或 App 自加封装。若 已提交发送数增加仍无 PC 回复，查手机 broker、上行主题及 ACL。不要记录真实内容。无 App 抓包证据时不推测其它协议。

## 两条路径和权限

两条路径互斥，不因蓝牙断开自动开 Wi-Fi。NUS 接收连续有序片段，3 秒内最多 512 字节。整包必须是紧凑单行 JSON，结束花括号后不附加换行。流不支持交织或单次写入多个对象。上行一个通知，不能超过 MTU−3。小 MTU 时拒发并计 DROP。直连用 ESP-MQTT 的 total_data_len 和 current_data_offset 重组。RTC 无效、过期、未来超过 5 秒、字段多余、重复键、整数越界、无效 UTF-8、保留交互包或未知操作一律拒绝。严格按主题限制，BLE 只能按字段区分，无法获知 retain。每类快照按时间递增，16 个有效交互 ID 的去重表满时拒绝新交互。去重状态仅在 RAM，重启后不可替代发布者 ACL。每次只承载一个问题，文本回复最多 48 UTF-8 字节。

仅允许 notify、ask_text 和 ask_choice。没有 MQTT 到命令行、审批、MCP 执行、配对或 ANCS 操作的映射。传输端和 broker 能读到明文业务内容，v1 无端到端签名。不能把普通问答当授权。另有仅限开发测试的本表息屏请求 watch_sleep，参数必须为空对象。交付镜像及 PC 契约均禁用。仅在另行授权的私有编译中定义 MQ_ALLOW_SLEEP=1，收到后还需用户打开请求并连续两次确认才会息屏。该扩展不给 PC 发送执行成功回执，不对接 PC v1。

Wi-Fi 路径只复用用户手动开启且已获 IP 的独立 STA。B14 热点或 MCP 配对网络不启动直连。使用 [ESP-IDF 5.5.5 ESP-MQTT](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/protocols/mqtt.html)，此版自带 mqtt 组件。[新版指南](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/protocols/mqtt.html)中拆分组件的流程适用于 6.0 起。TLS 验证链及名称，MQTT 3.1.1、clean session、QoS 1、240 秒保活、重订阅，三条 SUBACK 齐备才在线。失败延迟 2 至 64 秒，客户端创建失败等 30 秒。无用户配置时显示 「未配置服务器」，不连接。

私有直连构建需在隔离副本新建 idf/main/mq/private_profile.h，定义字符串宏 MQ_HOST（证书匹配的主机名，不含协议）、MQ_USERNAME、MQ_PASSWORD，按需定义整数 MQ_PORT（默认 8883）、MQ_DEVICE 和 MQ_CA_PEM（私有根 CA 的 PEM 字符串）。缺省使用 ESP 证书包。使用专用低权限账号，配置头、含配置的镜像、ELF、构建缓存均按敏感材料保管。凭据会编入私有固件，未提供安全存储或安全下发，不要把私有构建加入交付包。每次变更配置头都要通过 idf-build.ps1 重新配置。

[小智固定版本](https://github.com/78/xiaozhi-esp32/tree/1fd830add132c9778658314689f59aef453a0b4e)含[微雪 S3 2.06 适配](https://github.com/78/xiaozhi-esp32/tree/1fd830add132c9778658314689f59aef453a0b4e/main/boards/waveshare/esp32-s3-touch-amoled-2.06)。从 main/protocols/mqtt_protocol.cc 采用保活、延迟重连与任务存活检查的做法，从 main/boards/common/power_save_timer.cc 采用状态门控和跳过积压唤醒的思路。改写为 C，使用 B16 单调时钟、任务通知和连接代次，不替换板级初始化、PMIC、音频、语音、运动、唤醒和自动浅睡。BLE 路径沿用原轮询，不加心跳、联网任务或常驻亮屏锁。MIT 许可及其他相关声明见 licenses。
