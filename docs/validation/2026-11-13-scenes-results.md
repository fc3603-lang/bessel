# 2026-11-13 Scene（第一版）

基于提交 `5362fb7` 之后的工作树。语义由本人决定：**一个 Scene 同时记各模块的开关和旋钮数值**。

## 行为

- 四个 Scene（界面 “SCENE 1–4”）。每个 Scene 对每个模块参数（旋钮、选项、旁路）都有自己的值；在哪个 Scene 里改，就只改那个 Scene。
- 默认没有 Scene。第一次选择 1 以外的 Scene 时开启：四个 Scene 都从当时的声音复制而来。开启之后不会再关闭。
- 切换 Scene 是一条控制命令，不重建链路，不清延迟／混响的尾音（核心 M3 已有的 `scene` 命令）。
- 链路（有哪些模块、怎么连）是所有 Scene 共用的。新加的模块以其起始值出现在每个 Scene 里；删除模块同时删掉它在各 Scene 的值，撤销删除会把这些值带回来。
- 已分配宿主自动化的参数由宿主驱动，不随 Scene 变（核心规则：Host 占用优先）。释放自动化时当前值写入当前 Scene。
- 主增益（Utility Gain，固定在 Host Slot 001）因此**不属于 Scene**。
- 工程保存与预设库都带上全部 Scene，并在保存时所在的 Scene 打开。

## 实现

- 核心没有改动：用的是 `ControlDocument::scenes`（每个 Scene 的显式值）、`defaultScene` 和 `ControlCommandKind::scene`。手动编辑落在“当前 Scene 有显式值则改它，否则改 base”——因为每个 Scene 对每个参数都有显式值，所以编辑总是落在当前 Scene。
- 处理器（`BesselProcessor.cpp`）：
  - `requestEditorScene(index, token)`：未开启时经 `startGraphJob` 做一次 same-Rig 编辑加入四个 Scene（不记入撤销历史），应用后由 `readEditorState` 补发选择命令；已开启时只投递 `scene` 命令；未准备时改配置文档的 `defaultScene`。
  - `completeScenes`：每次图编辑后保证每个 Scene 对现有每个可编辑参数恰有一个值。撤销到开启 Scene 之前的历史条目时保留当前的 Scene（核心拒绝移除可能在用的 Scene）。
  - `inspectRig(…, scene)`：显示值取当前 Scene；`currentPreset` 在把已应用帧折叠为预设时把 `defaultScene` 设为当时的 Scene；`storeValue` 让未准备状态下的编辑写入当前 Scene。
  - `nativeControls`：接受“没有 Scene”或“恰好这四个、无绑定”的文档；带 macro、Stomp 或其他 Scene 集合的文档仍视为不支持。
- 编辑器：四个按钮（组件 ID `scene1`…`scene4`），当前的高亮；`requestScene`。提示文字缩短以腾出位置。

## 测试

- `editor_scenes_keep_their_own_switches_and_knobs`（处理器级；电平由“2 ms、无反馈的延迟，第 96 帧回声＝mix”读出）：开启前后声音不变；在 Scene 2 把 mix 改为 0.75、在 Scene 1 打开旁路，来回切换各得 0.75／0／0.25；切换不改变图 generation；在 Scene 2 新增增益模块并设为 2 → 1.5，Scene 3 为 0.25、Scene 1 仍旁路；自动化期间宿主值跨 Scene 生效，释放后值留在当前 Scene；删除模块再撤销恢复其各 Scene 的值；撤销到底、重做到底全程 Scene 保持开启且无错误；工程在未准备（不送音频）与已准备两种情况下重开，Scene 与各值一致，未准备时也能切换和编辑；预设库保存后在已准备／未准备的新实例里读回，处于保存时的 Scene。
- `editor_scene_buttons_select_and_knobs_follow`：四个按钮可见可用，恰有一个高亮；点击切换；检查器旋钮随 Scene 显示 0.3／0.8。
- 离屏图 `11-scenes`（`editor_snapshot`，手动运行）仅用于目视布局，不是验收证据。

矩阵结果见文末。

## 未验证与限制

- **没有在 Logic 中操作或听音。** 切换时是否有可闻的咔哒（旁路走 64 帧交叉淡化，延迟时间走抽头交叉淡化，其余旋钮按各自平滑）没有听过。
- 没有“把这次改动应用到所有 Scene”、复制 Scene、重命名 Scene、关闭 Scene 的操作；Scene 数固定为 4（核心上限 8）。
- 没有用 MIDI／宿主参数切换 Scene 的入口，只能点按钮。
- 开启 Scene 是一次链路重建（与添加模块同类），之后的切换才是无重建的。
- 参数总数受控制程序默认上限 64 约束（与 Scene 无关的既有限制）；Scene 数 × 参数数的状态在准备期分配。
- 撤销不回退 Scene 内的数值编辑，也不回退“开启 Scene”。
- 此前版本保存的工程没有 Scene，打开后行为不变；本版本带 Scene 的工程在旧版本插件里会被判为不支持的文档。

## 矩阵结果

core-debug／asan／tsan 各 31/31；desktop-amp-debug／asan／tsan 各 46/46；desktop-macos-debug 42/42；desktop-amp-release 43/43。AU 探针 PASS，`auval -v aufx Bssl Hnkl` SUCCEEDED，已覆盖安装到用户授权的组件目录。
