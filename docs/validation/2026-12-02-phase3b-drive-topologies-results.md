# 2026-12-02 第 3 阶段切片 3B：20 款精选驱动的电路核与型号专属旋钮

基线：`52106e0`（3A 提交 `f3b7c80` 之后只加了 editor_presets 测试修正）。本切片未提交，等本人确认。

**Schema**：沿用 10。本人 12-02 同意在未安装 AU 时 3B／3C 共用 schema 10，所以驱动的换算加进同一个 9→10 步骤，没有升到 11。代价：用 `f3b7c80` 构建保存、含目录驱动的工程不会再被迁移（它已标为 schema 10）。这个构建没有安装过，也没有 schema 10 的冻结样本含目录驱动。

所有核都是电路结构和声音设计目标，不是对任何实物单块的仿真，也没有与实物对比。下表“设计意图”一栏只描述电路结构。

## 一、八套核与 20 款型号的 Main 旋钮

| 核 | 型号（类型 ID） | Main 旋钮 | 设计意图 |
| --- | --- | --- | --- |
| Clean／Treble boost | 01 Xotk RK Clean（`drive.m019`） | Gain, Bass, Treble, Volume | 线性增益级（0–20 dB，接近满幅才软限幅）＋有源两段搁架（±12 dB） |
| | 02 Rang Treble Boost（`drive.m080`） | Boost | 小输入电容：只提升高频（约 1 kHz 高通，留一点低频），不对称软削波 |
| 双联增益 | 03 Kln Cntr Gold（`drive.m037`） | Gain, Treble, Output | 双联电位器：Gain 0 时是纯干声，Gain 升高干声比例按 1 − 0.92·g^0.6 下降、硬削波支路（带 1 kHz 约 +6 dB 凸起）进入；有源高音搁架 |
| 运放反馈环 | 06 Ibnz TS-809 Scrmr（`drive.m074`） | Drive, Tone, Level | 削波管在运放反馈环里：输出 = 输入 + 削波（干声始终在）；4.7 kΩ／47 nF 使被驱动部分从约 720 Hz 以上开始；51 pF 的 Miller 低通随 Drive 下移；Tone 低通 720 Hz–6 kHz |
| | 07 Boz SZ-1 Asym OD（`drive.m071`） | Drive, Tone, Level | 同上，削波不对称（负半周软 1.6 倍） |
| | 08 Hrzn Prcsn Tight（`drive.m034`） | Drive, Bright, Attack, Gate, Volume | 同一环，对称削波；六档 Attack（削波前高通 60／90／130／180／250／350 Hz）；Bright 高音搁架；快速门（按输入电平，约 2 ms 关、0.3 ms 开） |
| 透明／电子管 | 04 Brit Blzbrkr OD（`drive.m008`） | Gain, Tone, Volume | 低增益对称软削波，前置 100 Hz 高通，Tone 低通 0.9–9 kHz |
| | 05 Timy Open OD（`drive.m076`） | Gain, Bass, Treble, Volume | 很少染色：线性部分与软削波混合；Bass 是削波前的低切、Treble 是削波后的高切，都是顺时针衰减（ID 用 `bass_cut`／`treble_cut`） |
| | 09 Btlr Tube Drvr 3（`drive.m083`） | Drive, Tone, Output | 两级三极管曲线（正向栅流限幅更硬、带偏置），级间 30 Hz 耦合；Tone 低通 1.5–10 kHz |
| 失真 | 10 Boz DZ-1 Orange（`drive.m015`） | Distortion, Tone, Level | 硬削波；Tone 绕 800 Hz 倾斜（±10 dB 一对搁架） |
| | 11 ProK Ratt Dist（`drive.m059`） | Distortion, Filter, Volume | 运放增益受增益带宽限制（拐点 = 1 MHz／增益）再硬削波；Filter 顺时针加大电阻、变暗（1.5 kΩ＋100 kΩ·位置，3.3 nF） |
| | 12 Fltn OCK Peak（`drive.m013`） | Drive, Tone, HP/LP, Volume | 不对称硬削波；HP 档削波前高音 +4 dB、削波后上限放宽（14 kHz 对 LP 的 5 kHz）；Tone 低通 0.6–14 kHz |
| | 13 Boz HN-2 Swedish（`drive.m072`） | Distortion, Low, High, Level | 硬削波后两个强峰：100 Hz 与 1.2 kHz，Low／High 各 −12 到 +18 dB（ID 是 `low_peak`／`high_peak`，默认 7 即 +9 dB） |
| 法兹 | 14 Dlas Fuz Fc（`drive.m021`） | Fuzz, Volume | 单级不对称削波、增益有限：输入小时回到线性区（变清），输入大时浓密 |
| | 15 EHK Muf P1（`drive.m053`） | Sustain, Tone, Volume | 两级串联软削波，级间 100 Hz 高通、6 kHz 低通；Tone 在 250 Hz 低通与 2.5 kHz 高通之间混合，中间位置挖中频 |
| | 16 Tyko Octva Fuzz（`drive.m048`） | Boost, Level | 削波后加全波整流的一份（高八度），隔直 |
| 贝斯前级 | 17 Drkgls B8K Bass（`drive.m007`） | Blend, Level, Drive, Grunt, Attack, Low, Lo-Mid, Hi-Mid, Treble | 250 Hz 四阶 Linkwitz-Riley 分频：低频段保持干净，高频段经 Grunt（Thin／Raw／Fat：300 Hz 搁架 −6／0／+6 dB）、Attack（Cut／Flat／Boost：3 kHz 搁架）后驱动；Blend 混干声；之后四段 EQ（100 Hz、500 Hz、1.5 kHz、5 kHz，±12 dB） |
| | 18 Tek22 SnsBs DI（`drive.m045`） | Drive, Blend, Presence, Bass, Treble, Level | 全频段三极管曲线驱动，Blend 混干声；混合之后 Bass 80 Hz、Treble 3 kHz 搁架，Presence 4 kHz 峰（第二轮审查后改为混合之后，Blend 0 时 EQ 也起作用） |
| 特殊 | 19 Reel Tape Drive（`drive.m075`） | Drive, Saturation, Tone, Level | 偏置的软饱和（Saturation 加大偏置，产生偶次谐波）、90 Hz 磁头凸起、越推高频越少；Tone 低通 2–16 kHz |
| | 20 Bit Crusher（`drive.m006`） | Sample Rate, Bits, Mix, Level | 采样保持降采样率（1–48 kHz）＋降位深（1–16 位，满幅为参考峰值，所以 1 位时吉他电平也有声、很粗糙）；Mix 混干声 |

