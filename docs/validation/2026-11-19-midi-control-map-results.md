# 第 3 步：MIDI 输入与 Control Map（2026-11-19）

路线图第 3 步（`docs/design/2026-11-19-product-target-roadmap.md`，取舍 4）。依据：

- 产品手册：9.4 表情踏板与 MIDI；Global Setup › 控制器与 MIDI；主栏 MIDI 按钮打开 Control Map。
- 开发者规范：参数地址、曲线与时序里的接管表；节拍、波形与 MIDI 速查里的 CC／PC 行。

只做了离线和假设备测试，没有在 Logic、Cubase 中运行，也没有连接真实 MIDI 设备。

## 先决定的事

- **Control Map 存在预设里，在所有 Scene 中都生效，Scene 关闭时也生效。**
  - 手册把“控制分配”列为预设内容。
  - 映射存在 `ControlDocument::bindings`，预设 schema 由 3 升到 4。
  - 旧文件读取时 Control Map 为空，声音不变。
- **插件按 MIDI 设置拆成三个目标。** JUCE 在编译期决定 MIDI 输入；对 AU 来说，打开 MIDI 还会把类型改成 aumf。

  | 目标 | 格式 | 身份 | MIDI |
  |---|---|---|---|
  | `bessel_plugin` | AU | `aufx Bssl Hnkl`，不变，供音频轨插入 | 不收 |
  | `bessel_vst` | VST3 | 与以前相同的两个 class ID | 收 |
  | `bessel_midi_au` | AU | `aumf Bsmc Hnkl`，“BESSEL Development MIDI” | 收；只暂存，不安装，供 Logic 试用 |

  新测试 `desktop_plugin_identity` 读取暂存包，检查上面三个身份。拆分前后 VST3 的 `moduleinfo.json` 逐行比较，class ID 相同。
- **取舍 4 尚未定。** aumf 在 Logic 里能否用于音频轨、能否和侧链 IN2 并存，要本人实测后再决定：继续用 aumf，还是改走宿主参数。宿主参数这条路这次没有做。

## 改动

### 核心

- **映射的编译方式**：
  - 每条映射编进每个 Scene；没有 Scene 时，编进一个 ID 为 "" 的隐藏 Scene。这个隐藏 Scene 没有自己的值，默认选中，快照里不出现。
  - 某个 Scene 自己的绑定已经占用的参数，不能再放进 Control Map。
  - 一条映射只指向一个参数，不能指向宏。
- **来源 ID**：`midi:*:<通道 1-16>:cc:<0-127>`，其中 `*` 表示任意端口，日后可换成端口名。函数是 `midiCcSourceId`／`midiCcKey`。
- **音频线程**：
  - `RealtimeEngine::process` 新增 `PhysicalEvent` 参数，位置为 CC 值 / 127，在宿主值之后、块开始时生效。
  - 每块的上限同宿主值；无效值和超出上限的事件计为 invalidEvents；不分配内存。
- **编辑器的同图编辑（sameRigEdit）**：
  - 允许增删 Control Map 映射。新映射立即接入；删掉映射后，参数回到存储值。
  - Scene 自己的绑定仍照原规则拒绝。
- **在旋钮上手动改值**：拿回 CC 正占用的参数，并以新值为锚点重新等待拾取（规范接管表：等待期间手动改值会更新锚点）。
- **Codec**：读写都按正在处理的预设 schema 排布字段。新增仅供测试的 `encodePresetAsSchema`／`encodeDawStateAsSchema`，写出旧 schema 的真实字节排布，版本测试改用它们，不再只改 schema 字段。
- **v3 样本**：`tests/fixtures/v3-state` 由 f0902ea（schema 3）写出，13 种模块各 4 个文件。新代码读取后，渲染与当时一致。

### 插件与编辑器

- **CC**：`processBlock` 直接读 MIDI 字节，SysEx 不再导致分配。每块内同一通道、同一 CC 只取最后一个值。Bank Select（CC 0／32）和通道模式消息（CC 120–127）既不映射，也不用于学习。恢复工程期间，CC 和宿主值一样先扣住。
- **学习（Learn）**：
  - 每个旋钮旁有 M 按钮，只在能收 MIDI 的处理器里显示。
  - 点 M 后，下一个 CC 就映射过去：范围为参数的全程，曲线为 1，拾取接管。
  - 再点一次或按 Esc 取消，原映射保留。
  - 已映射时按钮显示 “M<CC 号>”，点它删除映射。
  - 被宿主自动化占用的参数不能学习。
