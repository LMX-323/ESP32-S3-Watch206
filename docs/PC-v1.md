# Watch206 MQTT v1 · PC 与手表共享契约

PC 维护此文件，手表端只读。首轮最小交集为 weather、codex 和 ack，消息交互按能力启用。默认测试设备 demo01。基线 MQTT 3.1.1，clean session，QoS 1，UTF-8 JSON 单对象，无 BOM，最多 512 字节。主题前缀 `watch206/v1/<device>/`，device 为 1–24 位小写 ASCII 字母、数字或短横线，不使用 MAC 或姓名。例子中的 Unix UTC 秒须换为当前时间。

|主题后缀|发布方|retain|完整示例|
|---|---|---|---|
|down/weather|PC|1|{"v":1,"id":"w1","ts":1800000000,"ttl":3600,"celsius":-2,"sky":2}|
|down/codex|PC|1|{"v":1,"id":"c1","ts":1800000000,"ttl":120,"state":"running","remainingPct":null}|
|down/message|PC|0|{"v":1,"id":"m1","ts":1800000000,"ttl":45,"name":"ask_choice","arguments":{"message":"继续阅读？","buttons":["是","否"],"timeout_seconds":45}}|
|up/ack|手表|0|{"v":1,"id":"w1","ts":1800000001,"ttl":60,"status":"ok"}|
|up/reply|手表|0|{"v":1,"id":"m1","ts":1800000002,"ttl":60,"status":"answered","index":0,"button":"是"}|

- v 固定整数 1。id 为 1–32 位 ASCII 字母、数字、下划线或短横线，PC 每次新请求生成随机唯一值，回复沿用。ts 为发行秒，ttl 为正整数秒，各主题上限依次 3600、120、60、60、60。未校时、未来超过 5 秒、now >= ts+ttl、未知字段、重复键、类型不符或过大则丢弃。空 retained payload 表示清除快照。每类快照按 ts 严格递增，重复不刷新寿命，过期回到未知。sky 取 1 晴 2 云雾 3 降水，celsius 整数 -90..60。state 取 idle/running/waiting/done/failed/unknown，remainingPct 为 null 或整数 0..100，仅发布一个已选会话的脱敏状态。
- ack 用 ok/busy/rejected，表示应用接收结果。消息 name 仅 notify/ask_choice/ask_text，arguments 沿用 mcpwatch/bridge.py 的 validate，仍受整包限制。notify 的回复 status 为 shown，问答用 answered 加 index（从 0 起）和 button 或 text。失败用 timeout/busy/rejected。只匹配未过期的原请求，每台表同时一个交互，设备按 id 去重，PC 仅接收一次。不传审批、命令、语音或任何凭据。控制功能默认拒绝。
- PC 只写 down 三个精确主题、只读 up 两个，设备反向。BLE 网关替代表端 MQTT 客户端，避免双收。测试限回环，LAN 需 TLS 验证服务端和每设备独立认证。重连重新订阅，不补发旧交互。

### 与表端对齐的 v1 细节

- 发包使用紧凑单行 JSON，首尾为花括号，不带换行或额外空格。时钟和 ts 不早于 1704067200。PC 发 12 字符随机 id。notify 的 ttl 必须等于 seconds（2–60，缺省 5），ask_choice 和 ask_text 的 ttl 必须等于 timeout_seconds（5–50，缺省 45）。正文只用单行可打印字符，按钮 1–4 个且互异，每个最多 7 字符、24 UTF-8 字节。回复 text 最多 48 UTF-8 字节，BLE 单次通知还要满足整包 ≤ ATT_MTU−3。交互实例如下。

~~~json
{"v":1,"id":"n1","ts":1800000000,"ttl":10,"name":"notify","arguments":{"message":"演示","seconds":10,"quiet":true}}
{"v":1,"id":"n1","ts":1800000001,"ttl":60,"status":"shown"}
{"v":1,"id":"t1","ts":1800000000,"ttl":45,"name":"ask_text","arguments":{"message":"备注","timeout_seconds":45}}
{"v":1,"id":"t1","ts":1800000002,"ttl":60,"status":"answered","text":"已阅"}
~~~

- 直连仅快照用 up/ack。交互终态只走 up/reply。MBB 模式手工订阅三个下行，仅向 up/reply 发布，快照无回执。无回包到原请求截止时间，PC 本地结束等待，任何迟到响应丢弃。空快照清除仅在能传递主题的链路有效，BLE 无主题时依赖过期。详见[表端对接说明](../../mq206/CONTRACT.md)与[最小 ACL](demo.acl)。