Expert 页（每款都有）：`ex_input`（乐器／线路电平，切换用 60 ms 过渡）、`ex_low_cut`（20–1000 Hz；20 Hz 时实际是 1 Hz 高通，即关闭，到 40 Hz 连续升到设定值，没有文档之外的状态）。

## 二、实现

- **新文件**：`include/bessel/modules/drive_topologies.hpp`、`src/modules/effects/drive_topologies.cpp`（`CMakeLists.txt` 已注册）。一个 `TopologyDrive` 类按型号行配置：核、声音（voice）、面板。
- **`effects.cpp`**：参数、选项、注册三处转给拓扑核；原来共用的 `VoicedDrive` 已删除。`DriveModel` 表不变，仍提供标题、浏览器分组和核起步用的 Drive／Tone 默认值。
- **削波部分**在 4 倍过采样下运行（硬削波核和双联增益核 8 倍），IIR 抗混叠，零延迟。在反馈环里或级间的滤波器（720 Hz 高通、Miller 低通、增益带宽低通、Muf P1 的级间滤波、电子管级间耦合）也在过采样率上运行。
- **干声对齐**：和过采样支路相混的干净部分（双联增益的干声、两款贝斯前级的干声和低频段）经过同样的上下采样滤波器（不削波），两路同相，不会梳状抵消。B8K 的 Blend 在干净的高频段与驱动的高频段之间混合，低频段始终在，所以两段总是平直相加（用原始干声混合会在 250 Hz 分频点抵消）。
- **隔直**：每个核都有，5 Hz 一阶（任何削波器都会移动不对称波形的平均值，吉他的音就是不对称的）。八度法兹和 B8K 的驱动频段用 30 Hz（它们的平均值随演奏变化，最低成分都在 160 Hz 以上），B8K 的低频段不经过隔直。
- **输出电平**：削波核按静态曲线换算，使参考峰值（0.05）的正弦以约同样的峰值输出（固定滤波器不计）。两个 boost 以 Drive 0 为准，所以越推越响。HN-2 的两个固定峰另减 6 dB。Muf P1 的 Tone 混合补回约 3 dB。
- **平滑**：有音频之后，旋钮和开关都至少用 20 ms 过渡；过渡中滤波器每 4 帧重算，过渡结束时再算一次。
- **非正规数**：每个一阶状态、门的包络都清零到 1e-20 以下；双二阶沿用共用的 1e-30 清零。

