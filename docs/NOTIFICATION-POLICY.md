# 通知提醒设置
设置 → 通知设置（iPhone 固件）。点击某一类应用可循环切换：
- 主动提醒：新通知入库、亮屏、振动；当前其他页面可弹横幅。
- 静默接收：入库、未读、主表盘可见；不唤醒、不振动、不弹横幅。
- 不接收：仅忽略手表端消息；不会删除或修改手机消息。

默认仅微信主动提醒；QQ、ChatGPT、电话及其他应用静默接收。
使用 ANCS 的 bundle identifier，不以标题/正文内容归类。
电话包括 ANCS 电话类别（微信自身通知按微信归类）。
ANCS Silent 消息即使配置主动提醒也不唤醒，仍作为新的未读记录；
PreExisting 历史通知静默同步，不作为新的未读事件。DND、通知隐私锁
和正在进行的闹钟保持更高优先级。闹钟和计时器仍独立工作。
通知中心仍采用既有八条容量及会话生命周期；关闭蓝牙后会清理手机通知。
新设置保存在独立版本化 NVS 槽，不覆盖旧设置。
纯 C 测试：`cc -Iui tools/test_notification_policy.c -o /tmp/test-notification && /tmp/test-notification`。
UI 测试可用 `tools/quick-ui.ps1` 同样的编译参数，将 `tools/test_quick_ui.c`
替换为 `tools/test_notification_ui.c`。真机蓝牙、通知权限和显示需刷机验证。

模拟器连接 iPhone 模拟会话后，按 `E` 注入微信通知，按 `N` 注入普通消息。
