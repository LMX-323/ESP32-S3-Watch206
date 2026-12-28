# Watch206 手表 MQTT v1 对接
以 [PC 契约快照](PC-v1.md) 为共同基线。设备示例 demo01。UTC 秒以有效 RTC 为准。只在手表设置页手动开启其中一条通道。默认关闭，重启不恢复。

* 直连严格使用 watch206/v1/demo01/down/{weather,codex,message} 三个精确主题和 up/{ack,reply}，MQTT 3.1.1 TLS，QoS 1。保留消息仅限快照。设备只允许下行 notify、ask_text、ask_choice 及两类快照。不支持指令执行或审批。
* MBB 手工配置相同三个订阅，发布到单主题 watch206/v1/demo01/up/reply。开发者样例只有一个 topicPub，故桥接优先保证人机交互回复，快照可单向接收，**桥接不发 ack**。不配置额外通配符、命令主题、CONFIG 凭据。MBB 传入无主题的原始 JSON 时用严格的互斥字段区分消息类型。若 App 加了主题前缀、编码或行封装，必须先记录无敏感数据的探针并验证适配。不能从 BLE 确认源主题、retain、Broker 在线或投递。
* NUS Service 6E400001-B5A3-F393-E0A9-E50E24DCCA9E，手机写 0002，订阅 0003。下行 UTF-8 单个 JSON ≤512 B，连续有序写，包间不交织。上行单条原始 JSON ≤min(512,ATT_MTU−3)，超出拒发，不假定 MBB 能拼接多个通知。建议短 ID ≤12 B，MTU ≥185，测试使用简短问答。设备不向外泄露 ANCS、配对码或密钥。
* 依据 [Bridge 示例](https://github.com/tavdog/esp32_ble_mbb/blob/60e82b8bf1fd07fd12d83315cc2341d13c0c21f6/esp32_ble_mbb.ino)，其 esp32_mbb/<mac>/fromDevice、toDevice 为自动配置示例，截图 mbb/bluetooth/command 仅代表当时设置。上述 watch206 主题是双方约定。实际 iOS 版本的 payload 转发、MTU、后台和 TLS 仍需验证。
