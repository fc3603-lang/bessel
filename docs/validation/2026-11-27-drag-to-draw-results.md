# 拖拽画线（2026-11-27）

分支 `feature/generic-graph`，基于 `c60b01f`，未提交。

## 改动

- 选中模块（或连线点、IN／OUT）旁的“+”是可拖动的手柄（`CableHandle`）：拖动超过 6 像素开始画线，虚线跟随指针，松开处为终点；单击“+”仍是“点起点再点终点”。
- 松开和单击共用 `endCableAt`：IN／OUT 标记（插件里没有的接口给出提示并取消）、格子里的模块、空格放新直通格、网格外取消。回到起点（它的“+”、自己的格子或标记）一律取消，不发编辑；之前单击和拖拽各有一份标记逻辑，已合并。
- 提示行改为 “drag a +: draw a cable | drag a module: move”。

## 检查

- desktop-macos-debug 44/44（一轮里旧的间歇失败 `editor_presets_layout_follows_only_own_layouts_and_latching_starts_anywhere` 出现，单独重跑 3 次、连续 5 次均通过），desktop-macos-asan 编辑器与处理器 6/6，编辑器组 89/89。
- 新增 `editor_drag_a_handle_to_draw_a_cable`（拖到空格放直通格、拖到网格外取消、从直通格拖到模块形成合流）和 `editor_drag_back_onto_the_start_cancels`（拖回自己的“+”或自己的格子不改动、不报错）。
- checker 审查证实的问题已修：拖回起点会发出编辑（相邻模块时会删掉已有连线）、单击与拖拽的 IN／OUT 逻辑不一致。

## 未验证／已知

- 原生窗口和宿主中的真实鼠标手感未试；已安装的 AU 仍是上一版（不含拖拽画线）。
- 间歇失败的脚踏测试总在同一处（锁存踏板第一条 “up” 消息后等翻页）。推测：该消息所在的音频块没抢到唯一的音频消费者（被别处的空闲应用占用）时整块被跳过，消息随之丢失；尚未证实，需要单独诊断。
- 自动化测试里的单击是直接调用 onClick，没有走手柄的鼠标释放路径。

## 脚踏间歇失败的诊断与修正（同日）

- **原因（有日志证据）**：脚踏线程用 `readEditorState()` 取当前布局和页来判断一次按下；处理器的锁被占用时它返回缓存的旧状态（`contended`），旧状态里的页可能落后一页。失败的运行里，锁存踏板的 "up" 被按第 2 页判断（那里没有动作），翻页丢失；通过的运行按第 1 页判断为“下一页”。这也是产品问题：真实脚踏在处理器忙时可能按错页执行或不执行。
- **修正**：脚踏线程遇到缓存状态时，按下留在队列里，下一次（10 ms 后）再判断；长按判断同样处理；同一时间只处理一个按下，后面的按顺序排队。脚踏触发的动作（Setlist 前后、调用预设、旁通／通道）以及 Program Change 读到缓存状态时一律当作“忙”，稍后重试，不按旧状态执行或丢弃。
- **证据**：同一组测试 6 路并行、共 48 次：修正前 18 次里失败 2 次（都在这里），修正后 48 次 0 次失败（中途一版只修了按下判断时，另有 1 次是别的测试等待编辑器空闲超过 25 秒，属于极端负载下的等待上限，未再出现）。checker 审查后补上了动作和 Program Change 的同类问题。
- 无法用公开接口确定地复现锁竞争，所以没有专门的确定性测试；以并行压力运行为证据。

## 后续修正与扁平外观（同日）

