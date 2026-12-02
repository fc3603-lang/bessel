# 2026-12-02 第 3 阶段切片 3C：重点效果的电路核与型号专属面板

基线：`2364d4c`（3B 已提交）。本切片未提交，等本人确认。

**Schema**：沿用 10（本人同意 3B／3C 共用）。变化加进同一个 9→10 步骤。现在这个代价涉及三个提交：用 `f3b7c80` 或 `2364d4c` 构建保存、含这些型号的工程不会再被迁移（它已标为 10）。这两个构建都没有安装过，也没有 schema 10 的冻结样本含这些型号。

所有核与面板都是电路结构和声音设计目标，不是对任何实物的仿真，也没有与实物对比。

## 一、做法

- **压缩（10 款）与颤音（7 款）**：原来只是基础模块的设置（预设型号），只有默认值不同。现在由新文件 `src/modules/effects/effect_topologies.cpp`（`include/bessel/modules/effect_topologies.hpp`，`CMakeLists.txt` 已注册）里的核处理，各有自己的面板。基础 `dynamics.compressor`、`modulation.tremolo` 的类不变。
- **移相、延迟、混响**：目录型号原来就有各自的类（`VoicedPhaser`、`VoicedDelay`，以及与 `reverb.room` 共用的 `Reverb`）。只对提示词点名的型号加面板或控制，按型号判断分支，所以在 `effects.cpp` 里加了少量新 DSP：
  - 延迟的 Flutter 与 Saturation 平滑；
  - 弹簧的 Dwell／Tone；
  - vibe 的 Mode 与 Volume。
- **其余型号**：保持原样（见第二节表中“不变”的行）。

## 二、55 款型号

| 模块 | 型号（类型 ID） | 变化 | 面板（ID） | 默认声音 |
| --- | --- | --- | --- | --- |
| 压缩 | 01 Modern VCA Studio（m001）、02 VCA Bus Glue（m006）、03 Fast Compander（m008） | VCA 核：前馈，10 ms RMS 检波，软拐点，干净 | threshold, ratio, attack, release, makeup, knee | 变（核） |
| 压缩 | 精选表 04 号 FET 型号（m014） | FET 核：Input 推入固定 −10 dBFS 阈值；Attack 0.8 ms–20 µs、Release 1.1 s–50 ms（1–7，顺时针更快）；长时间压缩后释放变慢；轻微奇次谐波 | input, output, fet_attack, fet_release, fet_ratio（4／8／12／20:1） | 变 |
| 压缩 | 05 Opto LA-2B Studio（m016） | 光电核：10 ms 起，两段释放：一半约 60 ms，一半 0.5–4.5 s，越常被点亮尾巴越长 | peak_reduction, gain | 变 |
| 压缩 | 06 Altk 437 Tube（m017） | 变跨导核：24 dB 宽的软拐点，比率随电平升到 8:1 | input, output, attack, release | 变 |
| 压缩 | 07 MKR Dyno Cmp Vint（m009） | 单块核：固定快速峰值检波、高比率，起音先冲过再压住 | sensitivity, output | 变 |
| 压缩 | 08 JFET Pedal Comp（m015） | 单块核 | sustain, attack, level | 变 |
| 压缩 | 09 DnArm Orng Sqz（m019） | 单块核，带一点 JFET 软饱和 | level | 变 |
| 压缩 | 10 Analog Sustainer（m005） | 单块核，长释放 | sustain, level | 变 |
| 颤音 | 01 Classic（m001） | 正弦 | rate, depth | 变 |
| 颤音 | 02 Bias（m002） | 摆动形状压扁；弹得越重越深 | rate, depth | 变 |
| 颤音 | 03 Harmonic（m003） | 800 Hz 12 dB/oct 低通与它剩下的部分，高低频反相摆动；静止时两段相加正好等于输入 | rate, depth | 变 |
| 颤音 | 04 Stereo Auto-Panner（m004） | 声像；波形可切换（切换时在相邻波形间插值） | rate, depth, waveform | 立体声变；单声道直通（与原来相同） |
| 颤音 | 05／06 Optical Trem 1／2（m005／m006） | 灯（三角／方波）照光敏电阻：快起、慢落（4／40 ms，8／90 ms） | rate, depth | 变 |
| 颤音 | 07 Neon Chop（m007） | 方波，边沿 1 ms | rate, depth | 变 |
| 移相 | 03 MKR Scrpt Phs 46（m003）、04 MKR Scrpt Phs 91（m004） | 单旋钮面板，其余是型号原来的设置 | speed；Expert：ex_mix | 逐位不变 |
| 移相 | 07 Shn Uni-Plse Clsc（m006）、08 Shn Uni-Plse Mod（m017） | vibe 面板：Chorus 带干声，Vibrato 只有湿声 | speed, intensity, mode, volume | 逐位不变（默认 Chorus） |
| 移相 | 01、02、05、06、09（m001、m002、m005、m007、m008） | 不变（05 Blok Phs 91 提示词没有点名，保留完整面板） | 原样 | 不变 |
| 延迟 | 07 Stereo Tape（m008）、08 Dual Head Tape（m011） | 加 Wow/Flutter（50 % 是原来的 wow，另加 7.3 Hz 的 flutter）与 Saturation（等于原来的 drive） | 原有 6 个＋wow_flutter, saturation | 变（新的 flutter） |
| 延迟 | 04 Stereo BBD（m006）、05 MKR Crbn Analog（m027）、10 TCE 2291 Mod Echo（m021）、11 EHK Mmry Mn Dlx（m025） | 加调制的速率与深度（默认是原来的固定值；直通干声不变；延迟线留足 5 ms 深度的余量） | 原有 6 个＋mod_rate, mod_depth | 逐位不变 |
| 延迟 | 12 Ducking Delay（m019） | 加阈值（−20 dB 即原来的）与压低量 | 原有 6 个＋threshold, ducking | 逐位不变 |
| 延迟 | 01、02、03、06、09、13、14 | 不变 | 原样 | 不变 |
| 混响 | 11 Dlxe Spring（m071）、12 Tube Spring（m077） | Dwell：推入弹簧的驱动（−12 到 +18 dB，软限幅）；Tone：弹簧的顶部 1.5–9 kHz；没有 Early 控制（早期反射保持型号原来的 −20 dB） | dwell, tone, decay, mix；Expert：ex_predelay, ex_damping, ex_low_cut | 变 |
| 混响 | 09 Small Plate（m046）、10 Gold Plate（m042） | 去掉 Early（早期反射是型号原来的电平） | predelay, decay, damping, low_cut, mix | 逐位不变 |
| 混响 | 01–08、13–15 | 不变（Hall／Cloud 等已足够分明，提示词要求保持） | 原样 | 不变 |

