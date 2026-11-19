# 多路 I/O 第 2 步：Standalone 声卡通道对应与输入模块（2026-11-19）

路线图第 2 步（`docs/design/2026-11-19-product-target-roadmap.md`）。依据产品手册“Global Setup › 输入与输出”和效果设备 01“输入与输出”：

- Standalone 把 IN1–IN4／OUT1–OUT4 对应到声卡通道；
- 输入模块加声道模式和门限。

只用假后端／离线回调测试，未打开真实声卡。

## 改动

### 输入模块（01）：声道与门限

- **两个参数**：
  - `utility.input` 加 `channel`：Left／Right／Average／Stereo，默认 Stereo。
  - 加 `threshold`：dBFS，−90…−20，默认 −90 即关闭。
  - 两者都定义在 `effectParameters("utility.input")`，选项名在 `effectParameterChoices`。
- **关闭的表示**：沿用本仓库“范围最低端即关闭”的约定（Drive `low_cut`、Reverb `early` 同样如此），所以手册里单列的“关闭”就是 −90。
- **引擎读法**：
  - 输入端点不再由引擎直接复制通道，而是由端点自己的处理器读取。
  - 引擎交给它的是“它的通道和下一个通道”，对编辑器建的端点，这就是它的接口对。
- **声道模式**：
  - Left、Right：两边都取该侧。
  - Average：两侧平均。
  - Stereo：原样。单声道端点只有一个通道，此时取它自己的通道。
  - 主对为单声道时（插件的单声道轨，或 Standalone 的 Mono→Mono／Mono→Stereo），IN1 只有一个通道：Right 读到静音，Average 比原信号低 6 dB。要换声卡输入，在 Global Setup 里改 IN1 的起始通道。
- **门限**：
  - 峰值达到门限立即打开，低于门限后保持 50 ms 再关；启动 1 ms，释放 100 ms，都是固定值（`inputGate*` 常量）。
  - 立体声端点按两侧中较大的峰值判断。
- **默认值逐样本不变**：Stereo 且门限关闭时直接传原值，所以不升预设 schema，旧预设和工程不需要迁移。
  - 测试 `input_endpoint_defaults_pass_every_sample_unchanged` 覆盖单声道、立体声和侧链通道上的单声道端点。
  - 测试 `input_endpoint_gate_switched_off_after_closing_is_exact_again` 覆盖门开关之后重新关掉门限的情况。
  - 原有的旧样本渲染对照测试全部通过。
- **编辑器**：点 IN 标记时，dB 推子旁显示该端点的 Channel 和 Threshold 旋钮，经 `requestEditorParameter` 发给端点。端点不在 `EditorState::nodes` 里，参数挂在 `EditorInterface::parameters` 上。
- **Scene、自动化与保存**：这两个参数和其他模块参数一样，属于 Scene，也可以分配宿主自动化槽。测试 `editor_input_channel_and_threshold_survive_save_and_restore` 覆盖以下几点：
  - 两个 Scene 各有自己的 Channel；
  - 分配宿主槽后数值不变；
  - 保存后在新实例中恢复，在送音频之前，标记上就显示恢复的值，再次保存也不变；
  - 送音频后听到的是 Left。
  - 切 Scene 时 Channel 立即切换，没有交叉淡化。
  - 插件的 IN 标记也有这两个旋钮，插件的总线声明不变。
- **旧版本读新预设**：新版本编辑过的预设会在 Scene 里存入 `in/channel` 等数值。改动前的版本读到这样的预设时，控制编译会以“unknown parameter”整体拒绝，不会悄悄丢掉数值，所以不另升 schema。

### Standalone 处理器

- `BesselProcessor(Interfaces::standalone)` 额外声明 Aux（IN2）、In 3、In 4、Out 2–Out 4 总线。它们都是立体声并且始终启用，只有主对（IN1／OUT1）的宽度可变。
- 插件仍用 `BesselProcessor()`，总线不变。测试 `standalone_processor_has_every_pair_and_the_plugin_keeps_its_buses` 覆盖这一点。
- `BusLayout` 加 `extraInputPairs`、`extraOutputPairs`；可用性统一由 `interfaceAvailable(input, pair, layout)` 判断。Standalone 里四对 IN／OUT 都可画线。
- 主输出为单声道时，核心通道 1 指向主输出自己的通道（`mapBuses` 的 `spare`），因为此时没有端点写通道 1。
- 调音静音覆盖所有输出总线。

### 声卡通道对应（本机设置，不进预设）

- **设置**：`DeviceSettings::inputStarts`／`outputStarts` 给出每个逻辑对起始的声卡通道（从 0 起），−1 表示不接。
  - 主对的宽度沿用原来的 Mono→Mono／Mono→Stereo／Stereo→Stereo，其他对为立体声。
  - 默认 IN1、OUT1 接通道 1+2，其余不接，以免新预设的 OUT3 意外出声。
- **纯函数**（`src/desktop/device_session.cpp`）：
  - `requiredChannels` 算出要打开哪些声卡通道。
  - `routeChannels` 按设备实际打开的通道，建立“回调里的第几个通道”对应表，并列出多个 OUT 共用的输出。
- **JUCE 后端**：只打开需要的通道，打开后读回实际通道再建表；不一致就报错，不发声。
- **桥接回调**：
  - 先读完所有输入，再写任何输出，以适应原位设备。
  - 共用同一输出的几个 OUT 求和。
  - 没有逻辑对使用的声卡输出为静音。
  - 每个逻辑对各有峰值表。
  - 回调中不分配内存。