## 三、Schema 10 迁移（9→10 同一步）

- **冻结默认值**：schema 9 的每款 Drive／Tone 默认值冻结在 `parameter_migration.cpp`（`frozenDrives`）。其余旧参数的默认值对所有型号相同：Low cut 20、Level 0、Input 0。
- **对照**（`topologyDriveParameterFrom9`）：
  - 旧 `drive` → 型号的驱动量控制（Gain／Drive／Distortion／Fuzz／Sustain／Boost）；
  - 旧 `level` → 输出控制（Level／Volume／Output）；
  - 旧 `tone` → 只到有 Tone 旋钮的型号；
  - 旧 `low_cut` → `ex_low_cut`，旧 `input` → `ex_input`。
- **丢掉的值**：
  - Treble Boost 没有输出旋钮，旧 Level 丢掉；
  - Bit Crusher 没有驱动量，旧 Drive 丢掉；
  - 没有 Tone 旋钮的 12 款，旧 Tone 丢掉。Filter（顺时针变暗）不接旧 Tone，因为方向相反；其他 EQ 也不接。
- **规则与 3A 相同**：存的正是旧默认值的取新默认值；绑定、Performance、宿主槽的端点按原值换算；没有控制的值连同它上面的绑定一起去掉。
- **被删的 67 个驱动 ID** 在这一步换成保留型号；解码顺序不变（先迁移，再 `replaceRetiredModels`，现在只剩效果型号需要它）。
- **冻结样本 `v9-models`**：d1（`drive.m019`）的 Drive 6 打开后是 Gain 6，宿主槽 4 随之指向 `gain`。d2（被删的 `drive.m001`，打开为 `drive.m034`）没有 Tone 旋钮，旧 Tone 30 丢掉。测试 `schema9_models_open_on_their_own_controls` 已按此修改，样本本身未动。
- **新测试**：
  - `schema9_drives_saved_at_their_defaults_open_as_fresh_drives`：20 款加一个被删 ID，按冻结默认值存满，经 `migratePreset` 与 `migrateDawState`（含读回）打开后，每个参数等于新加入时的默认值；
  - `schema9_drive_values_follow_their_model`：选定值的去向、丢弃，以及绑定端点不变、无处可去的绑定被去掉。

## 四、对照与实测

- **渲染哈希**：与 3A 最终渲染（`outputs/2026-12-02-phase3a/final/`）对比，458 个渲染里正好 20 个类型变化，都是 `drive.m###`；其余（原有四种驱动、57 款箱头、所有效果）逐字节相同，没有渲染失败。最终源码的结果在 `outputs/2026-12-02-phase3b/final3/`、`changed-final3.txt`（每轮修正后都重算过，都是 20／438／0）。
- **声学特征**（`topology_drives_follow_their_design`，48 kHz；每项都与另一套核对比，单纯的削波器通不过）：