**单块压缩的选择**：提示词只给了两种单块的面板。JFET Pedal 与 Analog Sustainer 用 Sustain（＋Attack）＋Level。

**FET 的控制**：Attack、Release 是 1–7 的旋钮、Ratio 是档位，与 VCA 的毫秒、连续比率含义不同，所以用自己的 ID（`fet_attack` 等），显示名仍是 Attack／Release／Ratio。

## 三、默认电平

压缩的输出默认值按“与 schema 9 的同一型号一样响”来定：同一型号的旧设置放在基础压缩上，用 −26 dBFS（吉他电平）的 220 Hz 测（`topology_compressors_keep_their_level`）。

| 型号 | schema 9 | 现在 |
| --- | ---: | ---: |
| m001 | +4.0 dB | +4.0 dB |
| m006 | +2.0 dB | +2.0 dB |
| m008 | +6.0 dB | +5.7 dB |
| m014 | +6.0 dB | +6.3 dB |
| m016 | +4.0 dB | +3.8 dB |
| m017 | +4.0 dB | +3.7 dB |
| m009 | +5.5 dB | +5.5 dB |
| m015 | +6.3 dB | +5.9 dB |
| m019 | +5.5 dB | +5.8 dB |
| m005 | +6.5 dB | +6.6 dB |

- **不同之处**：压缩程度本身是各核自己的（`outputs/2026-12-02-phase3c/loudness.txt`）：
  - **−12 dBFS**：FET、光电、变跨导比原来安静 3.5–6.4 dB；单块型号相差在 ±2 dB 内（Orng Sqz 响 2.1 dB）。
  - **−40 dBFS**：多数新型号响 1–5 dB（JFET Pedal、Analog Sustainer 约 +5 dB）。
  - 音量配平按本人安排留到盲听。
- **颤音**：只改变调制，不改变平均电平。

## 四、Schema 10 迁移（9→10 同一步）

