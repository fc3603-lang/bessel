# 2026-11-18 FM9 式网格连线：第二步（编辑命令）；电平统一的发现

方案：`docs/design/2026-11-17-grid-routing-plan.md`。本步只加编辑命令和处理器接口，**界面还没有加号**，用户在编辑器里还画不了线（第 3 步）。

## 编辑命令（纯函数，`graph_edit.hpp`）

- **`connectCable`**：画一根线。
  - 一端必须是格子；另一端可以是 IN／OUT 标记。
  - IN 取输入电平，OUT 取输出电平；没有输出电平时取输出本身，或输出前的单声道→立体声转换。
  - 目标为空时，在指定空格新建一个直通格，线落在它上面。
  - 同一根线重复、违反连线规则都会被拒绝，并说明原因。
- **`disconnectCable`**：删一根线。直通格不再有任何线时一并删除。
- **`removeKeepingCables`**：删除模块时它变成直通格，保留全部连线（FM9 的删除）；删除直通格时连同它的线一起删。
- **`replaceKeepingCables`**：新模块接管原模块的格子和全部连线；原模块的身份、素材和控制一并去掉。
- **`usesDrawnCables`／`cablesBroken`**：判断哪种 rig 遵守哪套规则（见 `development-rules.md`）。
  - 普通链照旧；
  - 用了连线的 rig，每次编辑后都必须仍符合规则；
  - Split／Merge rig 按旧规则。

## 处理器（`BesselProcessor`）

- 新的编辑类型 `connect`／`disconnect`，走 `startGraphJob`，计入撤销。IN／OUT 电平可以作为线的端点，但本身不能移动。
- **连线 rig 里**：
  - **删除**：能直接接通前后就接通，否则留一个直通格；直通格连同线一起删。
  - **替换**（含 Amp／Cab 文件模块）：保留连线；替换选择器自己的 "amp"／"cab" 时保留这个名字。
  - **插入、拖动、移动**：结果违反规则就拒绝，并说明原因。
  - **添加并联路径（Split／Merge）**：拒绝，提示改用画线。
- **文件选择器**的移除和添加，在连线 rig 里同样保留连线、检查规则。
- **加输出电平**：多根线进输出时，输出电平接收全部这些线，在那里求和。

## 规则的补充

从 IN 直通 OUT 的线沿 A 行走（IN／OUT 标记就在 A 行），所以只在 A 行为空时合法。原来写的是“只在整个网格为空时”。

## 测试（参考值按连线推出）

- `graph_edit_cables_are_drawn_and_removed_by_the_rules`：
  - 画第二路（经直通格），2 + 2 = 4 倍；再接到 OUT，4 + 2 = 6；
  - 从 IN 画线；
  - 拒绝的情况：重复、从右往左、目标格被占、沿行穿过模块、两个标记直接相连；
  - 断线以及直通格的清理；
  - 删除带两路线的模块后为 1 + 1 = 2，其控制一并去掉；
  - 删除直通格时连同它的线；
  - Split／Merge rig 被拒绝。
- `graph_edit_cables_from_in_and_to_out_on_a_fresh_rig`：
  - 新 rig 从 IN 画线，线从输入电平出发；
  - 到 OUT 的线不会落到输入电平上；
  - 有单声道→立体声转换时，线落在转换上；
  - A 行被占时，IN 直通 OUT 不合法。
- `editor_cables_are_drawn_summed_undone_and_kept`（经处理器、实际音频）：
  - 画线后求和，撤销／重做；
  - 违反规则时拒绝并给出原因；
  - 拖到左边被拒绝；
  - 替换和删除时保留连线；
  - 工程保存后重新打开，声音相同。
- `editor_cables_with_the_cab_picker_and_level_trims`：
  - 加输出电平后，多根线都进入它；
  - 连线 rig 上不能加 Split／Merge；
  - 用选择器移除 Cab 后，直通格保留两路线；
  - 删除直通格时连同它的线。

## 已知未做

- 界面：加号、画线、断链标记（第 3 步）。
- 直通格只剩一边连线（悬空）时不会自动清理，声音会断在那里；第 3 步在网格上标出断点。
- 普通链如果折到了下一行（不符合从左到右），不能画线，会提示原因；第 4 步再转换这类旧布局。
- 未测：恢复工程后不调用 `processBlock` 时的连线编辑；Scene 开启时的画线；单声道入、立体声出时经处理器的画线。

## 电平统一：发现了问题，没有改动，需要用户决定

原方案是 Drive 输出加 X dB、Amp 输入减 X dB。这样 Drive→Amp 不变，但没有 Drive 时吉他直接进 Amp 会变小 X dB，因为 Amp 不知道前面接的是什么。所以没有实施。

在吉他电平下实测（输入峰值 0.05，约 −26 dBFS；用户的 Deluxe Reverb.nam 和 Mesa 4x12 IR）：

| 链 | 峰值 |
| --- | --- |
| 干声 | −26 dB |
| 只有 Drive | −26 dB（设计如此：开和关一样响） |
| 只有 Amp | −9 dB |
| Amp → Cab | **+6 dB（超过满幅）** |
| 只有 Cab | −10 dB，RMS 比干声高 15 dB |
| Amp → Drive | −26 dB（Drive 的上限） |

- Amp 之后，Drive 的上限比 Amp 的输出低约 17 dB。
- 这个 IR 自带约 +15 dB 的增益。我们没有像 FM9 那样对 IR 做电平归一，所以正常顺序的输出已经超过满幅。
- 两者是不同的问题，分别由用户决定。

## 矩阵结果

core-debug／asan／tsan 各 31/31；desktop-amp-debug／asan／tsan 各 46/46；desktop-macos-debug 42/42；desktop-amp-release 43/43。经 `checker` 子代理审查；确认的问题（新 rig 无法从 IN 画线、选择器路径绕过连线规则、连线到 OUT 后加不了输出电平、连线 rig 上仍可加 Split／Merge、删除直通格时变成接通、替换后 amp 改名）均已修正并加测试。