| 项目 | 实测 |
| --- | --- |
| 最低驱动时的 2–5 次谐波功率比（220 Hz，0.1） | 双联增益 2.0e-17（纯干声），运放反馈环 4.5e-5；双联增益随 Gain 3／6／10 单调增加 |
| 5 kHz 对 500 Hz（安静、最低驱动） | Ratt Filter 10：−17.0 dB，Filter 0：−0.1 dB；DZ-1 Tone 0：−17.4 dB，Tone 100：+16.5 dB |
| Muf P1 Tone 中间位置 | 1 kHz 比 150 Hz／6 kHz 平均低 10.0 dB；Tone 两端低频／高频各占优 12 dB 以上 |
| 输入小（0.005）／大（0.2）时的谐波比 | Fuz Fc 0.0002／0.138；同样小的输入下 Muf P1 0.0036 |
| Bit Crusher | 4 kHz 采样率时 3 kHz 镜像 −9.5 dB，48 kHz 时 −113 dB；1 位与 16 位相差 −14.5 dB，12 位与 16 位相差 −79.1 dB；1 位时参考电平的音峰值仍高于参考峰值的一半 |
| 60 Hz、驱动 10、Blend 100 的谐波比 | B8K（分频）8.3e-11，Tek22（全频段）0.13 |
| 运放反馈环（安静） | 3 kHz 比 100 Hz 高 15.6 dB（低频干净通过，720 Hz 以上被驱动） |
| 混合不梳状（安静、最低驱动） | B8K、Tek22 的 Blend 50 与双联增益的 Gain 0.5，在 100–400 Hz 与 3–8 kHz 都不比两端低 3 dB 以上（把对齐去掉时，B8K 在 5 kHz 低 18 dB，测试失败） |
| 贝斯前级低频（Blend 0） | 41 Hz 与 1 kHz 相差：B8K −0.10 dB，Tek22 −0.18 dB |
| Prcsn | Attack 6 对 1：80 Hz 低 24.3 dB；Gate 8 对安静的音：−64.1 dB |
| 其他 | OCK 的 HP 比 LP 亮 4 dB 以上；HN-2 的 Low／High 拉满时 100 Hz、1.2 kHz 比 400 Hz 高 10 dB 以上 |

- **目录测试**（`drive_models_catalogue_is_complete_and_voiced`，改为按型号自己的控制）：参考电平下驱动量 0 和 10 都在旁通的 ±9 dB 内，两个 boost 拉满时高 12 dB 以上（Xotk 19.4 dB，Rang 13.9 dB）。不对称型号有二次谐波，拉满比 0 失真更多，八度法兹一开始就有八度。
- **电平**（渲染哈希用的两种输入，比参考电平热：旁通时扫频 −18.1／−12.0、噪声 −19.8／−12.0 dB RMS／峰值；`outputs/2026-12-02-phase3b/levels.txt`，第二轮审查修正后重测；之后 Tek22 的 EQ 移到混合之后，默认 EQ 平直，不影响这些数）：
  - 多数型号与 3B 之前相差约 ±5 dB；
  - 干声成分多的设计在热输入下更响：Tek22（+9 dB）、B8K（+5 dB）、双联增益（+5 dB）、Bit Crusher（+5 dB），Blend 50 与对齐后的干声各占一半；
  - Muf P1 比之前响约 5 dB：已把 Tone 混合的补偿从 2 倍降到 1.4 倍；Ratt 在扫频下安静约 4 dB；
  - 没有削波（峰值最高 −2.8 dBFS，是 boost 拉到默认 Gain 时）。
  - 各型号之间的音量平衡留给听音时调。

## 五、测试与耗时

- 新测试组 `drives`（ctest 名 `core_drives`，时限 450 s），Debug 下约 29 s，TSan 下约 177 s。
- 测试：
  - 面板与 ID 一致性（`topology_drives_show_their_own_controls`：20 款的 Main 对照表，八套核都用到，ID 在各型号间范围、单位、是否选项一致；原有四种仍是旧参数）；
  - 两个迁移测试；
  - 设计意图；
  - 审查发现的三项（混合不梳状、贝斯前级低频、1 位不静音）；
  - 双联增益的干声比例：响亮输入加倍时（削波部分已饱和），输出随输入增长 Gain 3 时 1.29 倍、Gain 10 时 1.03 倍，运放反馈环在 Drive 3 与 10 都是 1.23 倍（干声始终在）；
  - 20 款在默认设置与驱动量拉满（Bit Crusher 1 位）时，对不对称的音（110 Hz 加二次谐波）都没有直流偏移（平均值小于有效值的 1 %）；
  - Expert 低切移上去再回到 20 Hz 后，与新加入的同一型号在 41 Hz 相差不到 0.05 dB；
  - 每款每个旋钮与开关不咔嗒（20 款全测，含 Expert Input 开关；不测 Bit Crusher 的 Bits 与 Sample rate，它们的台阶就是声音；旋钮只测从默认到两端，开关也测回来）；
  - 静音后无非正规数（20 款全测，立体声）。