- **脚踏**：等待中的动作未完成时不判断长按（否则排在后面的松开会被当成长按）；Live 面板和脚踏触发的调用预设、Setlist 前后、旁通／通道、屏幕上的脚踏按钮，读到缓存状态时先等最多约 0.1 秒拿当前状态，仍忙才提示 “busy”（之前 ASan 下 Live 按钮会因此偶尔失败）。
- **扁平外观（本人要求）**：旋钮、按钮、下拉框、勾选框、数值框、模块圆盘、面板卡片改为单色填充加细边，去掉凸面高光、阴影、连线光晕、网格和顶栏渐变；下方控件的悬停／按下也有短暂过渡（`FlatLook` 的 `eased`），与网格模块一致；模块颜色改为强调色相附近 ±54° 内的低饱和色调（各族至少相差约 10°），灰色自定义强调色时用中性蓝。checker 审查：选中空格的光晕已去掉，无用的 `pointer_` 已删。
- **检查**：core-debug 31/31，desktop-macos-debug 44/44，desktop-amp-debug 48/48；desktop-macos-asan 编辑器与处理器在一轮里 5/6——`editor_presets_footswitches_press_hold_and_page` 在等待编辑器空闲 25 秒时超时（第 45 行），单独重跑通过，4 路并行 ASan 下约 1/12 出现，原因未查明；测试里已加一行在超时时打印处理器状态，便于下次定位。

## 安装（11-27，本人要求）

- Logic 未运行时重新安装到 `~/Library/Audio/Plug-Ins/Components/`：`BESSEL Development.component`（aufx Bssl Hnkl）和 `BESSEL Development MIDI.component`（aumf Bsmc Hnkl），包含拖拽画线、扁平外观和踏板修正。
- 旧包（当天早些时候的布局版本，可执行文件 SHA-256 开头 `789d1509`／`2641573d`）备份在 `build/installed-backup/2026-11-27-before-flat/`。
- 来自 `desktop-amp-release`（含 NAM），基于 `9bd4beb` 加未提交的改动；暂存副本临时签名后严格签名校验通过；安装后可执行文件 SHA-256 开头 `c7b82109`（主包）、`cdb2e34d`（MIDI 版）；`auval -strict` 两个都是 AU VALIDATION SUCCEEDED。
- 没有安装 VST3，没有打开声卡，没有启动 Logic；在 Logic 里的实际显示和听音未验证。

## 同类端口相连（同日，本人反馈）

- 问题：从 Drive 的输入“+”拖到 Rotary 上，旧逻辑只理解为 Rotary 输出 → Drive 输入，不能让 Rotary 和 Drive 共用同一路输入；从输出拖到另一个模块的输出同样不行。
- 改动：落在模块左半＝输入，右半＝输出。输入连输入＝从喂给起点的线上分叉，输出连输出＝并入起点的输出线；不论两个模块在哪一列，分叉／合流点沿直通格自动找最近的合法列（`graph_edit` `connectAlongside`，编辑 Kind `shareInput`／`shareOutput`，走 `requestEditorGraphEdit` 和撤销历史）。
- 测试：`graph_edit_input_to_input_and_output_to_output`（按截图布局：Drive 输入→Rotary 输入从第 0 列直通格分叉，Delay 输出→Reson 输出并入第 8 列直通格，渲染 1×2×3＋1＝7；无输入时拒绝并说明；重复手势拒绝）；`editor_drag_input_to_input_and_output_to_output`（真实拖拽事件，含撤销）。
- 审查（checker）后修正：单击模块结束画线也按指针所在半边（原来只有拖拽松开按半边）；中间带由 ±8 放宽到 ±16 像素，偏离中心一点仍是通常的输出→输入；沿线遇到求和／分叉时给出具体原因。测试补上中间带、“同一路信号”的来源比对和求和拒绝。
- 第二轮修正：单击模块用这次单击事件的位置判断半边（不读全局鼠标）；同类端口只在两个模块之间，连线点不算（从连线点或到连线点仍是通常的线）；沿线停在没有下一段的连线点时单独说明。
- 顺带发现并修正一个旧缺陷：单击模式下，真实鼠标在模块圆盘上按下时 `beginDrag` 就取消了画线，所以“点起点再点模块”用真实鼠标从来结束不了（旧测试直接调 `onClick` 没覆盖到）。现在只有拖动真正开始（`dragTo`）才取消画线。新测试用真实的按下／松开事件覆盖。
- 已知限制：起点模块有多个端口时用它那一侧唯一接着的线，不能选端口。
- 检查（第二轮后）：core 31/31，desktop 44/44，desktop-amp（NAM）48/48，ASan editor／processor 6/6。
- 安装（本人要求）：Logic 未运行时重新安装两个 AU（来自 `desktop-amp-release`，含同类端口相连与单击修正）。旧包（`c7b82109`／`cdb2e34d`）备份在 `build/installed-backup/2026-11-27-before-same-side/`。暂存副本临时签名后严格签名校验通过，安装后可执行文件 SHA-256 开头 `2bc10ef8`（主包）、`d3b7cfd4`（MIDI 版），`auval -strict` 两个都是 AU VALIDATION SUCCEEDED。没有安装 VST3，没有打开声卡，没有启动 Logic。
- 未验证：Logic 原生窗口里的实际拖拽和单击。