- **Global Setup**：
  - 设置面板加 IN1–IN4、OUT1–OUT4 八行，各选“Not connected”或起始声卡通道。
  - 音频开启后，每行显示峰值和声卡通道名，详情行列出共用的输出。
  - 只能在 Disable 后修改，再 Apply、Enable。
  - Enable 之前不打开设备，所以 Enable 前选的是通道号；`--verify-closed` 仍为 `{"deviceClosed":true}`。（2026-11-20 起，打开 Global Setup 时会列出本机设备名称供选择，但仍不打开设备。）

## 审查修正

checker 子代理没有找到阻塞问题。以下各项已修正：

1. **门限关闭后增益回不到 1**（已复现）：门开过再把门限设回 −90，增益停在 1 以下约 1e−6，输出永远被缩放。现在增益不再变化时直接落到目标值。新测试覆盖这一情况。
2. **增益和包络停在非正规数**：长时间关门后，增益和包络停在非正规浮点数。现在小于 1e−20 时置 0。
3. **调音静音只覆盖 OUT1**：Standalone 的 OUT2–OUT4 在调音时仍出声。现在覆盖全部输出总线。
4. **补测试**：新增门限关闭、立体声检测和新 `mapBuses` 的直接测试；文档改写“接口对”的说法。

此后又修正了 3 处：

5. **自动化后的显示值**：分配宿主槽后，IN 标记上的数值和模块一样显示宿主参数的当前值。
6. **补测试**：新增保存／恢复、Scene 和宿主槽的测试。
7. **Standalone 窗口尺寸**：从 1000×860 改回 1000×760。共用编辑器按 1000×760 缩放，860 会把它纵向拉长 13%；设置面板仍叠在编辑器下部。

以下各项记录在案，不改：

- Channel 属于 Scene，切换时没有淡化。
- 每个输入端点多占 2 个参数容量（上限 512）。
- 手工制作的预设可能把单声道端点放在奇数通道上，这时“下一个通道”属于下一对。

## 检查

- 新测试：
  - core `effects`：4 条输入模块测试，覆盖默认值、声道模式、门限开合、无分配；另有门限关闭和立体声检测各一条。
  - `host_contract_extra_pairs_layout_and_mapping`。
  - `standalone_routing_opens_only_the_channels_the_pairs_use`。
  - `standalone_routed_pairs_play_through_the_processor_without_allocation`：6 通道假设备，IN1 来自输入 5+6，IN2 和 IN3 来自 1+2，OUT1、OUT2 求和到输出 1+2，OUT3 到 5+6；含原位置换的一组。
  - `standalone_bridge_needs_the_standalone_processor`。
  - `standalone_processor_has_every_pair_and_the_plugin_keeps_its_buses`。
  - `editor_input_marker_sets_channel_mode_and_threshold`。
  - `editor_input_channel_and_threshold_survive_save_and_restore`。
- 改动的旧测试：
  - 效果目录测试只比较效果自己的参数，因为输入端点现在也有参数。
  - Standalone 桥接测试改用 Standalone 处理器。
  - 主总线宽度切换测试改用 Standalone 处理器，并检查额外输出为静音。
- 审查修正后重新构建并暂存（`bessel_desktop_stage`，desktop-macos-debug），对暂存目录里的 `BESSEL Development.app` 运行 `--verify-closed`，结果为 `{"deviceClosed":true,"streaming":false}`。可执行文件 SHA-256 前 16 位为 `ab1f9439e0eb7281`。
- 矩阵结果见下方“矩阵”。

## 矩阵

全部修正之后，8 个构建配置的结果（日志在 `build/matrix-<配置>.log`）：

- 7 个全部通过：core debug／asan／tsan 各 31 个，desktop-amp debug／asan 各 47 个，desktop-macos-debug 43 个，desktop-amp-release 44 个。
- desktop-amp-tsan 47 个中失败 1 个，两轮都是防闪烁测试 `editor_busy_moments_do_not_flicker_controls_off` 的 `flickers == 0`，TSan 都没有报告数据竞争。
  - **为何判断与本次改动无关**：
    - 这个测试选中的是 Drive 模块，只统计 Drive 按钮和 MODEL 选择器是否保持可用；
    - 没有选中 IN 标记，也不涉及新的 Channel／Threshold 旋钮或 `knobShift_`；
    - 同一行在第 1a、1b 步也失败过。
  - 按路线图的约定，没有用重跑让它通过；原因仍待单独诊断。

## 与手册不同或尚未做的

- **输出电平**：手册为 −60…+12 dB，现有电平推子为 −60…+24 dB。改范围需要迁移，本步不改，留给第 12 步 Global Setup 时一并决定。
- **尚未做**：输入源选择（插件固定为宿主总线，Standalone 固定为所选设备）、设备列表、按持久标识关联、离线设备、输入校准、监听补偿 EQ、每路静音、时钟源、设置跨启动保存。这些属于第 12 步。
- **设备名**：仍是手填文本；声卡通道名只在 Enable 之后显示。
- **待本人验证**（真实声卡测试时，主对设为 Stereo to Stereo）：
  - 真实声卡上各 IN／OUT 的对应是否正确；
  - 共用输出时是否叠加；
  - 只向右路送信号时，Left／Right／Stereo 能否区分；
  - 最轻的拨弦能否打开门；
  - 原生窗口中八行设置的外观。
- 已知问题仍在：TSan 版的防闪烁测试偶发失败，未单独诊断。