- **Control Map 面板**：主栏 MIDI 按钮打开面板，列出全部映射，每条都有 Remove。在 aufx 里打开时，面板会说明这一格式收不到 MIDI。
- **显示**：被 CC 带动的参数，旋钮和数值显示实际发声的值（`midiOwns`）。
- **映射编辑**：一律经 `requestEditorMidiMap` 走 `startGraphJob`，可以撤销。每次图编辑后，失去目标参数的映射（模块被删或换型号）会被删掉（`dropStaleMaps`），rig 仍能编译。
- **Program Change**：
  - PC n 调出预设库第 n+1 个位置（PC 0 对应 001）。空位或超过 120 时不动作，不绕回 001。
  - 由处理器拥有的线程执行，与编辑器是否打开无关。线程在 prepare 之后启动，prepare／release／销毁之前先 join。
  - 收到 PC 时才调用 `readEditorState`。调出预设后，在消息线程上每 100 ms 调用一次 `readEditorState`，共约 2 秒，让延迟和参数名报给宿主。处理器的 `alive` 标志防止在销毁后回调。
  - 放在消息线程上的原因：JUCE 的 AU 包装会自己转到消息线程，但 VST3 包装会在调用方线程上刷新参数标题，所以不能从工作线程调用。
  - PC 调出预设与在编辑器里加载预设相同：替换当前音色并清空撤销历史。目前没有开关，也不按通道过滤。

### Standalone

- Global Setup 新增 “MIDI input” 设备名。按 Enable audio 时才枚举并打开该设备，未找到就报错，不出声。
- MIDI 线程把 1–3 字节的消息放进固定的无锁队列，下一次音频回调交给 `processBlock`。队列满时丢弃并计数，不等待；每次 prepare 时清空。

## 审查修正

checker 子代理找到以下问题：

1. **SysEx 在音频线程上 malloc**：已复现。原因是构造了 `MidiMessage`。现在直接读字节。新测试在同一缓冲里放 SysEx 和 CC，检查 CC 仍生效。
2. **CC 接管后拖旋钮，请求被接受但不生效**：已复现。修法见上面“在旋钮上手动改值”，测试覆盖了“拖到 80 → CC 未越过时不动 → 越过后接管”。
3. **学习遇到长期拒绝时无限重试**：现在停止学习并给出提示。
4. **主机停止键发出的 CC 0／32／120–127 可能被学到**：现在已过滤。
5. **Standalone 队列的旧消息会在下次 Enable 时回放**：现在 prepare 时清空。
6. **恢复期间 CC 不受门控**：现在和宿主值一样扣住。
7. **没开编辑器时，用 PC 调出的预设不报延迟**：现在调出后，在消息线程上继续调用 `readEditorState` 约 2 秒。
8. **PC 测试按固定时间等待**：改为等待结果。
9. **Control Map 面板吞掉所有按键**：现在只处理 Esc。

此后又修正了以下几处（审查之后才改，未再经 checker 审查，已由矩阵覆盖）：

10. **在旋钮上拿回参数只适用于拾取和保持**：保持接管在下一次移动时重新接管。立即接管的映射在占用参数时仍拒绝旋钮编辑，与 Scene 自己的绑定相同，否则会一直失效。新测试 `control_map_manual_edit_with_hold_and_immediate` 覆盖。
11. **PC 调出预设后报给宿主的调用移到消息线程**：见上面 Program Change 一节。
12. **补测试**：
    - 存入预设库再调出，映射仍在；
    - 学习另一个旋钮时取消，原有映射不变。

以下怀疑项未能在本机证实，记为待验证：

- **VST3 在 Cubase 里很可能收不到 Program Change。**
  - VST3 没有给效果器的 PC 事件；JUCE 只会经 program 参数传入 PC，而本插件只报 1 个 program。
  - 如果改成报 120 个 program，宿主恢复工程时可能把 program 设回去，自动调出 001。所以本步不做，头文件和此处如实注明。
  - PC 目前只在 Standalone 和 aumf（宿主转发 MIDI 时）有效，这两处也待实测。