- 无分配：已有的 `effects_process_parameters_and_reset_do_not_allocate` 覆盖全部类型。
- 桌面：
  - `editor_drives_show_their_own_pages`：Fuzz Fc 只有 Fuzz、Volume 两个主旋钮加 Expert 页，B8K 九个控制（开关为选项）；
  - B8K 两页在 600×600 与 1000×760 下所有控件可点到；
  - 宿主自动化、MIDI 映射、Scene、Modifier 在新参数上可用，一个参数只有一个主人；
  - `processor_modifier_moves_a_drive_level`：Modifier 在 Tek22 的 Level 上实际听得到（−12 到 0 dB 的 LFO 让一秒内的块电平变化 12.0 dB），存储值不变。

## 六、验证矩阵

最终工作树（`52106e0` 加 3B 全部未提交改动，含两轮审查修正）上按顺序跑 8 个配置：`cmake --build build/<预设> -j10`，再 `ctest --preset <预设> --no-tests=error --output-on-failure`。脚本是 `outputs/2026-12-02-phase3b/matrix2.sh`，日志在 `outputs/2026-12-02-phase3b/matrix2/`；`matrix/` 是第二轮审查前的一轮（也全过），已过时。另外检查了 `build/{core-asan,core-tsan,desktop-amp-asan,desktop-amp-tsan}/Testing/Temporary/LastTest.log`（都来自这一轮，含通过的测试的输出），没有 AddressSanitizer、ThreadSanitizer、UBSan 或 LeakSanitizer 报告。

| 配置 | 构建 | 测试 | `core_effects` | `core_heads` | `core_drives` | `desktop_editor_effects` |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| core-debug | 0 | 33／33 | 38.3 s | 43.0 s | 29.1 s | — |
| core-asan | 0 | 33／33 | 108.4 s | 127.6 s | 80.7 s | — |
| core-tsan | 0 | 33／33 | 239.5 s | 251.7 s | 177.2 s | — |
| desktop-macos-debug | 0 | 46／46 | 38.4 s | 43.3 s | 29.1 s | 12.0 s |
| desktop-amp-debug | 0 | 50／50 | 38.3 s | 42.9 s | 29.1 s | 11.9 s |
| desktop-amp-asan | 0 | 50／50 | 108.1 s | 127.6 s | 81.3 s | 33.3 s |
| desktop-amp-tsan | 0 | 50／50 | 239.3 s | 251.5 s | 175.1 s | 84.8 s |
| desktop-amp-release | 0 | 47／47 | 6.8 s | 9.2 s | 4.0 s | 3.2 s |

冻结样本 `v1-state` 至 `v7-controls`、`v9-routing`、`v9-models` 的加载与渲染测试都在上面通过。`desktop_editor_presets`（52106e0 的修正）在 8 个配置里都通过。

## 七、审查

- **第一轮（checker 子代理）**：确认实时安全、非正规数、开关与旋钮过渡、极端设置无 NaN、迁移对照、与箱头同名 ID 无冲突。新发现并已修正：
  - **（高）混合时梳状抵消**：双联增益的干声、两款贝斯前级的干声没有经过过采样滤波器，与驱动支路相差几个样本，默认设置下高频出现很深的凹口（Tek22 在 8 kHz −24 dB，B8K 在 5 kHz −20 dB，双联增益低 Gain 时 8 kHz −21 dB）。原来的结构在过采样循环里混合，没有这个问题。现在干净部分经过同样的滤波器（`aligned`）。新测试检查 3–8 kHz 的混合不比两端低 3 dB；把对齐去掉时测试失败（B8K 5 kHz 低 18 dB）。
  - **（中）`low` 两种含义**：HN-2 的峰（4 为平直）与 B8K 的搁架（5 为平直），而且 B8K 默认 7 即低频 +4 dB。现在 HN-2 用 `low_peak`／`high_peak`，`low` 默认 5；ID 一致性测试加了“EQ 旋钮默认 5”。
  - **（中）Bit Crusher 位数最低时静音**：满幅是参考峰值的 4 倍时，1–2 位把吉他电平量化成零。满幅改为参考峰值；新测试检查 1 位时仍有声。
  - **（中低）贝斯前级损失低频**：一直接入的 20 Hz 低切和 20 Hz 隔直相串联，41 Hz 低约 1.9 dB；记录里原来说“只影响 20 Hz 以下”是错的。现在低切在 20 Hz 时关闭（用过一次后一直接入），隔直只用在不对称削波核上、改为 5 Hz，B8K 只对驱动频段隔直。新测试检查两款贝斯前级在 Blend 0 时 41 Hz 与 1 kHz 相差不到 0.5 dB（实测 −0.10、−0.18 dB）。
  - **（低）记录与代码里的真实名称**：记录里的产品简称改为 BESSEL 名称，代码里的 `cascadeMuff`、`muffLow_` 等改为 `cascadeFuzz`、`scoopLow_`。
  - **（低）Expert Input 切换无过渡**：原有驱动也是如此，但这里改为 20 ms 过渡。
