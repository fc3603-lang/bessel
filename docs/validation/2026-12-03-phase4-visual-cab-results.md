# Phase 4：精选箱体目录与双麦 Placement（2026-12-03）

基线 `2cf2d56`（`feature/generic-graph`）。状态：已实现，单元、桌面和 8 配置矩阵验证见下；没有在原生窗口、DAW 或真实声卡里验收，也没有听音。

## 一、范围

- 14 款内置箱体 `cab.m001`–`cab.m014`，不需要 IR 文件就能发声。
- 6 种话筒配音；每支话筒有 Axis／Distance 两个放置参数。
- 多点 IR 网格插值引擎 `cab.grid`：为以后自有或授权的多点 IR 包准备，现在没有类型使用它，仓库里也没有这类 IR。
- 检查器里的放置画布 `CabStageView`。
- 型号浏览器的 Cab 目录：第 15 项 Custom IR 就是原来的 `cab.ir`。
- `cab.ir`、`ir.player` 不变，逐样本相同（见第五节）。

所有箱体与话筒都是配音设计，不是对某个实物箱体、喇叭或话筒的仿真，也没有与实物对比过。

## 二、目录

| 编号 | 类型 ID | 名称 | 组 | 箱体特点（设计） |
| --- | --- | --- | --- | --- |
| 01 | cab.m001 | 1x12 Twd 5E2 | 1x12 | 开背；95 Hz 低切带隆起，160 Hz 抵消凹陷 |
| 02 | cab.m002 | 1x12 Blkfce 64 | 1x12 | 开背；高频峰 5 kHz，滚降 5.8 kHz |
| 03 | cab.m003 | 1x12 Open V31 | 1x12 | 开背；1.9／3.8 kHz 两峰，2.7 kHz 分裂凹陷较深 |
| 04 | cab.m004 | 2x12 Voks Blue | 2x12 | 开背；2.4 kHz 峰突出，低中 700 Hz |
| 05 | cab.m005 | 2x12 Open 67 | 2x12 | 开背；较平 |
| 06 | cab.m006 | 2x12 Closed V31 | 2x12 | 闭箱；105 Hz 共振 |
| 07 | cab.m007 | 4x12 Grnbk 68 | 4x12 | 闭箱；顶部最早滚降（4.4 kHz），中频较圆 |
| 08 | cab.m008 | 4x12 V31 Ovr | 4x12 | 闭箱；100 Hz 共振 +5 dB，2／3.9 kHz 峰 |
| 09 | cab.m009 | 4x12 Brit T76 | 4x12 | 闭箱；峰位偏高 |
| 10 | cab.m010 | 4x12 Frdmn Mix | 4x12 | 闭箱；两种锥盆峰混合 |
| 11 | cab.m011 | 4x12 Mod Tight | 4x12 | 闭箱；低频收紧，细结构最少 |
| 12 | cab.m012 | 1x15 Prtflx B16 | Bass | 45 Hz 低切，70 Hz 共振，3.2 kHz 滚降 |
| 13 | cab.m013 | 4x10 Mod Bass | Bass | 50 Hz，85 Hz 共振 |
| 14 | cab.m014 | 8x10 Ampek SV7 | Bass | 40 Hz 低切，65 Hz 共振，4 kHz 滚降 |
| 15 | cab.ir | Custom IR | Custom IR | 用户自己的 WAV（原有的 Cab IR） |

名称按本人在任务里给出的列表。单元测试 `catalogue_cabs_are_named_and_listed` 检查：编号连续、ASCII、名称不超过 23 字符、不重名、不含品牌词表里的词。没有一个名称命中。

话筒（Mic A／Mic B 各自可选）：Dyn 57、Dyn 421、Rbn 121、Rbn 160、Cnd 87、Cnd 414。区别在于：

- 固定的高通、存在峰、高频搁架、低通；
- 近讲效应的强弱：0 % 距离时低频搁架 +4～+8 dB，带状最强，电容最弱。

## 三、结构

- **箱体，两只话筒共用**
  - 低频部分是 4 个双二阶：高通（Q 决定低切处的隆起）、箱体共振、开背抵消凹陷（闭箱为 0 dB）、低中。
  - 锥盆部分是一段 12 ms 的最小相位体脉冲，按 Hz 设计：两个峰、分裂凹陷、软拐点滚降，以及 1 kHz 以上的细结构（按型号种子）。
  - 用实数倒谱转最小相位，FFT 长度不小于采样率 × 0.17。
  - 两部分合起来归一到单位能量（按 48 kHz 计，与 Cab IR 的电平规则相同），所以 14 款整体响度相近。
  - 按毫秒定长、按 Hz 设计，所以与采样率无关（测试见第四节）。
  - 低频用双二阶而不放进脉冲：12 ms 的脉冲表达不了 40–120 Hz 的共振，这是 advisor 指出的。