## 分叉点落在 IN／OUT 上（同日，本人反馈）

- 问题：从 Dist 左边拖到 PEQ，分叉却从 IN1 旁边出去、沿第二行走；从 Delay 右边拖到 Filter，合流却在 OUT1 旁边。原因是 IN1→Dist、Delay→OUT1 是跨过空格的直连线，中间没有直通格，沿线回退直接退到了 IN／OUT。
- 改动：`connectAlongside` 在这种线上插入新直通格：分叉在它跨过的、离起点最近且对方模块够得着的空格（截图中第 0 列，PEQ 在第 1 列，信号必须从左到右，所以不能更靠近 Dist），合流紧挨 Delay 之后（第 6 列）。
- 测试：`graph_edit_alongside_on_a_cable_over_empty_cells`（按截图布局，检查第 0 列和第 6 列的新直通格及渲染 7）。
- 审查（checker）后修正：对方已由同一路信号喂入（或已接到同一终点）时拒绝“已经接通”，不会出现同一信号并联两次；新直通格若会挡住同一信号的另一根跨格线，就不插，退回从远端分出。测试 `graph_edit_alongside_never_feeds_twice_or_blocks_a_sibling`。
- 检查：core 31/31，desktop 44/44，desktop-amp（NAM）48/48；安装前 desktop-amp-release 45/45，editor_effects 在 debug 与 release 各重复 3 次通过。
- 安装（本人要求）：Logic 未运行时重新安装两个 AU（来自 `desktop-amp-release`，含本节修正）。旧包备份在 `build/installed-backup/2026-11-27-same-port-2/`。暂存副本临时签名后严格签名校验通过，安装后可执行文件 SHA-256 开头 `fb0006eb`（主包）、`2204bd46`（MIDI 版），`auval -strict` 两个都是 AU VALIDATION SUCCEEDED。没有安装 VST3，没有打开声卡，没有启动 Logic。
- 未验证：Logic 原生窗口里的实际拖拽。

## 红叉、穿过模块、O|I 端口、回线（同日晚，本人反馈）

