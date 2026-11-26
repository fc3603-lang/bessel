# 2026-11-13 调制类效果（颤音、移相、镶边）

## 范围

在 Modulation 分类下新增三个模块类型，与原有 Chorus 并列。基于提交 `fcbfdfc` 之后的工作树（含并联路由、撤销重做、过载模型）。无人值守开发期间完成，本人尚未试用。

| 类型 | 名称 | 做法 | 参数 |
| --- | --- | --- | --- |
| `modulation.tremolo` | Tremolo | 正弦调幅，电平在 1 与 1−depth 之间摆动，两声道同相 | rate 0.5–20 Hz（默认 5）、depth 0–1（0.6） |
| `modulation.phaser` | Phaser | 四级一阶全通（双线性、预畸变转角），与干声等量相加；转角在 centre 上下各 depth×1.5 个八度按正弦扫动；系数每 16 帧更新并插值 | rate 0.05–10 Hz（0.5）、depth 0–1（0.7）、centre 200–2000 Hz（600）、feedback 0–0.9（0.3） |
| `modulation.flanger` | Flanger | 0.5–5 ms 短延迟（线性插值）加反馈，与干声等量相加；扫动把延迟在 manual÷(1＋depth) 与 manual×(1＋depth) 之间变化 | rate 0.05–5 Hz（0.3）、depth 0–1（0.7）、delay 0.5–5 ms（2）、feedback −0.9–0.9（0.5） |

参数只在 `effectParameters()` 定义；都继承共用旁路基类；缓冲在准备时分配。

## 测试（参考值由上表的定义推导）

- `effects_tremolo_swings_the_level_between_one_and_one_minus_depth`（44.1／48 kHz）：恒定输入下输出最小 0.4、最大 1、均值 0.7；5 Hz 分量幅度 0.3，10 Hz 分量低于 0.001（纯正弦）；两声道逐样本相同；depth 0 时逐样本等于输入。
- `effects_phaser_notches_follow_the_corner_and_feedback_adds_a_peak`：静止时两个陷波在转角的 tan(π/8) 与 tan(3π/8) 倍（按预畸变关系计算），深于 35 dB；转角处 0 dB；40 Hz 处 −0.31 dB；feedback 0.7 时转角处 ＋6.7 dB、原陷波处变为 −13.7 dB；扫动时停在静止陷波上的单音电平起伏超过 12 dB。
- `effects_flanger_comb_follows_the_delay_and_feedback`：2 ms 时 250／750 Hz 陷波深于 40 dB、500 Hz 为 0 dB；feedback 0.5 时峰 ＋3.52 dB、谷 −15.56 dB；feedback −0.5 时分别为 −1.58 与 −6.02 dB；1 ms 时首个陷波移到 500 Hz；满深度扫动时电平起伏超过 12 dB 且输出有界。
- 目录一致性与无分配测试自动覆盖新类型。

写测试时发现自己的一个错误预期：以为移相器加反馈后陷波仍然很深。按这个结构的传递函数，反馈会把陷波变浅并在陷波之间抬起谐振峰；实现没错，测试和注释已改成正确的说法。

## 已知限制与未验证

- 没有听音，没有在 Logic 中加载。
- 移相与镶边的干湿比固定为各一半，没有 mix 参数；没有立体声相位差（两声道同相扫动）。
- 镶边用线性插值读延迟线，高频在分数延迟处有轻微衰减；扫动没有按速度做对数补偿之外的任何修正。
- 移相器转角每 16 帧更新一次，极快速率下会有轻微阶梯感（未测量）。
- 颤音只有正弦波形，没有方波／三角波，也没有与速度同步。
- 改变镶边的 delay 参数用 64 帧斜坡，快速大幅改动会有音高滑动（延迟线的固有行为）。