- **话筒链（每支）**
  - 配音双二阶。换话筒时，新旧两组并行交叉淡化 20 ms，新组接着旧组的状态。
  - 近讲低搁架：180 Hz，话筒强度 ×（1−d）²。
  - Axis：峰 3.8→2.3 kHz、+4→−1 dB；离轴低通 12→2.8 kHz。
  - Distance：高频空气搁架 8 kHz、0→−4 dB；传播延迟 d × 24 in × 0.074 ms/in（最多 1.776 ms）。
  - 一次地面反射：比直达声晚 2.6 ms，−30→−14 dB，经 3 kHz 一阶低通。
  - Axis／Distance 至少平滑 30 ms；平滑中每 16 帧重算一次滤波器。
  - 延迟用自己的一阶平滑（约 30 ms 到位），用四点拉格朗日读延迟线。0 % 时正好读当前样本，不加延迟，模块仍是零算法延迟。
- **混合**
  - 沿用 `makeCabControls`：各话筒电平、声像、极性、相对延迟，Low／High Cut，Single／Dual。
  - `CabControls` 只加了一处：把 `mic_a`、`mic_a_axis`、`mic_a_distance`（B 同理）转给对应话筒源。
  - `cab.ir` 从不发这些 ID，它的 `CabProcessor` 也不接受。
- **旁路**：由 `fx::Effect` 提供，64 帧交叉淡化。
- **参数**（只在 `effectParameters()`）
  - 顺序：`mic_a`、`mic_a_axis`（默认 25 %）、`mic_a_distance`（10 %），然后是 Cab IR 的 A 组与高低切。
  - `mode` 之后是 `mic_b`（默认 Rbn 121）、`mic_b_axis`（40 %）、`mic_b_distance`（20 %），再是 B 组。
  - 选项名只在 `effectParameterChoices`。
- **多点 IR 网格（`cab.grid`）**
  - `prepareCabGrid` 在非实时线程里：校验位置（每个轴严格递增、在 0–1 之内，最多 64 个点）；每个点转到主机采样率（`resampleCabImpulse`）、转最小相位（对齐）、各自归一到单位能量；单点最长 4096 样本。
  - 精选箱体的私有状态预算（`catalogueCabStateSamples`）包括卷积分区、话筒延迟线、Mix 部分，以及箱体、两支话筒和卷积器对象本身的大小（审查后补上）。
  - `makeCabGridModule` 采用 overlap-save 分区：每块的输入谱取最近两块。没有状态依赖于混合权重，所以任何权重下都是精确卷积。
  - 每 64 帧块计算两组尾部：块首双线性权重一组、块尾权重一组，在块内交叉淡化；直接部分（前 64 抽头）按逐样本插值的权重相加。结果等于与平滑移动的插值 IR 卷积。
  - 每块只计算有权重的点（相邻两个格子最多 8 点），开销不随网格大小增加，音频线程不分配。

## 四、单元测试（`cabs` 组 7 项，`effects` 组新增 1 项）

参考值按声学设计推导（话筒的物理延迟、两支话筒的梳状干涉、卷积的线性），不复算模块自己的公式。