- **冻结**：schema 9 的设置冻结在 `parameter_migration.cpp`（`frozenEffects`，取自预设表 9–34 和型号字段）。
- **对照**（`catalogueEffectParameterFrom9`）：
  - **VCA**：五个控制照原样。
  - **FET**：都丢掉。它的 Input 现在推入信号，Output 与旧 Makeup 含义不同；旧 Attack／Release 的毫秒值也不接到 1–7 旋钮上。
  - **光电**：都丢掉。
  - **变跨导**：Attack、Release 照原样，其余丢掉。
  - **单块**：JFET 的 Attack 照原样，其余丢掉。
  - **旧 Makeup 不接到非 VCA 压缩**：它们的输出控制按“与原来一样响”重新定了默认值，旧 Makeup 原样搬过去会差 2–16 dB（第二轮审查）。旧工程因此按新默认打开，在吉他电平上与原来一样响；旧工程里对 Makeup 的设置不保留。
  - **颤音**：Rate、Depth 照原样，Auto-Panner 的 Waveform 照原样；Mode、Phase 丢掉。
  - **单旋钮移相**：Rate → speed，Mix → ex_mix。
  - **vibe**：Rate → speed，Depth → intensity；其余丢掉。
  - **弹簧**：Predelay、Damping、Low cut → Expert；Early 丢掉。
  - **板式**：Early 丢掉。弹簧与板式工程里存的非默认 Early（例如关闭）也随之丢掉，打开后回到型号原来的早期反射，这能听出来。
- **规则与 3A／3B 相同**：存的是旧默认值时取新默认值；绑定、Performance、宿主槽的端点按原值换算；没有去处的值与它上面的控制一起去掉。
- **延迟**：只加了控制，旧 ID 不变，所以没有换算；旧工程里没有新控制，新控制取默认值，等于原来的固定声音。
- **被删 ID**：被删的压缩、移相、混响 ID 中，换成的保留型号有变化的，也在这一步换型。颤音没有被删 ID。
- **新冻结样本 `tests/fixtures/v9-effects/`**：在改动任何参数之前，用 `b9d3fdf` 的构建按程序保存的方式写出：编译文档后取快照，每个值都存，包括默认值；DAW 状态带读回值。
  - 写入程序与 SHA-256 在 `outputs/2026-12-02-phase3c/`。
  - 内容：28 个效果节点（每个改动模块的代表型号、一个未变的、一个基础类型），每个改动模块一个被删 ID（压缩 m003、移相 m018、延迟 m010、混响 m065）。
  - Scene 值、MIDI 映射、宏、Modifier、宿主槽、Channel、Stomp、Performance 控制放在会被丢掉、改名或保留的控制上。
- **迁移测试**：
  - `schema9_effects_open_on_their_own_controls`：样本打开，预设和 DAW 状态的每个值、每个主人都在存在的参数上，选定值去向正确，读回与文档一致，迁移后的文档编译通过，DAW 状态从其帧恢复编译通过。
  - `schema9_effects_saved_at_their_defaults_open_as_fresh`：25 款改动型号加所有相关被删 ID，按冻结默认值存满后打开，与新加入的相同，并编译通过。

## 五、对照与实测

- **渲染哈希**：与 3B 最终渲染（`outputs/2026-12-02-phase3b/final3/`）按集合比较。变化的类型与预期集合 `expected-changed.txt` 相同，共 20 个：10 款压缩、6 款颤音、2 款磁带延迟、2 款弹簧（最终源码：`final/`、`changed-final.txt`）。
  - 预期集合是在第一次计算哈希时写下的，Auto-Panner 先在里面。它在单声道渲染里是直通，哈希不变，于是从预期中拿掉（`expected-changed.note`）。
  - 实现前的计划（`plan.md`）原以为移相和板式会变、延迟不变；实现时改为让它们在默认时逐位不变，只有加了 Flutter 的磁带延迟变化。
  - 458 个渲染里其余 209 个类型的 418 个逐字节相同，没有渲染失败。
- **非默认设置逐位校验**：
  - 改动前后各跑一次 14 个情形，都相同（`baseline-nondefault.txt` 对 `after-nondefault.txt`）：`reverb.room` 的 Spring／Plate／Hall 与改过的设置，未变的目录混响、延迟、移相，以及基础压缩、颤音、移相、延迟。
  - 审查者另用 `2364d4c` 的库按哈希确认：4 款调制延迟、Ducking、两种移相面板、两款板式在旧控制的非默认设置下逐位不变。
- **声学特征**（`topology_effects_follow_their_design`，48 kHz，每项与另一种核对比）：

