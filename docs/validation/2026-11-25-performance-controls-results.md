# 第 11 步：演奏控制（2026-11-25）

路线图第 11 步（`docs/design/2026-11-19-product-target-roadmap.md`）包括：

- 模块 Channel（A–D）；
- Scene Ignore 与 Scene Revert；
- Modifier（LFO、包络跟随、步进序列器）；
- 宏；
- 踏板接管；
- 场景 MIDI（33）。

都已实现。只做了离线测试和组件测试，没有在原生窗口、Logic、Cubase 里操作，也没有用实际控制器和 MIDI 接收设备。Scene Revert 默认关闭，本人已于 11-25 决定按现状采用，见下文。

提交：`f1739b3` 至本文所在提交，在 `feature/generic-graph` 上。

## 先留的样本

- 改动 Scene 之前，先录了 `tests/fixtures/v6-scenes`（schema 6，四个 Scene，Hold 接管的 Control Map 和宿主槽）。
- 之后每次改动，这些样本和所有旧样本的渲染都不变；schema 6 文件打开时标记为已迁移，Revert 关、没有 Channel 和 Ignore。

## 文档格式（schema 7）

schema 7 在本步内新增、尚未发布，本步中途直接扩充过（加入场景 MIDI 和重发设置），并改正了 `sceneRevert` 的默认值。核对过本机没有 schema 7 的数据：

- 已安装的只有 `~/Library/Audio/Plug-Ins/Components/BESSEL Development.component`，日期 11-19，早于 schema 7（`9f92bf8`，11-22）；没有安装 VST3；
- 记住的预设库（`~/Documents`）里五个预设文件都早于 11-22；
- 仓库里没有 schema 7 的样本。

新增内容：

- `ChannelSet`（每个模块 2–4 个 Channel 的值和所选 Channel）、Scene 的 Channel 选择；
- `sceneIgnore`、`sceneRevert`；
- `ModifierDefinition`；
- Control Map 条目可以指向宏；
- Scene 的 MIDI 消息（最多 16 条）和 `sceneMidiResend`。

写成 schema 6 及以下时，带有任何一项都会被拒绝。

## Channel 与 Scene Ignore

- 取值顺序：Scene 自己的值 > 所选 Channel 的值 > 基础值。旁通、按钮和曲线参数不进 Channel。
- 打开 Channel 时，Channel k 取 Scene k 当时的值，Scene k 选 Channel k，所以声音不变；关闭时每个 Scene 保留它所选 Channel 的值（该 Channel 没有的值取它当时用的基础值），未准备时也一样。
- Scene Ignore 的模块在所有 Scene 里取基础值；设为 Ignore 时保留当时的声音，带 Channel 的模块把当时所用的 Channel 作为基础 Channel。
- 第一次审查找到 10 个问题，已全部修正（`5304f67`、`87d4196`），主要是：
  - 删除模块后，Channel 和 Ignore 留在文档里，被同 ID 的新模块继承；
  - 设为 Ignore 会换 Channel；
  - Ignore／Channel 编辑会覆盖踏板正在保持的值；
  - Channel 切换后等待中的拾取锚点没有更新；
  - Scene 拾取绑定的可达性检查看的是不用的 Scene 值；
  - 未准备时关闭 Channel 丢失编辑；
  - 撤销到打开 Channel 之前报错。

## 踏板接管与 Control Map 范围

- 按开发者规范的接管表测了四种情况：立即、拾取（越过即接管，无需正好等于）、保持（真正移动才接管）、断开（保留最后值，重连后重新按规则接管）。
- Control Map 窗口每行有 Min／Max／Curve 三个输入框：
  - Min 大于 Max 时反向；
  - 在同一行的三个框之间切换不提交，离开该行或按 Return 才提交，所以可以经过 Min＝Max 的中间状态；
  - 数字按严格格式解析，与系统区域设置无关；
  - 离散参数只接受整数，曲线范围 0–64，与运行时一致。

## 宏