| 测试 | 结果（core-debug） |
| --- | --- |
| `catalogue_cabs_differ_by_size_and_voicing` | 35–55 Hz 相对 1 kHz：1x12 开背 −21.0 dB，4x12 −14.1 dB，8x10 −7.0 dB；8x10 的 5–7 kHz 比 4x12 低 6 dB 以上；14 款两两之间至少有一个 1/3 倍频程点相差 ≥ 1.5 dB |
| `catalogue_cab_response_does_not_depend_on_the_rate` | m001／m008／m014 在 44.1 kHz 与 96 kHz 下，60 Hz–8 kHz 十个点与 48 kHz 相差 ≤ 1 dB |
| `catalogue_cab_axis_and_distance_follow_the_acoustics` | 4–7 kHz 对 400–700 Hz：Cap −2.5 dB，Edge −17.1 dB；80–160 Hz 对 1 kHz：近 +7.7 dB，远 +2.3 dB；延迟 86 样本（期望 85.2），50 % 时为一半 |
| `catalogue_cab_two_microphones_interfere_as_sound_does` | 同配音同位置、B 反相同电平：完全抵消（−300 dB）；B 后退 6 in（0.444 ms）：1126 Hz −29.9 dB（凹口），2252 Hz +6.1 dB（峰） |
| `catalogue_cab_changes_glide_and_silence_settles` | 14 款加载默认值与新建逐样本相同；换话筒、Axis 0→100、Distance 0↔100 播放中切换，最大相邻样本差不超过稳态的 1.5 倍；静音后输出无非规格化数 |
| `catalogue_cab_glides_end_on_the_target` | 播放中把话筒（Dyn 57→Rbn 160）、Axis 0→100、Distance 0→100 滑过去，稳定后与一开始就设成目标值的实例比较：残差 −300 dB（逐样本相同）。修复前换话筒一项是 −64.7 dB（滤波器停在滑动途中最后一次重算的系数上） |
| `cab_grid_blends_its_points_exactly_and_smoothly` | 准备后每点能量 1±0.001，最小相位（累积能量不低于原响应）；四角、边中点、格内点的输出与按权重混合的 IR 直接卷积相差 < 1e−4；播放中扫过整个网格，相邻样本差不超过两端稳态的 1.5 倍；不分配 |
| `catalogue_cabs_are_named_and_listed` | 名称、编号、分组、类型列表位置（箱头之后、标签 SPKR）、参数与选项 |

既有的 `effects_process_parameters_and_reset_do_not_allocate` 遍历 `effectTypes()`，已覆盖 14 款，包括把每个参数推到最大和最小以及 reset。

## 五、逐样本不变

- 所有既有类型：`outputs/2026-12-02-phase3a/hash_models.py` 用改动前、后的渲染器各渲染 458 个，哈希完全相同。结果在 `outputs/2026-12-03-phase4/baseline/`、`after/`。
- `cab.ir`（单麦默认、双麦带声像／延迟／极性／高低切，单声道与立体声）与 `ir.player`（通道与电平）：临时测试 `zz_baseline_4` 前后校验和相同（改动前 `outputs/2026-12-03-phase4/baseline-cab.txt`，全部修复后 `baseline-cab-final.txt`）。比对完后已删除这个临时测试和它的 `baseline4` 测试组，不进提交。
- 卷积器只是移到 `convolution.hpp`，代码没有改。
- `tests/fixtures/` 下的全部冻结样本（v1–v9 目录，含 schema 10 用的 v9-effects／v9-models／v9-routing）的既有测试全部通过；本阶段没有新增或重录 fixture。

## 六、Schema

保持 10。理由：

- 只新增类型 ID（`cab.m###`）；
- `cab.ir`／`ir.player` 的参数、默认值与声音都没变；
- 没有新的序列化字段（话筒放置就是普通参数值）。

所以不需要 v10-cab 冻结样本，也不需要迁移步骤。

## 七、编辑器

- **浏览器**
  - Cab 目录分 1x12／2x12／4x12／Bass／Custom IR 五组，一页显示 15 项。
  - 选 Custom IR 会先打开 WAV 选择器；取消则什么都不变。
  - 选中 Cab IR 时，卡片的型号按钮显示 “15 Custom IR …”，可以回到内置目录。IR Player 不进这个目录。
- **添加菜单**：仍然是 “Cab / Cab IR…”，另加一项 “Cab”，即内置目录的第一款。
- **放置画布**（`CabStageView`，旋钮卡前三列）
  - 左边是扬声器正视图（锥盆、防尘帽）：A、B 标记左右移动改 Axis。
  - 右边是侧视距离尺（左端是网罩，右端 24 in）：左右移动改 Distance。
  - A 实心，B 空心；B 只在 Dual 时出现。拖动一次只改一个参数，经 `requestEditorParameter`，包在 `editorParameterGesture` 的开始／结束里。
  - 值只来自编辑器读回的状态：旋钮、Scene、宿主自动化都会带动标记；正在拖的那个值跟着指针走。
  - 颜色取 `currentPalette()`。
  - 拖动中面板变为不可用（忙、对话框打开）或选中的模块变了，拖动立即结束，宿主手势收尾；拖动的编辑只发给开始时的模块。这一点只经代码审查确认，没有指针测试覆盖。
