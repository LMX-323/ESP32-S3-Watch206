# Watch206 计步算法：周期性验证版（待真机验收）

基线：`3bf28066b657bb7ec96ed2e25b497aaf6966ed37`。保持原来
AmoledOS 的 MIT 署名和峰值候选算法；不改变 QMI8658 的 25 Hz
采样、抬腕/放腕判定、NVS 日计步和 UI。

旧版只核对峰高和峰间距（0.33–1.5 s），四个连续候选即追记。
不规则拿物、喝水、摆手也可能形成这样的峰序列，之后的峰会直接计步。

新版在既有动态加速度模长的候选峰之上增加以下验证：

- 将动态信号按实际时间插值到 40 ms 网格，保留最近 120 点（约 4.8 秒）。
- 去除均值及线性漂移，计算归一化 Pearson 自相关，找 0.36–1.60 s
  的局部峰值，不把低频单次摆动的相关边界当作步频。
- 强证据：至少 5 个候选峰、连续两次相关性 ≥0.74、对应周期差 ≤120 ms。
- 弱证据：至少 10 个候选峰，最近 5 次中至少 3 次相关性 ≥0.42。
  确认后追记尚未入账的候选（最多 14 个、最近 10 秒），不会重复计数。
- 已确认行走时用更宽松的 0.25 维持阈值；连续两次不足就退出。
  峰间距超过 1.5 s 重置候选状态，传感器间断超过 160 ms 重置整个滤波器。
- 不启用陀螺仪或新定时器，不分配堆内存；周期性计算只在有效候选峰时运行。

这种门控有明确取舍：特别短的行走（例如 1–4 步）可能被忽略，
极不规则、慢速步态或固定手腕行走可能漏计；高度周期性非走路活动仍可能误计。
不能把一次零误计的回放当成通用准确率。应使用真机人工计数的办公室、
短走、慢走、快走、上下楼梯、手持物品等独立记录继续检验。

## 主机测试

Linux/macOS 或有 GCC/Clang 的环境：
```sh
cc -O2 -Wall -Wextra -Werror -Iidf/main/motion \
  tools/test_steps.c idf/main/motion/daily.c \
  idf/main/motion/aos_step_detect.c -lm -o /tmp/test_steps
/tmp/test_steps

cc -O2 -Wall -Wextra -Werror -Iidf/main/motion \
  tools/replay_steps.c idf/main/motion/daily.c \
  idf/main/motion/aos_step_detect.c -lm -o /tmp/replay_steps
/tmp/replay_steps < /path/to/private_b14.csv
```

Windows 也可继续使用 `tools/replay-steps.ps1 -Csv <文件>`。
输出 `daily_replay` 是固件算法由空状态重新回放的结果；
`debug_last` 是 CSV 中 B14 调试计数，不是新算法输出。支持 CRLF。
用户的原始办公记录不随公共仓库发布。

上游真实行走数据：[AmoledOS tools/steps](https://github.com/charliejgallo/ESP32S3_AmoledOS/tree/9b36d59ed21c77ba48e49d490ea91812afabe2aa/tools/steps)
（固定提交）。复用上游 bench.c 编译本项目同一 C 检测器，无需复制数据到本仓库：

```sh
cc -O2 -Iidf/main/motion /path/to/AmoledOS/tools/steps/bench.c \
  idf/main/motion/aos_step_detect.c -lm -o /tmp/stepbench
/tmp/stepbench /path/to/AmoledOS/tools/steps/*.csv
```

| 上游记录 | 人工步数 | 基线 | 周期性验证 |
| --- | ---: | ---: | ---: |
| quiet_pocket_desk | 0 | 0 | 0 |
| walk_pocket_100 | 100 | 105 | 102 |
| walk_wrist_100 | 100 | 98 | 94 |
| walk_wrist_approx100 | 约 100 | 110 | 103 |

上游记录用于比较和调参，不是独立留出验证集。上游腕表和采样方式与
Watch206 存在差异。主机合成测试覆盖 192 个步态段、抖动/10 Hz、
时间戳回绕、单次冲击、采样中断、抬腕事件、日计步跨日保存。真实设备
编译、烧录、电流及短步态准确率仍待检验。