- 一个宏同时移动多个参数，每个目标有自己的两端和曲线；宏可以放进 Control Map，由一个 CC 控制，在每个 Scene 中生效。
- 宏的旋钮手动移动时，任一目标被宿主自动化占用就整笔拒绝。
- 一个参数最多属于一个宏，且不能同时单独映射、被宿主占用或被 Modifier 移动。
- 模块删除后没有目标的宏连同它的映射一起删除。
- 接受前检查绑定预算：Control Map 的条目在每个 Scene 里各算一次，例如 40 个目标的宏在四个 Scene 下超出 128，会被直接拒绝。
- 原生预设可以保存和加载宏（Stomp 仍不行）。

## Modifier

- LFO（正弦、三角、方波、锯齿、每周期取样保持）、步进序列器（1–16 步）、包络跟随；速率用 Hz，或按延迟的六种音符时值跟随宿主速度；阻尼平滑输出。
- 与宿主分块无关：按从流开始计数的 32 帧网格推进，引擎在块内的网格点上插入事件，与宿主事件按偏移合并。32、512、100 帧分块渲染的结果相同（误差小于 1e-6），没有无效事件。
- 不写存储值：Modifier 的值叠加在运行时的有效值上，基础值、Scene 值、Channel 值不变；旋钮编辑照常保存，Modifier 去掉后听到；宿主槽优先。
- 目标必须是模块会平滑的数值参数，最多 16 个；与 MIDI 映射、宏、宿主槽、Stomp、Scene 绑定、其他 Modifier 互斥。
- 同一 rig 的编辑若不改时序，Modifier 的时钟继续走，不重新开始。
- 包络跟随听主输入（通道 0–1）的峰值：-60 dB 为 0，0 dB 为 1，加灵敏度后按起音／释音变化。
- 音频线程不分配内存。
- 审查找到并已修正（`9f6ddc2`）：宿主事件可能被写出事件缓冲之外（ASan 复现）；包络听到了侧链。开发中还修正了阻尼系数对无符号数取负导致的 NaN。

## 场景 MIDI（33）

- 每个 Scene 可有最多 16 条 PC／CC 消息，进入该 Scene 时按顺序写在下一个宿主块输出 MIDI 的第 0 帧。
- 加载 rig 不发送；重选当前 Scene 只在“重发”打开时发送。
- 宿主不送音频时进入的 Scene 不发送，之后也不补发（空闲应用、prepare 预滚、离线恢复都丢弃）。
- 收到的 MIDI 不转发：空块、抢不到回调和宿主旁通时都清空输出。
- VST3 和 aumf 试验版声明 MIDI 输出；aufx AU 仍是 `aufx Bssl Hnkl`、不收发 MIDI（已在构建出的包里核对）。
- 审查找到并已修正（`b557a4f`）：Scene 命令与 rig 编辑落在同一块时消息丢失；空块和旁通时把输入 MIDI 转发出去。
- 独立版的 MIDI 输出端口：11-25 补做（`d43662b`），见下文“补做”。

## Scene Revert

- 手册的说法是“Revert 决定返回场景时恢复保存值还是继续临时编辑”。之前的实现一直是“继续临时编辑”，而 schema 7 的默认值和 schema 6 的迁移把它叫做“Revert 开”，与手册相反，本步已改正：默认关，旧文件打开为关。
- 打开后，离开或重选一个 Scene 会丢掉进入以来在其中做的编辑（Scene 值和 Channel 选择）；Channel 自身的值由所有用它的 Scene 共享，不在此列。中途的 rig 编辑不改变“进入时的样子”。
- 未准备音频时没有“进入”Scene，因此不还原。
- 现在的含义有两个后果：
  - 保存工程或预设时，Scene 里的临时编辑会一起保存；重新打开（或重新 prepare）后，它们就是“进入时的样子”，不再还原；
  - 撤销 Revert 开关时重新记录“进入时的样子”，撤销之前的临时编辑会保留。
- 审查找到并已修正：Revert 开时在 Scene 中关闭 Channel，回来后变成该 Scene 不用的旧值。
- 本人 11-25 决定：按现状采用，默认关；“保存值”指进入该 Scene 时的样子，不是最近一次保存的预设。

## 编辑器

全部在 MIDI > Control Map 窗口中，窗口内容可以滚动：

