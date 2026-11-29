# 延迟型号：目录 28 项（2026-11-29）

目录 07 的延迟 Delay 共 29 个类型，按同一模式做了 28 个。只做了离线测试，没有听音。

## 改动

- **型号即类型**：`delay.m001`…`delay.m029`（编号 = 目录中延迟行的顺序），类别 Delay。目录的 Reverse Delay（017）需要倒放算法，现有结构做不出，没有做，编号空出。原有 `delay.digital` 编号 030（标题 “030 Digital Delay”），仍是新建 Delay 的默认型号；它的类没有改动。
- **结构**：新的 `VoicedDelay`（`src/modules/effects/effects.cpp`），控件与 `delay.digital` 相同（Mode、Time、Division、Feedback、High cut、Mix，含节拍同步），按 `DelayModel` 行配音：第二声道时间比例（立体声错位）、乒乓（输入进左声道，重复左右交叉）、第二抽头（双磁头、Dual）、重复路径的高通、饱和（模拟、磁带）、位深（Lo-Fi、Vintage Digital）、时间摆动（模拟调制、磁带抖动、2290 式调制）、湿声扩散（两个全通，Ambient、Diffused、Zephyr）、扫频低通（Sweep）、颤音／声像（Stereo Trem、Pan）、闪避（Ducking：演奏时湿声退后）。时间变化交叉淡化。设计目标，**不是对任何实物的仿真**。
- **命名**：目录展示名照用，其中四个按箱头规则改名（品牌谐音、型号缩写、型号数字保留），对照见私人目录 `product info/15-效果型号对照表.md`。
- **编辑器**：Delay 也走型号浏览器（“Delay model”，分组 Digital、Analog、Tape、Stereo、Modulated、Ambient、Special）。宿主参数名随标题带编号（如 “030 Digital Delay Division”）。
- **对照表**：`product info/15-效果型号对照表.md` 的“延迟”一节。

## 验证

| 检查 | 结果 |
|---|---|
| `delay_models_catalogue_is_complete_and_repeats_on_time` | 28 项、编号（跳过 017）、名称唯一、初值、Division 选项、排在 `delay.digital` 之后；每个型号脉冲（反馈 0、Mix 100）首次返回在其时间（第二抽头更早时取第二抽头），误差在摆动量 + 3 ms 内，之前没有输出，结果有限 |
| 无分配检查 | 28 个型号全部（双声道） |
| 编辑器目录测试 | 型号排在 `delay.digital` 之后，标题带编号 |

## 未做与待本人验证

- 听音；立体声（乒乓、错位、声像）只在双声道无分配检查里跑过，没有对左右声道的专门测试。
- Reverse Delay（需要倒放缓冲算法）。