| 项目 | 实测 |
| --- | --- |
| 响亮之后的恢复：1 s 时剩下的压缩占 0.1 s 时的比例 | 光电 0.46，VCA 0.05 |
| 突然变响的前 2 ms 冲过量 | FET 2.8 dB，变跨导 32.3 dB，单块 31.5 dB |
| 200 Hz 与 3 kHz 包络的相关 | Harmonic −0.99 至 −1.00，Classic +1.00；Depth 0 时 100／800／5000 Hz 平直（±0.1 dB）；与干声各半混合在 200–3000 Hz 不抵消（±0.01 dB） |
| 电平最陡的落／升之比 | 光电 6.25，Classic 1.00 |
| 摆动深度（安静／响） | Bias 2.2／4.4 dB，Classic 6.9／6.9 dB |
| vibe 电平摆动 | Chorus 5.8 dB，Vibrato 0.1 dB |
| 回声周期的抖动（过零间隔的相对离散度） | 磁带 Wow/Flutter 0：1.7e-13，100：2.8e-2；调制延迟 Depth 0：1.7e-13，5 ms：3.7e-2 |
| 停止演奏后与演奏中回声电平之比 | Ducking 100：138 dB（演奏中完全压下），0：0.7 dB |
| 弹簧尾音的谐波（2、3 次对 1 次） | Dwell 0：0.0000，10：0.053 |
| 弹簧尾音 5 kHz 对 500 Hz | Tone 0：−19.7 dB，100：−10.5 dB |

## 六、测试与耗时

- 新测试组 `fxcores`（ctest 名 `core_fxcores`，时限 450 s），Debug 下约 5 s。
- **测试**：
  - 面板与 ID 一致性；
  - 两个迁移测试；
  - 设计意图；
  - 压缩默认电平；
  - FET 与变跨导的 Input 拉高时不冒出来（峰值不超过稳定后 12 %）；
  - Harmonic 与干声混合；
  - 不咔嗒：改动型号的每个旋钮与开关；延迟只测 3C 加的控制，用短延迟时间、响亮输入、只听回声，以便听到改动后的回声。把 Saturation 改回不平滑时，这个测试失败；
  - 静音后无非正规数。
- **原有测试的改写**（`effects` 组）：
  - 预设型号测试：压缩与颤音改为“有自己的面板，设置互不相同，输出有限”；
  - 调制目录测试：单旋钮与 vibe 的默认值从 speed／ex_mix／mode 读；
  - 被删型号测试：改动型号只检查有面板，延迟检查替代型号包含共用控制。
- **桌面测试**：
  - `editor_focus_effects_show_their_own_panels`：光电两旋钮，FET 五个，显示名 Attack；vibe 的 Mode 是选项；磁带延迟的 Wow/Flutter；FET 面板在 600×600 与 1000×760 下都可点到；
  - 自动化、MIDI 映射、Scene、Modifier 可用。
- **无分配**：已有测试覆盖全部类型。

## 七、验证矩阵

在完整的工作树上（基于 2364d4c，3C 改动未提交）跑了全部 8 套配置。2026-12-02 运行，日志在 `outputs/2026-12-02-phase3c/matrix/`。

| 配置 | 构建 | 测试 | core_fxcores | core_effects | core_drives | core_heads | desktop_editor_effects | 消毒器报告 |
|---|---|---|---|---|---|---|---|---|
| core-debug | 通过 | 34/34 | 4.1 s | 38.4 s | 29.1 s | 43.1 s | — | — |
| core-asan | 通过 | 34/34 | 13.3 s | 108.6 s | 81.0 s | 126.9 s | — | 0 |
| core-tsan | 通过 | 34/34 | 35.6 s | 240.9 s | 175.7 s | 251.4 s | — | 0 |
| desktop-macos-debug | 通过 | 47/47 | 4.1 s | 38.5 s | 29.1 s | 43.1 s | 12.0 s | — |
| desktop-amp-debug | 通过 | 51/51 | 4.2 s | 38.4 s | 29.1 s | 43.0 s | 12.1 s | — |
| desktop-amp-asan | 通过 | 51/51 | 13.2 s | 108.2 s | 81.2 s | 127.0 s | 33.7 s | 0 |
| desktop-amp-tsan | 通过 | 51/51 | 35.6 s | 239.1 s | 175.3 s | 250.9 s | 86.0 s | 0 |
| desktop-amp-release | 通过 | 48/48 | 0.5 s | 7.0 s | 4.0 s | 9.3 s | 3.2 s | — |

消毒器报告数取自四个消毒器配置各自的 `LastTest.log`：没有 AddressSanitizer 或 ThreadSanitizer 报告，四个都是 0。所有用时都在超时之内（fxcores 450 s；TSan 下最长的 core_heads 是 251 s）。desktop_editor_presets 在 desktop-amp-tsan 下也通过了（71.8 s）。

## 八、审查