- **第二轮之前的补充**（advisor 指出的测试缺口）：上面的干声比例、直流、Expert Input 不咔嗒、Modifier 听得到四项测试。Expert Input 的测试发现八度法兹切换时有 2.5 倍的过冲：整流部分的直流随电平变化，5 Hz 隔直跟不上。八度法兹的隔直改为 30 Hz（其最低成分在一个八度之上），其余仍 5 Hz。
- **第二轮（checker 子代理）**：确认对齐在 4／8 倍和 44.1／48／96 kHz 下都准确；低切打开、Expert Input 切换不咔嗒；`line_` 不会为零；音频线程无分配，所有旋钮同时滑动时最重的型号约占实时的 2.9 %；极端设置与采样率下无非有限输出；无真实品牌名。新发现并已修正：
  - **（高）B8K 在 Blend 50 时 250 Hz 处 −33 dB**：干声是原始全频信号，而处理后的两段相加是在分频点相位相反的全通，各半混合就在 250 Hz 抵消；对齐只修正过采样的延迟，修不了这个。现在 Blend 在干净与驱动的高频段之间混合（低频段始终在），两段总是平直相加；不梳状测试加了 100–400 Hz。
  - **（中高）对称削波核在真实的不对称波形上出直流**：例如 m015、m059 默认设置下平均值约为有效值的 −29 %；第一轮把隔直限制在不对称核之后才暴露。现在每个核都隔直（5 Hz），直流测试改用不对称的音。
  - **（低）低切“用过就一直接入”的锁存**让现场与重新打开后相差约 1 dB（41 Hz）。去掉锁存：20 Hz 即 1 Hz 高通，到 40 Hz 连续过渡；加了“移上去再回来与新实例相同”的测试。
  - 修正后，B8K 的 Expert Input 切换在 20 ms 过渡下有 1.6 倍的过冲：输入降、输出升（×10），驱动频段隔直的滞后被一起放大。这个开关是电平校准，改为 60 ms 过渡；B8K 驱动频段的隔直用 30 Hz。
- **对照**：型号在浏览器里就地替换时，旧实例上的 MIDI 映射、Scene 值、宏、Modifier、Stomp、Channel、Performance 与宿主槽都一起去掉（`forgetControls`、`dropGone`），不会悬空，与 3A 箱头相同；这不是 3B 引入的行为。
- **审查之后又跑了全部相关测试组**（core-debug 的 `drives`、`effects`，desktop-amp-debug 的 `editor_effects`），然后才跑矩阵。

## 八、偏差与说明

- **面板与核的分配**写在 `drive_topologies.cpp` 的型号行里，手工维护，不由私人生成脚本生成（与 3A 相同）。
- **Btlr Tube Drvr 3** 用三旋钮版（Drive, Tone, Output），与精选表“三旋钮版”一致；提示词里的四旋钮写法没有采用。
- **旧工程里的目录驱动声音会变**，这是本切片的目的；原有四种驱动不变。

## 九、待本人

- **盲听**：每套核至少一款，与原有四种对比，驱动量与音色拉到两端。建议名单：Xotk、Rang（boost）、Kln（Gain 从 0 推到 10 听干声退出）、TS-809 与 Prcsn（Attack、Gate）、Ratt（Filter 方向）、HN-2（Low／High 拉满）、Fuz Fc（降低吉他音量听变清）、Muf P1（Tone 中间的挖中频）、B8K（Blend 与 Grunt）、Bit Crusher。
- **各型号音量平衡**（第四节）。
- **原生窗口与 Logic／Cubase** 里看驱动的 Main／Expert 两页。
- **是否提交**：等本人确认。