- 红叉：没连线的端口不再画红叉（`paint` 里整段删掉）。
- 穿过模块：在起点或终点所在的行上，线经过的模块没有任何连线（或已由这根线喂入）就串进去。从一排五个未连线模块的第一个画到第五个，得到 1→2→3→4→5，不再绕开中间三个；已画 a→b 再画 a→c，从 b 接到 c。
- O|I：端口画成 I（输入）／O（输出）小块，贴在格间间隙中点两侧（`portChip`），相邻两个模块的 O 和 I 并排、不重叠；选中模块的拖拽把手改为 O／I，位置相同；回到起点取消只认把手本身的范围（去掉 expanded(2)），松开在邻居的 I 上就是通常的线。
- 回线：换行的线可以回到同一列或更早的列，画成一根直连线，走两行之间的通道；同一行内仍只能从左到右。新增环路检查（`feedsBack`），会让信号回到自身的线在图编辑里就拒绝（以前靠“从左到右”保证不成环，引擎遇到环路会拒绝）。`connectAlongside` 找不到从左到右够得着的点时，用起点自己的邻点走回线，不再因沿线有求和而拒绝。按截图 4：从 Amp 输入分到下一行第 1 列、六个效果串联、第 6 列并回 Cab 输出，渲染 2×3＋2×5＝16。
- 截图 5 的理解：从 AMP 拖到右侧下一行的 Rotary 时，现在按回线规则可接；原图里的红叉只是没连线的标记。若原意不同请另说。
- 测试：`graph_edit_chains_loose_modules_and_runs_back_between_rows`（串联、回线分叉与合流、渲染 16、同行回线拒绝、环路拒绝、a→b 后 a→c）；`editor_neighbour_ports_sit_side_by_side`（O 与 I 相接不重叠，真实拖拽从 O 到邻居 I 得到 gain→gain2）；`editor_cables_fill_shunts_and_modules_start_unconnected` 改为验证回线画在两行之间、全是横竖线段，再画反方向因成环被拒；`editor_cables_are_drawn_summed_undone_and_kept` 同行回线拒绝的原因改为 “On one row”；`graph_edit_input_to_input_and_output_to_output` 中原“求和处拒绝”改为从第 8 列直通格走回线。
- 规则文档：`AGENTS.md` 布局一条、`docs/development-rules.md` 连线规则／画线穿过模块／端口显示／同类端口相连已更新。
- 审查（checker）后修正：已由这根线喂入但自己还连出到别处的模块不再串入（否则新线带的是它的输出而不是起点的信号）；只有两端都在同一行时才串起该行未连线的模块，线只是路过那一行去别的行的模块时不串；环路检查同时计入侧链连线；旧测试“从右到左被拒”改为核对被拒的是同行回线 s→r；头文件和两份设计文档里“只能从左到右”的说法已修订。测试 `graph_edit_chains_only_what_the_cable_crosses_on_its_own_row`。
- 行为说明：移动模块到另一行更早的列现在也被接受（连线变成回线），移动不改连线，不会成环。
- 顾问复核后修正：已串好的链再画一次（或 1→2→3 再画 1→5）时，沿本行跟随“只连到右邻”的模块；本行已接通就直接说“已经接通”，不再改走旁边的空行另拉一条旁路。测试并入 `graph_edit_chains_only_what_the_cable_crosses_on_its_own_row`。
- 离屏图（仅作缺陷检查，不是原生窗口验收）：`editor_snapshot` 新增 18–20（截图 4 的布局、画线中的 O|I、最小窗口）。发现选中模块的 O 把手在按钮里被挤成 “...”，改为自绘小块（`CableHandle::paintButton`），复看最小窗口下字母可读，回线在名称下方通过。
- 检查（最终工作树）：core 31/31，desktop 44/44，desktop-amp（NAM）48/48，ASan editor／processor 6/6。
- 安装（本人要求，11-28）：Logic 未运行时重新安装两个 AU（来自 `desktop-amp-release`，基于 `9bd4beb` 加本节未提交改动；安装前 desktop-amp-release 45/45）。旧包（`fb0006eb`／`2204bd46`）备份在 `build/installed-backup/2026-11-28-before-lanes/`。暂存副本临时签名后严格签名校验通过，安装后可执行文件 SHA-256 开头 `8850acb7`（主包）、`8d6162bd`（MIDI 版），`auval -strict` 两个都是 AU VALIDATION SUCCEEDED。没有安装 VST3，没有打开声卡，没有启动 Logic。
- 未验证：Logic 原生窗口（红叉消失、O|I 并排、回线画法、拖拽手感）；未提交。
