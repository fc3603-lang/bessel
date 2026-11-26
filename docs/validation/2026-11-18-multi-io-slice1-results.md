# 多路 I/O 第 1 步：每行一个 IN／OUT（2026-11-18）

用户已批准的方案：网格每一行左右各有一个 IN 和 OUT（IN1–IN4、OUT1–OUT4），每个都有自己的电平，宿主参数 001 仍是 IN1 的电平。插件里 IN1 是主输入，IN2 是已声明的侧链 Aux，OUT1 是主输出；其余接口在插件里显示为不可用。Standalone 把每一路对应到声卡的一对通道，这部分是第 2 步，尚未实现。

## 改动

- **接口对**：第 n 对（从 0 起）是接口通道 2n、2n+1，显示为第 n 行旁的 IN n+1／OUT n+1。第 0 对是主总线。
  - 额外接口的端点叫 `in2`–`in4`／`out2`–`out4`，电平叫 `level_in2`…／`level_out2`…，单声道进、立体声出时的转换器叫 `convert2`…（`interfaceEndpointId`、`interfaceAdaptorId`、`interfaceLevelId`）。
  - 电平和 `g`／`level` 一样不上网格，不可移动、交换、替换或删除。
- **引擎宽度**：DeviceProfile 改为 8 进 8 出，ProcessSpec.maxChannels 由 4 改为 8。只多分配了一块 8 × 最大块长的输入暂存。宿主没有的输入读到静音，宿主没有的输出不写。
- **加载**：`checkInterfaces` 对主总线（通道 0–1）保持原规则：端点不能超出宿主的主总线宽度，比总线宽的显式 rig 照旧被拒绝。额外的接口对只要求在 8 个接口通道之内。宿主不提供的额外接口不再导致加载失败，所以 Standalone 做的、用到 OUT3 的预设在 Logic 里也能打开。侧链没打开时，IN2 读到静音。
- **画线**：
  - 编辑器发出的连线命令如果指向还不存在的 `in2`–`in4`／`out2`–`out4`，处理器先加上端点和电平（`addInterface`）；指向插件里不可用的接口时拒绝，并说明原因。
  - 每次连线编辑后，没有任何线在用的额外接口会连同电平、电平的数值和自动化槽一起删掉（`dropIdleInterfaces`）。
  - 都走 `startGraphJob`，计入撤销。
- **连线规则**：
  - 从网格前直连网格后的线沿**它的 IN 所在的行**走，那一行必须为空（以前固定为 A 行）。
  - `connectCable` 会把网格外那一端的标记所在行加入候选行（`markerRow`）。
  - `adaptMainBus` 给每个输出各配一个转换器；没有任何线接入的额外输出不加转换器。
- **界面**：
  - 4 行各画 IN／OUT 标记：在用的实心，空闲的空心，插件里不可用的变淡。
  - 点一个可用但还没用的标记，就从它开始画线（IN 往外，OUT 往里），处理器同时加上接口。
  - 点不可用的标记，会提示该接口在插件里没有声音。
  - 已有的电平显示在标记里，点标记选中电平，用检查器的 dB 推子调。
  - 按钮文字改为 IN1／OUT1 等。

## 审查修正

checker 子代理找到 4 个问题，都已修正：

1. 第一版 `checkInterfaces` 把主总线也改成“宽度必须正好等于总线”，因此单声道进的工程在立体声轨上会无声。现在主总线恢复原规则，原有的“显式 rig 比总线宽就拒绝”的 3 个测试照旧通过。新测试 `juce_processor_narrower_main_bus_rig_still_plays` 覆盖单声道 rig 在立体声总线上能播放。
2. 编辑器不能编辑的 rig 上，IN1／OUT1 被画成不可用，点了还提示“没有声音”。现在可用标志总是填写，第 0 对也不再弹这个提示。
3. 以前只在连线命令后清理不再用的额外接口；删模块或删直通格后，IN2 和它的电平会留在 rig 里。现在每次图编辑之后都清理。
4. 恢复的工程里如果 IN3 没有电平（直接接在别处），就无法从它画线。现在画线时先给它补上电平，新测试覆盖这一点。

## 检查

- 新测试 `editor_extra_inputs_and_outputs_follow_the_rows`（desktop_editor_effects）用真实处理器和编辑器，主总线加立体声 Aux，覆盖：
  - 从 IN2 经模块画到 OUT，侧链按模块增益叠加到主输出上；
  - IN2 自己的电平生效；
  - 线只有横竖两种，并且从 B 行标记出发；
  - 保存后在新实例中恢复；
  - OUT2、IN3 拒绝新线；
  - 同一手势删线后 IN2 和它的电平一起消失；
  - 用到 OUT2 和 IN3 的工程能打开，OUT1 声音不变；
  - 关闭侧链后，用到 IN2 的工程仍能准备，主声音不变。
- 新测试 `graph_edit_extra_interfaces_use_their_rows`（core_graph_edit）覆盖：
  - `markerRow`；
  - IN2 直通 OUT2 在 B 行铺 12 个直通格；
  - B 行被占时改走 A 行；
  - 单声道进、立体声出时每个输出各配一个转换器，改回来时都去掉。
- 两条旧测试只改了文字：拒绝原因从“row A”改为“its IN's row”，按钮文字从 IN／OUT 改为 IN1／OUT1。
- 构建矩阵结果见下方“矩阵”。

## 矩阵

修正后，8 个构建配置全部通过：core debug／asan／tsan 各 31 个，desktop-amp debug／asan／tsan 各 46 个，desktop-macos-debug 42 个，Release 43 个。上一轮在 TSan 版偶发失败的防闪烁测试（`editor_busy_moments_do_not_flicker_controls_off`），这次也通过了，但它的原因还没解决。

## 未验证

- 没在 Logic 和 Cubase 里试过：选择侧链来源后 IN2 是否真的收到声音、标记的点击和画线、四行标记的外观。
- 单声道侧链只送左声道。IN2 是立体声端点时右声道为静音；是否要把单声道复制到两边，还没有决定。
- Standalone 还不能使用 IN2–IN4／OUT2–OUT4（第 2 步：声卡通道对应、Global Setup，并且不能改变插件向宿主声明的总线）。