- **第一轮（checker 子代理）**：确认实时安全（无分配、无锁）；移相、延迟、板式在旧控制非默认设置下逐位不变；冻结值与预设表一致；没有毫秒值接到 1–7 旋钮；被删 ID 齐全；选项与显示名按型号解析；无真实品牌名。新发现并已修正：
  - **（高）FET 与变跨导的 Input 没有作用到信号上**：只移动了检波，默认比原来安静 10–27 dB，Input 越大越安静。现在 Input 推入增益单元，迁移不再把旧 Makeup 接到 Output（含义已不同）。所有压缩的输出默认值改为与 schema 9 同一型号一样响，并加了测试。Input 的过渡至少五个起始时间，所以起始慢的核不会冒出来。
  - **（中）磁带延迟的 Saturation 立即跳变**：在下一次回声处咔嗒。现在平滑。点击测试改为短延迟、响亮输入、只听回声，能抓到这个问题（已用变异检验确认）。
  - **（中）Harmonic 与干声并联时 800 Hz 完全抵消**：四阶 Linkwitz-Riley 的两段相加是全通，相位在分频点反转。改为低通与“输入减低通”，两段相加正好等于输入；加了与干声混合的测试。
  - **（低）**两个内部状态未清零到非正规数之下，已清零；新的延迟、混响、vibe 控制在还没有音频时也要过渡，现在改为没有音频时立即到位（加载预设时直接到值）；弹簧的 Tone 立即到位时也同时更新滤波器。
- **第二轮（checker 子代理）**：确认延迟在默认时逐位不变（各表达式与原来的浮点完全相同）、Saturation 的平滑、`heard_` 的处理、Harmonic 在各深度与干声混合都没有凹口、Dwell 在反馈环之外、改写的原有测试仍有意义、无真实品牌名。新发现并已修正：
  - **（高）FET 与变跨导的旧 Makeup 其实没有丢掉**：代码仍接到 Output，而 Output 现在加在 Input 上，旧工程会响 7–16 dB。现在丢掉，测试也改为要求丢掉。
  - **（中）光电与单块的旧 Makeup 原样接到重新定过默认值的输出控制**：差 2–5 dB，且不再单调。现在也丢掉（第四节）。
  - **（中）变跨导拉高 Input 时仍会冒出来**：最多 10 dB，五个起始时间的过渡不够；原点击测试的“稳定”窗口正好落在冒出的部分，看不出来。现在把检波电平按起始／释放平滑之后再加 Input，增益曲线随 Input 立即变化，不会冲过；加了专门的测试。改后 FET 前 2 ms 的冲过从 2.8 dB 变为 4.6 dB，测试上限相应放宽到 6 dB（仍远小于变跨导的 32 dB）。
  - **（低）调制延迟的延迟线余量**按型号原来的深度留，Mod depth 拉到 5 ms 时长延迟下会被截平。现在留足。
  - **（低）**`TopologyEffect::clear()` 没有复位 `heard_`，已复位。
  - **记录的更正**：逐字节相同的是 418 个而不是 438 个渲染；预期集合不是“预先写下”的；−12 dBFS 的比较对单块型号不成立；弹簧仍有早期反射（只是没有控制）。都已改正。
  - **说明**：17 款新核型号在 `presetModels()` 表里的设置现在只用于 schema 9 的对照（测试与迁移冻结值另有一份），改它不会改变声音。

## 九、偏差与说明

- **新 DSP 写在 `effects.cpp` 里**：延迟的 Flutter／Saturation 平滑、弹簧的 Dwell／Tone、vibe 的 Mode／Volume，都扩展在原来的类里，没有搬出。原因是这三种模块的目录型号与原结构共用大部分处理；搬出会动到逐位不变的其他型号。
- **型号行与面板手工维护**：在 `effect_topologies.cpp` 和 `effects.cpp` 里，不由私人生成脚本生成。
- **压缩电平**：只在吉他电平上与原来一样响，更响的输入现在压得更多（第三节）。
- **型号名称**：m014 的精选表名称含有真实品牌名（记录中不重复该名称）。它是本人 12-01 确认的名称，本切片没有改，请本人决定是否改名。

## 十、待本人

- **盲听与音量配平**：按本人安排，3C 合入后统一构建预览版。重点对比：
  - 光电的两段释放；
  - FET 与变跨导对起音的不同；
  - Harmonic 与 Classic 颤音；
  - vibe 的 Chorus／Vibrato；
  - 磁带 Wow/Flutter；
  - 弹簧 Dwell。
- **原生窗口与宿主**里看新面板。
- **是否给 m014 改名**（第九节）。
- **是否提交**：等本人确认。
