# 2026-12-01 第 2 阶段：网格路由改为四条轨道

基于提交 `66e56cc` 的工作树（未提交）。规则见 `docs/development-rules.md` 的“网格路由：四条轨道”；`AGENTS.md` 只改了“布局”一条。

## 一、范围

- **模型**：4 条轨道 × 12 格。空格直通，不再放直通格（shunt）。空白预设只有轨道 A（IN 1 → OUT 1），B–D 关着。轨道的输入可以是 None、IN n、上一条轨道（串联）或上一条轨道的 Split；末端可以是 None、OUT n、下一条轨道（串联）或 Merge 回上一条轨道。IN／OUT 标记的菜单都是平铺的。
- **模块操作**：添加、移动、交换、删除、替换都不断链，每个命令都由 `buildTracks` 重写整条链，并检查结果能读回同一布局、没有成环。
- **Split／Merge**：是格间间隙里的节点。只向下相邻一条轨道分叉；新加的 Split 自动带一个 Merge；下方轨道改选独立 OUT 时去掉 Merge。节点可以拖动，Merge 的间隙不能小于 Split 的间隙。移除 Split 必须二选一：`keepChildInParent` 或 `discardChild`，可以撤销。
  - Split 参数：mode（Balance／A-B／Crossover）、balance、crossover（80–8000 Hz，对数，默认 500）。
  - Merge 参数：level_a／level_b（不变）、pan_a／pan_b、invert_b。
  - mode 和 invert_b 切换时淡变 20 ms；数值参数照常平滑。参数只在 `effectParameters` 定义，编辑一律走 `requestEditorParameter`。
- **辅助输入**：在模块卡片的下拉框里选（`setAuxInput`）：None、IN n 或上游任一输出，拒绝成环。网格上只显示 “SC: …” 徽标，不画线。
- **多端口模块**：分频器、send、return、混音器、多路器的第一个输入和输出走轨道，其余端口作为辅助输入或辅助来源。
- **API 精简**：
  - 删掉了自由连线的 API：画线、删线、`replaceKeepingCables`、分叉／合流、改行（`assign`）、填 shunt。
  - 处理器的 `EditorGraphEdit::Kind` 只剩 swap、place、remove、insert、replace、input、output、split、junction、unsplit、aux、convert（12-02 加入，见第三节），全部经过 `startGraphJob`，计入撤销。
  - `insert` 不给格子时，取 `first` 所在轨道上它之后的第一个空格。

## 二、Schema 决定：不升（仍为 9）

- 轨道由已有的图、`layoutSlot` 和 `inputRows`／`outputRows` 读出。Split／Merge 的间隙存在它们自己的 `layoutSlot` 里（`junctionSlot(row, gap) = 1000 + row × 13 + gap`，只表示位置）。没有新增字段。
- Split／Merge 的新参数默认值中性：Balance、0 %、500 Hz；pan 0、不反相。默认下逐样本等于原来的复制和单位求和（见 `effects_test` 的 split／merge 默认值用例）。旧状态里没有这些参数，按默认值补上。
- 按要求，改动前已用 `66e56cc` 的构建、通过处理器自己的编辑路径写下冻结样本 `tests/fixtures/v9-routing/`：9 组，每组有 `.preset`、`.hoststate`，以及 `.f32`（固定输入在 48 kHz、块长 128 下渲染 120 块的立体声输出）。
  - 写入程序（临时，已从测试里移除）、日志和 SHA-256 在 `outputs/2026-12-01-phase2/`。
  - 9 组：blank_shunts、blank_modules、join_points、back_line、hidden_split_merge、wrapped_chain、second_pair、free_cables、shunt_two_inputs。
  - 因为不升 schema，没有写 9→10 迁移；旧图的整理在应用层做（`normalizeTracks`），解码不动。

## 三、旧预设

- **打开**：文档逐字节不变，不算修改。渲染与冻结的 `.f32` 逐样本相同；保存后重开，状态也不变。
- **整理**：编辑器显示的、编辑时使用的是 `normalizeTracks` 的结果：
  - 去掉只有一个输入的 shunt，原位接通；
  - 两根线的分叉／合流改成 Split／Merge；
  - 按连线布局到轨道上。
  只有连线集合与原来完全相同才接受，所以声音不变。
- **整理出来、尚未保存的 Split／Merge**（12-02，本人要求）：选中时旋钮禁用，左下显示 “Older routing format: convert it to change the Split / Merge settings”，右侧有 Convert 按钮（`Kind::convert`，经 `startGraphJob`，一步撤销，声音不变）。打开旧工程仍不改文档。
- **第一次编辑**（含 Convert）：保存整理后的图；声音不变，也不再有 shunt。
- **整理不了的**（free_cables：三路汇于一点；shunt_two_inputs：两路求和进一个 shunt）照原样播放。编辑器显示 “Routing locked: … does not fit on four tracks”，并拒绝路由编辑；原地换模块文件不是路由编辑，照常可用。
- 以上都由 `legacy_v9_routing_opens_plays_and_reads_as_tracks`（desktop）和 `graph_edit_test` 的旧图整理用例守住。

