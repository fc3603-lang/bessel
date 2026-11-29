# Split／Merge 点（2026-11-28，本人反馈）

基线：`9bd4beb` 加 11-27 未提交改动（已装进 Logic 的那版，差异另存在 `build/patches/2026-11-28-installed-8850acb7.patch`）。

## 要求

本人截图（一行主路径 IN 1 → 模块 → OUT 1/2，上一行并联一条路径；模块之间每个间隙一个点，灰点是 Split／Merge）及三条规则：

1. 拖动输入后面的 Split 点，或输出前面的 Merge 点，把这条路径接到相邻路径上；
2. 拖动 Split／Merge 点就是移动它；
3. Split／Merge 只在相邻两条路径之间。

同时取消用模块旁的 I／O 做分叉合流。

## 理解

- 取消的是“输入连输入＝分叉、输出连输出＝合流”这一手势（`connectAlongside`，Kind `shareInput`／`shareOutput`），现已删除。模块的 O→I 普通画线、穿过模块串联、回线都保留（11-27 刚做、刚装）。连线点（直通格）上的“Branch from here／Join a cable here”按钮未动。
- 每一行就是一条路径：从它第一个放置的节点到最后一个。不新增 Split／Merge 节点（11-19 的自动求和决定不变），点和把手都是从连线推出来的。

## 改动

- `graph_edit`：`gridPaths`（每行的点、首末列、Split／Merge 接在哪里）和纯命令 `joinPath(rig, row, split, targetRow, gap)`。规则见 `docs/development-rules.md` 的“Split／Merge 点”。
- 处理器：Kind `joinPath`（字段 row／targetRow／gap），走 `requestEditorGraphEdit` 和撤销历史；`EditorState::paths` 由 `gridPaths` 填（按编辑看到的、电平模块不在网格上的图）。
- 编辑器：每行路径一个灰色 Split 把手和一个 Merge 把手（组件 `split_N`／`merge_N`），没接到别行时在路径起点之前／终点之后，接上后在对方那行的点旁（向本行偏 14 像素，留出原来的点）。行内自己的线经过的每个间隙画一个小点。拖动把手时相邻两行可接的点加圈、虚线跟随指针；松开处 16 像素内最近的点生效，别处不变。删掉 `sameSideAt` 和按落点半边选端口，状态栏提示改为 “drag a grey point: Split / Merge”。
- 文档：`AGENTS.md` 布局一条、`docs/development-rules.md`（Split／Merge 点取代同类端口相连，拖拽画线一条）。

## 测试

- `graph_edit_split_and_merge_points_join_neighbouring_rows`（按截图：Split 接到 IN 后的点、Merge 接到 m5 后的点，渲染 42→47；移动到 m2 与 m3 之间时行 B 多余的直通格去掉，渲染 57；移到更早的列成回线，渲染 147；同一点再拖、隔行、空行、成环都拒绝；拖回本行断开，渲染 42）。
- `graph_edit_chains_loose_modules_and_runs_back_between_rows` 改用 `joinPath` 复现截图 4（渲染 16）；`graph_edit_chains_only_what_the_cable_crosses_on_its_own_row` 用直接接线保留“已向别处送出的模块不串入”的用例。删除三个 `connectAlongside` 用例。
- `editor_drag_split_and_merge_points`（真实鼠标事件：O 松开在别的模块右半＝普通线；拖 Split／Merge 把手到上一行的点、再移动、撤销；松开在空处或隔行不变；拖回本行端点断开）。
- `editor_snapshot` 18–20 改用 `joinPath` 搭截图 4 的布局。离屏图只作缺陷检查，不算原生窗口验收：灰点在间隙里，接上的把手在第 0 行点下方，行内小点可见，选中模块的 I 小块盖住它旁边的点（O／I 把手在灰点上层）。

## 审查（checker）后修正

- 移动一行的 Split／Merge 会删掉同一节点上别的行的接线（比如 A 行末端同时送 OUT 和 B 行的 Split，移动 A 行 Merge 时 B 行的输入也被删；多端口模块所有端口的线都被删）。现在只认这条路径自己的那根线（`endCables`：首节点第一个输入／末节点第一个输出，不算别的行接在这里的 Merge／Split，除非只有这一根），只删它；有几根时拒绝并说明。测试 `graph_edit_path_ends_keep_other_rows_joins`。
- 空的主行（IN 直连 OUT，默认工程）没有点，Split／Merge 接不上 IN1／OUT1：输出端点和适配器一律算在网格之后。同一测试覆盖。
- 拖离 IN2–4／OUT2–4 后那个接口会被回收，拖回本行再也回不到它：拖回本行时处理器按需把该行的接口加回来（本插件不带该接口时仍是断开）。未加自动测试（测试处理器只带 IN1／OUT1）；checker 用立体声侧链探针复现确认已修好。加回的 IN2 电平是新的默认值，原来设的电平不会恢复（沿用 `dropIdleInterfaces` 的现有行为），撤销可恢复。
- `gridPaths` 原来读存储的格子号，旧的全零布局会把把手画错位置：改用 `resolveLayout`，与编辑器和 `joinPath` 一致。
- 被画成可接的点、却因挡住同一信号的另一根线而被拒时，原因改为 “That point cannot take it (...)”。
- Split 和 Merge 接在同一个点时两个把手完全重叠：接上的把手 Split 左移、Merge 右移 5 像素。
- 编辑器：拖动开始时记下编辑令牌（期间工程变了就拒绝）；Esc 取消拖动；拖动中把手被隐藏时清掉预览；在原地松开不发编辑、不报错。

## 顾问复核后补充

- 带输出电平的空主行（IN → 输入电平 → 输出电平 → OUT）：Split 原来会取在输出电平之后。现在从 OUT 往回把输出电平、适配器都算在网格之后（到输入电平为止），Split 取在输出电平之前；同一测试覆盖（渲染 (1+3)×7＝28）。
- 编辑器测试中“隔行不可接”改为第 4 行真的有点（第 3、4 间隙）时用鼠标拖过去也不变。
- 新增离屏图 `21-merge-dragging`（拖动中的圈和虚线）；复看 20（最小窗口）灰点仍可见。仅作缺陷检查。
- `gridPaths` 在 `readEditorState` 持处理器主锁时计算（量小：4 行 × 13 间隙 × 连线数）；音频回调不取这把锁。耗时未测。

## 检查

- 最终工作树：core 31/31，desktop 44/44（debug），desktop-amp（NAM）48/48，ASan editor／processor 6/6。checker 复查：6 项全部修好，未发现新问题。

## 安装（本人要求，11-28）

- Logic 未运行时重新安装两个 AU（来自 `desktop-amp-release`，基于 `9bd4beb` 加本节未提交改动；安装前 desktop-amp-release 45/45）。开始时 Logic 在运行，只先构建和暂存，等它退出后才替换。旧包（`8850acb7`／`8d6162bd`）备份在 `build/installed-backup/2026-11-28-before-split-merge/`。暂存副本临时签名后严格签名校验通过，安装后可执行文件 SHA-256 开头 `58cfb568`（主包）、`24d4552b`（MIDI 版），`auval -strict` 两个都是 AU VALIDATION SUCCEEDED。没有安装 VST3，没有打开声卡，没有启动 Logic。

## 未验证

- Logic 原生窗口里的拖动手感和显示；未提交。
