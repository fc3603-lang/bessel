# 2026-11-14 第二轮 Logic 反馈：电平移入 IN／OUT、Drive 型号选择、Replace 菜单

基于提交 `e67bf21` 之后的工作树。

## 用户反馈（原话要点）

1. Utility Gain 直接放到最左边的 IN 圆圈里调，不要占用一个模块；OUT 圆圈也可以调输出增益。
2. Gain 旋钮往左往右都是调大，正中间 0 反而没有声音。
3. 默认的 Gain 非常容易在 Stereo Out 推子触发红色 clip。
4. Drive 模块改成在下面参数栏选择过载或失真的单块，不要放在最外面的一级菜单里。
5. 右键点模块的 “Replace with” 不工作：菜单弹出来了，点里面的其他模块没有反应。

## 一、电平移入 IN／OUT 圆圈，分贝刻度

### 原因

原来的 Gain 旋钮直接显示线性倍数 −16…16：0 在正中（静音），向左是反相放大、向右是放大，所以“两边都变大、中间没声”；满程 ±16 倍（+24 dB）在很短的行程里，稍一动就过载。默认值本身是 1 倍（0 dB，不改变电平）。

### 做法

- **不上网格的模块**（核心，`graph_edit.hpp`）：`offGridSlot`／`isOffGridNode`。这样的模块仍在信号链和 `signalOrder()` 里，有参数，但不占格子、不参与按格子排序（它是串联段的边界）、不能被 place。
- **输入电平**：仍是 `g`（`utility.gain`，Host Slot 001 驱动），显示在 IN 圆圈里。旧文档里给它的格子被忽略；若旧工程把它拖到了链路中间，仍能打开且声音不变，下一次链路编辑时把它移到主输入之后（`inputLevelFirst`）。
- **输出电平**：新节点 `level`（`utility.gain`），位于主输出（及单声道转立体声适配）之前。第一次点 OUT 圆圈时才加入（`requestEditorOutputLevel`，不进撤销历史，加入时为 0 dB 不改变声音）；之后的链路编辑与撤销都保留它及其数值，避免音量跳变。它是普通模块参数，所以属于 Scene。
- 两者都不能被移动、交换、替换、分叉或删除，也不能在输出电平之后插入模块。
- **分贝旋钮**（编辑器）：−60…+24 dB，0 dB 为不变，最底端为静音（显示 −inf dB），双击回 0 dB；任何位置都是非负增益。圆圈下方显示当前 dB 值。检查器标题为 “Input Level”／“Output Level”，状态行的 Requested／Applied 也改为 dB。
- IN／OUT 圆圈就是这两个模块的按钮（可键盘聚焦、点击选中），没有右键菜单、拖动和双击旁路。Move 按钮只在网格模块之间交换。

### 没有改的

- 宿主参数 001 仍是线性 −16…16 的归一化映射，名称仍为 “Host Slot 001”，文字仍是 0…1：改它会破坏已保存的自动化数据和“参数文字往返保持增益”的既有约定（`juce_processor_parameter_text_round_trip_preserves_gain`）。**在 Logic 的控制视图或自动化里直接拉这个参数，仍是“中间静音、两边变大”。**
- 分贝旋钮不能设负的（反相）增益；旧工程里已有的负增益按其绝对值显示，动一下旋钮就变成同相。
- 默认值仍是 0 dB。没有自动限幅或电平匹配：接入高输出的 NAM 模型后是否过载取决于模型本身，现在可以用 OUT 电平压下来。

## 二、Drive 型号在参数栏里选

- 添加菜单里 Drive 只剩一项（加入的是 Overdrive）；检查器里出现 MODEL 下拉框，列出 Drive 类的四个型号（Overdrive、Mid Boost Overdrive、Hard Clip Distortion、Fuzz）。
- 选另一个型号＝在原格子、原链路位置上替换模块（走已有的 `replace` 图编辑），并保持选中。各型号参数不同，**换型号后从该型号自己的默认值开始**，原型号的旋钮值和自动化不保留。这一步可撤销。
- 只对 Drive 类这样做（`isModelFamily`）；其他类别在添加菜单里仍逐项列出。

## 三、Replace 菜单

- 处理器的替换逻辑用全部 14 种无文件模块类型逐个互换（已准备 44.1 kHz 与未准备）都被接受且结果正确，说明问题不在处理器。
- 推断是 **JUCE 弹出菜单的嵌套子菜单在 Logic 里不回传选择**（平铺的添加菜单在 Logic 里是好的）。改为：右键菜单里是普通项 “Replace with...”，点击后再弹出一个平铺菜单。
- **这是按推断做的规避，没有在 Logic 中复现原因，也没有确认修好。** 若仍无反应，需要记录点击后底部状态行显示的文字。

## 测试

- 核心 31 项不变并通过（`offGridSlot` 对没有该标记的文档无影响）。
- 新增：
  - `editor_levels_sit_in_the_markers_in_decibels`：IN 默认选中、旋钮 −60…24 dB；−6.02 dB → 冲激 0.5、宿主参数为 (0.5＋16)/32；−60 dB → 0；用真实鼠标事件点 OUT 后加入 `level`（不占格子、无撤销步、声音不变）；＋6.02 dB → 1.0；模块加在两者之间；对 `g`／`level` 的移动、交换、放置、分叉、删除及在 `level` 之后插入全部被拒；撤销到底后 `level` 与其数值仍在；输出电平随 Scene 变化；工程重开一致。
  - `editor_older_rig_with_gain_mid_chain_opens_and_is_tidied_by_the_next_edit`：`g` 在链路中间且带格子的旧文档能打开（`g` 不占格子），下一次编辑后顺序为 g、delay、eq。
  - `editor_drive_model_is_chosen_in_the_inspector`：下拉框只在 Drive 模块上出现、四项与目录一致；依次选四个型号，每次都在同一格子、同一链路位置得到对应类型并保持选中。
- 按新行为改写的旧测试：`editor_test.cpp`（旋钮改用 dB 取值、标题）、`editor_routing_test.cpp`（交换对象由 `g` 改为网格上的增益模块，并断言 `g` 不可移动）、`editor_effects_test.cpp` 与 `editor_assets_test.cpp` 中涉及 `g` 的格子、顺序与连线数的断言、`editor_snapshot_test.cpp` 的场景。
- 离屏图（`editor_snapshot`）仅用于目视布局，不是验收证据。

矩阵结果见文末。

## 未验证

- 没有在 Logic 中操作或听音：IN／OUT 点击、分贝旋钮手感、MODEL 下拉框（它也是弹出菜单，但不是嵌套子菜单）、新的 Replace 菜单。
- 右键菜单与下拉框的真实弹出交互无法离屏测试，测试覆盖的是它们调用的同一入口。

## 矩阵结果

core-debug／asan／tsan 各 31/31；desktop-amp-debug／asan／tsan 各 46/46；desktop-macos-debug 42/42；desktop-amp-release 43/43。AU 探针 PASS，`auval -v aufx Bssl Hnkl` SUCCEEDED，已覆盖安装到用户授权的组件目录。