## 四、行为变化（请留意）

- **新加的 Split 不再突跳 +6 dB**（12-02，本人要求）：命令新加的 Merge（`addSplit`，以及下方轨道改回 “Merge into track above”）两路电平各为 0.5，空 Split 加入后电平不变。参数默认值仍是 1，旧预设和整理出来的 Split／Merge 都是单位求和，逐样本不变。
- **不嵌套 Split**：已分叉出来的轨道不能再分叉。
- **移除 Split 的拒绝情况**：下方轨道串联进下一条轨道时拒绝，先给它选 OUT。
- **删除混音器、多路器**：B–D 的来源随辅助连接一起去掉，不再并入轨道（以前删除后会变成 shunt，并保留旁通那一路）。
- **门限没有侧链端口**：它的 `effectPorts` 只有一个输入，所以卡片上没有辅助输入。是否给它加侧链，留待以后决定。
- **空轨道没有末端时读作关着**：给空轨道选 IN n 时，如果同号的 OUT 空着，就一并接上。
- **添加菜单里的格子**：`insert` 不给格子时，落在 `first` 之后的第一个空格，而不是原来按连线推算的位置。
- **编辑器改动**：
  - 去掉了拖拽画线、O|I 端口、线上的 “+” 槽和 Branch／Join／Fill 按钮。
  - 点间隙出 Split 菜单；S／M 菱形可以单击选中、拖动，右键移除。
  - 关着的轨道画成虚线；串联和分叉的轨道两端标 “from A”／“to B”。
  - 卡片下方有辅助输入下拉框（`auxInput0..2`）。

## 五、测试

- `tests/unit/graph_edit_test.cpp`：重写，共 14 个用例。
  - 保留并改写：布局、插入、删除、放置、`adaptMainBus`、12 列、接口行。
  - 新增：
    - 空白轨道（含输出电平 trim 的回归）；
    - 添加、移动、交换、删除；
    - 24 格串联；
    - split／merge（拖到间隙 0、12，Merge 不在 Split 左边，最下一条轨道和已分叉的轨道不能再分叉，下方轨道改独立 OUT 再改回 Merge）；
    - 两种移除 Split 的策略（含格子不够时拒绝）；
    - aux（成环拒绝）；
    - 保存后读回同一布局（串联、Split 与 Merge 同一间隙、下方轨道独立 OUT、停放的模块）；
    - 9 组旧图整理：7 组接受、2 组锁定。
- `tests/unit/effects_test.cpp`：
  - split／merge 默认值逐样本不变；
  - Balance、A/B；
  - Crossover 两路相加平坦；
  - Merge 的 pan 与反相；
  - mode／invert 切换无爆音；
  - split、merge 加入无分配循环（参数逐个取最大、最小，reset，原位处理）。
- **desktop 测试**：
  - 删掉 10 个只测自由连线的用例，其余移植到轨道模型：并联、撤销、Merge 电平、跨轨道移动、额外 IN／OUT、分频器与分频器 → 混音器（辅助输入）、声码器（辅助下拉框）、音色匹配 ×3、接线板、空白预设、接口行。
  - 新增 `editor_tracks_split_merge_by_pointer_without_audio`，全程不调用 `processBlock`：
    - 用 `gapAt` 命中 A 轨道的间隙（关着的 B 轨道没有），由此加 Split；
    - 用真实鼠标事件单击 S，检查器出现 mode／balance／crossover；
    - 拖 M 到间隙 9；拖离轨道则不变；
    - 撤销、重做；Merge 移到 Split 左边被拒绝；
    - 恢复后状态逐字节相同。
  - 右键移除 Split 的菜单项只经 `Kind::unsplit` 测试（`editor_effects_test` 的并联用例），没有用鼠标事件打开菜单。
  - `editor_routing_test`、`editor_assets_test` 的格子期望按轨道调整。
- **`editor_snapshot`**：场景改为并联、Merge 拖动中、Split 选中、最小窗口、串联轨道、辅助输入、Global Setup、轨道从 IN 2 进入。图片在 `outputs/2026-12-01-phase2/snapshots/`，是 12-02 改动（Merge 0.5、Convert）之前截的，没有重新截。**这些是离屏图，不是原生窗口验收。**

## 六、构建矩阵

最终工作树（`66e56cc` 加第 2 阶段全部未提交改动，含两轮审查修正和 12-02 的两项改动）上按顺序跑 8 个配置：`cmake --build build/<预设> -j10`，再 `ctest --preset <预设> --no-tests=error --output-on-failure`。脚本是 `outputs/2026-12-01-phase2/matrix.sh`，日志在 `outputs/2026-12-01-phase2/matrix/`。所有日志里都没有 ThreadSanitizer、AddressSanitizer 或 UBSan 报告。`--output-on-failure` 不记录通过的测试的输出，所以另外检查了完整的 `build/{core-asan,core-tsan,desktop-amp-asan,desktop-amp-tsan}/Testing/Temporary/LastTest.log`（都来自这一轮），也没有报告。