- MIDI 映射（接管方式、Min／Max／Curve、删除）；
- 宏（旋钮、M 学习、删除、目标及范围、添加参数、新建宏）；
- Modifier（类型、LFO 形状、时值、按类型显示的设置、目标及范围、添加参数、新建）；
- 当前 Scene 的场景 MIDI（添加 PC／CC、通道／编号／值、删除、重发）和 Scene Revert 开关。

检查器中每个有 Channel 的模块显示 A–D 按钮和 Scene Ignore 开关。

## 矩阵

每个切片都由 checker 子代理审查，审查确认的问题都已修正并补了测试。最后一次修正之后（`a23d905`），8 个构建配置全部通过，日志在 `build/matrix-<配置>.log`：

- core debug／asan／tsan 各 31 个；
- desktop-macos-debug 44 个；
- desktop-amp debug／asan／tsan 各 48 个，用本机素材；
- desktop-amp-release 45 个。

## 限制与行为变化

- Modifier 的时钟从音频流开始计数，每次 `prepareToPlay` 重新开始；按音符时值的 LFO 和序列器不对齐歌曲位置，从不同位置开始导出的结果不同。
- 一个块超过预留的网格点（准备的块长超过 4096 帧，或宿主送来的块比准备的长）且目标很多时，Modifier 在块的后段保持不动，这时与分块无关的说法不成立。
- Modifier 运行时，渲染按不超过 32 帧分段；CPU 开销见下文“补做”。
- 用同一 ID 的模块替换时，原模块的 MIDI 映射一并删除（模块的映射随模块走）。
- Channel 切换会让等待中的 Hold 绑定跟随新 Channel 的值。
- 宏的 MIDI 映射为 Immediate 并正在占用目标时，宏旋钮不动，也没有提示。
- 有几项新测试没有在去掉修正的代码上确认会失败：未准备时关闭 Channel、未准备时设 Ignore、侧链与包络、编辑与待发场景 MIDI 同块（溢出测试已在旧代码上用 ASan 确认会失败）。

## 未做与待本人验证

- **尚未做**：无（三项已于 11-25 补做，见下文）。

## 补做（11-25）

- **独立版的 MIDI 输出端口**（`d43662b`）：
  - Global Setup 填 MIDI 输出设备名，Enable 时打开；
  - 音频线程把 `processBlock` 留在 MIDI 缓冲里的消息（只有场景 MIDI，收到的 MIDI 已被清掉）写进固定大小的队列，由后端自己的线程发出；
  - 停止时先停设备，再停并 join 发送线程；开始时丢掉上次剩下的消息；
  - 输出与输入同名时（同一接口的两个口很常见）不拒绝，详情行提示：设备若回送输入，场景的 PC 会回来变成换预设。
- **宏映射的接管方式**（`33ac896`）：Control Map 窗口每个宏一行有 Immediate／Pickup／Hold 选择；学习时先用 Pickup。
- **Modifier 的 CPU**（`eaf02db`，工具 `bessel_modifier_bench`）：
  - 测法：Release 构建，Apple M1 Max，16 个 Gain 串联，48 kHz、128 帧一块、60 秒；
  - 结果（每块，两次一致）：

    | 情况 | 每块耗时 |
    | --- | --- |
    | 没有 Modifier | 约 12.3–12.7 µs |
    | 一个 LFO 移动全部 16 个 | 约 19.7 µs |
    | 一个序列器移动全部 16 个 | 约 17.1 µs |

  - 即一个满 16 目标的 Modifier 每块多约 5–7 µs，约占 128 帧时间（2667 µs）的 0.2–0.3%；
  - 这是测量记录，不是 ctest 里的断言；没有在 x86 或宿主里测。
- **待本人验证**（见 `tests/host/standalone.md`）：
  - 在原生窗口中用 Tab、Esc、Return 编辑范围和设置；
  - 用实际表情踏板走 Min／Max／Curve 和宏；
  - Logic／Cubase 中的 MIDI 输出路由，用 MIDI 监视器核对场景 MIDI 的通道、数据、顺序和重发；
  - 在 Cubase 中打开本步之前保存、且没有 MIDI 输出总线的工程；
  - Modifier 和包络跟随的听感。
