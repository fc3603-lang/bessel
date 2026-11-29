# 预置型号：哇音、压缩、颤音、门限、立体声增强、多抽头、矩阵、密集多抽头、移调（2026-11-29）

目录 07 里这九个模块的条目，或被目录直接称为预置类型（密集多抽头），或主要靠设置区分（同一结构的不同起点）。按“型号即类型”做成型号，但**不另加算法**：每个型号就是该模块现有结构从该条目的设置起步。共 154 项。只做了离线测试，没有听音。

## 改动

- **通用机制**：`PresetModel`（`include/bessel/modules/effect_models.hpp`）= 基础类型 + 与基础默认值不同的设置；`PresetFamily` 给出基础类型的带编号标题、浏览器标题、添加菜单名与分组。注册时（`add<T>`）为每个基础类型自动登记其预置型号：用同一个类，构造后按设置逐项 `setParameter` 再 `reset`（不渐变）；参数定义 = 基础参数，默认值换成这些设置；选项名沿用基础类型。
- **各族**（编号 = 目录行序；原类型编号排在目录之后）：

| 模块 | 型号 ID | 数量 | 原类型 |
|---|---|---|---|
| 哇音 Wah | `filter.wah.m001`… | 9 | 010 Wah |
| 压缩 Compressor | `dynamics.compressor.m001`… | 19 | 020 Compressor |
| 颤音与自动声像 | `modulation.tremolo.m001`… | 7 | 008 Tremolo |
| 门限与扩展 | `dynamics.gate.m001`… | 4 | 005 Noise Gate |
| 立体声增强 | `stereo.enhancer.m001`… | 3 | 004 Stereo Enhancer |
| 多抽头延迟 | `delay.multitap.m001`… | 39 | 040 Multitap Delay |
| 矩阵延迟 | `delay.matrix.m001`… | 45 | 046 Matrix Delay |
| 密集多抽头 | `delay.dense.m001`… | 22 | 023 Dense Multitap |
| 移调 Pitch | `pitch.shifter.m001`… | 6（共 16） | 017 Pitch |

- **设置来源**：哇音（脚跟／脚尖频率、Q）、压缩（门限、比率、启动、释放、补偿）、颤音（模式、速率、波形、深度、相位）、门限、增强按类型名逐项给定；多抽头、矩阵、密集按名称关键词（Long／Short、Chorus、Diffusor、Comb、Tape、Pan、Shimmer、Detune、Shift、Oct、Verb、Swell、16ths、Golden…）定模板，再按名称散列取各自的时间与比例。同族设置两两不同。
- **移调**：现有移调是单声部（Fixed／Detune／Harmony），只做了它能做的 6 个（Dual Detune、Dual Chromatic、Dual Diatonic、Octave Divider、Custom Shifter、Virtual Capo；“Dual” 只有一个移调声部加原声）；四声部、带延迟、Whammy 踏板扫频、Crystal Echoes、Arpeggiator 共 10 个需要新算法，未做，编号空出。
- **近似与限制**（现有结构做不到的，只按设置近似，**名称暗示的特性并不完整**）：Bias／Harmonic／Optical／Neon 颤音只是波形、速率、深度、相位不同；VCA／光电／FET／电子管压缩只是时间常数与比率不同；矩阵的 Reverse 类没有倒放；多抽头没有带通滤波（Band 类只有电平错落）。
- **命名**：按箱头规则改名（品牌谐音、型号名缩写），一个过长的名称按 23 字符上限缩短；对照见私人目录 `product info/15-效果型号对照表.md`。
- **编辑器**：九族都走型号浏览器；添加菜单按型号目录分项（如 “Delay / Multitap”“Dynamics / Compressor”）。
- **对照表**：`product info/15-效果型号对照表.md` 的九节，列出每个型号的设置。

## 验证

| 检查 | 结果 |
|---|---|
| `preset_models_take_their_settings` | 154 项、9 族；编号递增；在类型列表里原类型排在其型号之前，原类型编号为目录数 + 1（移调跳过做不出的条目）；每项设置都是参数默认值、在范围内、基础结构全部接受（`setParameter` 返回 true）；选项名与基础一致；同族设置两两不同、且每个都至少有一项不同于基础类型默认值；220 Hz 信号输出有限 |
| 目录一致检查 | 全部类型（参数定义合法） |
| 编辑器目录测试 | 每族型号排在原类型之后 |

## 未做与待本人验证

- 听音；上面“近似与限制”所列特性。
- 这些型号没有各自的音频回归测试（它们与基础类型同一个类，基础类型的测试覆盖结构本身）。