- **旋钮**：后五列两行，“Mic A” 页 10 个（A 的配音、放置、电平、声像、极性、延迟、高低切、Mode），“Mic B” 页 7 个。
- **实例名**：`spkr`，网格标签 SPKR。`cab` 是编辑器管理 Cab IR 用的名字，不能用；`CABINET` 在网格格子里显示不全。
- **桌面测试**
  - `editor_catalogue_cab_placement_follows_the_canvas`：全程不调用 `processBlock`。覆盖拖 A 的 Axis（宿主手势开始、结束各一次）、拖 A 的 Distance；Single 时 B 不可点，切到 Dual 后可拖 B 且 A 不动；旋钮带动画布；从浏览器换成 m014；撤销与重做（撤销后旧箱体回来，Mode、B Distance、A Distance 都是换型号前的值）；保存后恢复。
  - `editor_every_visible_control_is_reachable_by_the_pointer`：加了精选箱体，600×600 与 1000×760 下画布和旋钮都可以点到。
- **离屏截图**：`outputs/2026-12-03-phase4/snapshots/26-28`，只用于自查布局，不作为原生窗口的验收证据。

## 八、顺带修复：宿主不送音频时的旋钮编辑

写桌面测试时发现：没有映射到宿主槽的参数编辑（`manual` 命令）送进引擎后不算“等待中”，宿主不送音频时编辑器读状态也不会跑静音块，旋钮值要等宿主重新送音频才生效。这一点对所有模块都成立。

现在处理器记住最后一条已送出的手动命令（代次、序号），引擎应用前算等待中（`manualWaiting`）。代次变了（换图）就不再等。

两种情况会让这个等待永远不结束，已处理：

- 处理器关闭（重新 prepare、销毁）时清掉记下的命令；
- 命令被引擎在应用时拒绝（例如这段时间里目标被 MIDI 映射或宿主槽占了），引擎的已应用序号就到不了它。现在跑完一轮静音块（最多 16 块，且中途音频没有回来）仍未应用，就当它被拒绝，不再等。

这两条只经代码审查确认，没有专门的测试覆盖（已实现、未测试）。

## 九、验证矩阵

基于提交 2cf2d56 加本阶段未提交改动（全部审查修复之后；矩阵运行时的代码；记录末尾几次文字修改之前，工作树差异与新文件内容的 SHA-256 前 16 位 `021fa93670aaf904`），`outputs/2026-12-03-phase4/matrix.sh` 依次配置、构建、测试：

| 配置 | 构建 | 测试 |
| --- | --- | --- |
| core-debug | 通过 | 35/35 |
| core-asan | 通过 | 35/35 |
| core-tsan | 通过 | 35/35 |
| desktop-macos-debug | 通过 | 48/48 |
| desktop-amp-debug | 通过 | 52/52 |
| desktop-amp-asan | 通过 | 52/52 |
| desktop-amp-tsan | 通过 | 52/52 |
| desktop-amp-release | 通过 | 49/49 |

四个 sanitizer 配置的 `Testing/Temporary/LastTest.log` 中 AddressSanitizer／ThreadSanitizer／UBSan 报告均为 0。日志在 `outputs/2026-12-03-phase4/matrix/`。

## 十、未验证与待定

- 没有在原生窗口、Logic／Cubase 或真实声卡里验收，也没有听音或实琴音量配平。
- 没有自有或授权的多点 IR 包，`cab.grid` 只用合成 IR 测过。
- 换箱体型号是“替换”：新模块从自己的默认值开始，话筒放置不会带过去。撤销会带回旧箱体和它原来的设置；只有已经映射到宿主槽的参数例外，它跟宿主的当前值走（既有规则）。是否要在换型号时保留话筒设置，请本人决定。
- 大幅拖动 Distance 时，延迟在约 30 ms 里滑到新值，相当于话筒在快速移动，会听到短暂的音高下滑或上扬（0→24 in 约 −4 个半音的瞬间偏移）。这是为了避免咔哒声而有意保留的；如果不想要，可以改为交叉淡化。待本人试听决定。
- 审查留下的三处小问题未改（改了要重跑矩阵）：手动编辑的等待在第 16 块静音块后的最后一次投递里刚送出的命令，理论上会被误当作被拒绝而不再等（审查认为现实中到不了；命令仍在引擎队列里，下一块音频照样应用）；Dual 在拖 B 的过程中被关掉时，拖动会在隐藏的标记上继续到松开；编辑器在拖动中被销毁时宿主手势不收尾（旋钮也有同样的既有问题）。
- 话筒名称（Dyn 57、Rbn 121、Cnd 87 等）按任务里给的写法使用，带有常见型号的数字但不含品牌名。如需改成更中性的名称请告知。
- 浏览器按名称排序（既有规则），所以 “02 1x12 Blkfce 64” 排在 “01 1x12 Twd 5E2” 前面。