- CC 在 VST3 里走 JUCE 的 CC 仿真参数（2080 个隐藏参数），没有在 Cubase 里测过。

## 检查

- **核心测试**：`control_map_*`，共 9 条，覆盖：
  - 来源 ID 解析；
  - 无 Scene 时拾取越过锚点（没有恰好等于锚点的值也接管）；
  - 其他通道或 CC 不影响；
  - 断开后保留最后的值；
  - 立即接管；
  - 宿主槽占用时 CC 不生效；
  - Scene 切换后重新拾取，并且要真正越过锚点；
  - 与 Scene 自己的绑定冲突时拒绝，映射不能指向宏；
  - DAW 状态保存和恢复，恢复后断开，重连后按拾取规则；
  - schema 3 文件读作空映射，schema 3 不能写出映射；
  - 同图编辑增删映射；
  - 实时路径不分配；
  - 手动改值拿回参数（拾取、保持；立即接管时拒绝）。
- **桌面测试**：
  - `processor_midi_cc_moves_a_mapped_parameter`：
    - 经 `processBlock` 发 CC；学习计数；撤销；
    - 保存工程后在新实例恢复，不送音频也显示映射；
    - 存入预设库并在另一实例调出，映射仍在；
    - 删模块后映射一起删掉；
    - 旋钮拿回；SysEx 和过滤。
  - `processor_without_midi_input_ignores_cc`。
  - `processor_program_change_recalls_a_library_position`。
  - `editor_midi_learn_and_control_map`。
  - `editor_without_midi_input_has_no_learn`。
  - `standalone_midi_input_reaches_the_control_map_without_allocation`。
  - `desktop_plugin_identity`；VST3 格式测试加上 `acceptsMidi()` 检查。
- **`tools/validation/verify-desktop.py --presets desktop-macos-debug`**：
  - 在拆分插件目标之后运行；
  - configure、build、test 的退出码都是 0；
  - 证据目录在本机暂存目录 `verify-desktop-step3`，不进仓库。
- **矩阵**：见下方“矩阵”，日志在 `build/matrix-<配置>.log`。

## 矩阵

全部修正之后（包括审查后的第 10–12 条），8 个构建配置全部通过，日志在 `build/matrix-<配置>.log`：

- core debug／asan／tsan 各 31 个；
- desktop-macos-debug 44 个；
- desktop-amp debug／asan／tsan 各 48 个，打开了 `BESSEL_TEST_USER_ASSETS`，用本机素材，与前几步相同；
- desktop-amp-release 45 个。

说明：

- 第一轮重新配置时，`cmake --preset` 把 amp 构建的本机素材开关恢复成预设里的 OFF，所以只跑了 45 个，全部通过。之后重新打开开关再跑，得到上面的 48 个。
- TSan 的防闪烁测试这次通过了，但原因仍未诊断。

## 未做与待本人验证

- **尚未做**：
  - 多个 MIDI 端口和按端口区分；
  - 可编辑的 PC 映射表；
  - Bank Select 切换 120 以外的位置；
  - MIDI Clock；
  - 场景 MIDI 输出；
  - 表情踏板校准；
  - 映射的最小值、最大值和曲线编辑（目前固定为全程、曲线 1）；
  - 立即和移动接管的选择（目前固定为拾取）；
  - 删除模块时“保留旧目标标识，替换型号后由用户选择是否重新绑定”（目前直接删除）；
  - Standalone 的设备列表（MIDI 设备名仍要手填）。
- **待本人验证**：
  - Logic 里的 aumf 试验版：能放进哪种轨道的哪个槽位，能否同时用侧链，CC 和 PC 是否生效。据此定取舍 4。已安装的 aufx 版本没有任何 MIDI 功能。
  - 预设 schema 已升到 4：用这一版保存的预设和工程，已安装的旧版 AU 会整体拒绝打开。
  - Cubase 里 VST3 的 CC 映射和 PC。
  - Standalone 连接真实 MIDI 设备。
  - 原生窗口中 M 按钮和 Control Map 面板的外观。