| 配置 | 构建 | 测试 | `core_effects` | `desktop_editor_effects` |
| --- | --- | --- | ---: | ---: |
| core-debug | 0 | 31／31 | 42.0 s | — |
| core-asan | 0 | 31／31 | 115.4 s | — |
| core-tsan | 0 | 31／31 | 256.0 s | — |
| desktop-macos-debug | 0 | 44／44 | 41.1 s | 11.1 s |
| desktop-amp-debug | 0 | 48／48 | 41.3 s | 11.4 s |
| desktop-amp-asan | 0 | 48／48 | 113.9 s | 31.0 s |
| desktop-amp-tsan | 0 | 48／48 | 263.3 s | 81.3 s |
| desktop-amp-release | 0 | 45／45 | 7.6 s | 2.8 s |

冻结样本 `v1-state` 至 `v7-controls`，以及新的 `v9-routing`，它们的加载与渲染测试都在上面通过。此前有两轮矩阵（第一轮审查前、第二轮审查前）都中途停止：第一轮停止前的 5 个配置、第二轮停止前的 2 个配置都已通过。

## 七、审查

checker 审查报告 6 项，修正如下。

**已修正：**
1. **锁定的旧 rig 不能换模块文件**：原地换文件不再先整理路由（`applyNamedAsset`）。
2. **Crossover 滤波器在静音时进入 subnormal**：`Svf` 的状态低于 1e-20 时清零。
3. **嵌套 Split**：已分叉出来的轨道不能再分叉（`addSplit` 拒绝，间隙菜单也禁用）。外层 Split 下方仍有 Split 时，移除外层会拒绝，并提示先移除下方那个。
4. **移除 Split 会悄悄关掉串联的下一条轨道**：改为拒绝，提示先给下方轨道选 OUT；右键菜单里显示原因。

5. **整理出来、尚未保存的 Split／Merge 的参数改不了**（12-02 按本人方案修正）：旋钮禁用，并显示提示和 Convert 按钮（见第三节）。
6. **嵌套 Split 的报错文字有误导**：随第 3 项，嵌套 Split 已经不允许，这个问题不再出现。

**新增测试：**
- `tracks_remove_split_keeps_or_discards_the_track_below`：嵌套 Split 被拒绝；下方轨道串联进下一条轨道时，两种移除策略都拒绝，图不变。
- `tracks_split_and_merge_add_move_and_two_outputs`：新 Merge 的电平为 0.5／0.5，各步电平按此重算。
- `track_split_crossover_settles_to_zero_on_silence`：Crossover 输入静音 1 s 后，两路输出逐样本为 0。已做变异检查：去掉 `Svf` 的清零，这个用例会失败；恢复后通过。
- `editor_older_routing_converts_before_split_merge_settings`（desktop，不送音频）：打开 join_points，用鼠标点击选中未保存的 Split／Merge；旋钮禁用，提示和 Convert 可见，参数请求被拒绝；点 Convert 后旋钮可用、参数生效；一步撤销回到未保存状态。
- `legacy_v9_routing_opens_plays_and_reads_as_tracks`：join_points 的第一次编辑改为 Convert，之后渲染与冻结样本逐样本相同、不再有 shunt；再次 Convert 被拒绝（“already on tracks”）。
- 指针用例检查新 Merge 的电平为 0.5；4 个并联用例的期望电平按 0.5 重算（混音测试里 “旧工程” 的 Merge 改回旧的单位电平）。

- `legacy_v9_routing_opens_plays_and_reads_as_tracks`：在锁定的旧 rig 上，什么都不增删的文件请求不被拒绝。

**第二轮审查（12-02 改动）**，发现 2 项，均已修正：
- **经顶栏换文件仍会整理路由**：顶栏的选择会同时提交 amp 和 cab 两个请求，其中“空路径、模块也不存在”的那一个仍会先整理路由；在锁定的旧 rig 上因此被拒绝。现在只有真正增删模块时才整理，由上一条测试守住。
- **双击 Merge 电平旋钮复位到 1**：复位点改为该 Merge 自己的起始电平（新加的为 0.5，旧的为 1），不会突跳 +6 dB。

**未加专门测试**：用真实 NAM／IR 文件在锁定的旧 rig 上原地换文件，只做了读代码核对。

## 未验证与待本人

- **原生窗口与 Logic**：间隙点击、S／M 拖动、右键菜单、IN／OUT 平铺菜单和辅助输入下拉框，只有组件测试和离屏截图，未在原生窗口或 Logic 里操作过。见 `tests/host/logic-au.md` 新增的四行。
- **Logic 中的右键菜单回传**：仍未确认（未改动）。
- **实琴听音**：Split 的 Crossover、Balance 和 Merge 的 pan／反相只有数值测试。
- **本机真实旧工程**（11-28 安装的 AU 保存过的工程）：没有在 Logic 里打开验证，只用了冻结样本。
