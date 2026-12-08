# BESSEL 分区域开发细则

能机械检查的规则在 `tools/validation/check-repo-rules.py`（CTest `repo_rules`），本文件不再重复。本文件是各区域细则的单一事实源：承接根 `AGENTS.md` 中按区域划分的细则与里程碑背景。`AGENTS.md` 只保留通用规则、每个区域的硬性禁令和指向这里的指针；改动某个区域前先读对应小节。两处冲突时以 `AGENTS.md` 和用户最新指令为准。早期设计基线（11-04、11-06、11-17）已删除，需要时从 Git 历史取回；`docs/validation/` 下的记录是当时的证据，规则以本文件的最新写法为准。

## 里程碑现状

当前基线（2026-12-01，提交 `53f56ca` 之后）：M0–M5 与 M7 已有实现切片；产品路线图（`docs/design/2026-11-19-product-target-roadmap.md`）第 0–12 步已在离线与组件测试层面完成，其后又做了外观、菜单栏布局、扁平模块与连线点、IN／OUT 行（schema 9）、Split／Merge 点，以及箱头、驱动、混响、延迟、调制、预置族的目录型号。各步证据见下面各小节指向的 `docs/validation/` 记录。实际 DAW／设备及实琴听音仍待完成，设计默认提案不视为逐项获批。

早期里程碑：M0／M1 独立离线核心、M2 并发准备／提交／退役、M3 参数／Scene／控制所有权／状态持久化、M4 桌面薄适配；M7 首个正式面板见 `docs/validation/2026-11-10-m7-first-editor-results.md`，M5 可选 NAM 与 Cab 见 `docs/validation/2026-11-10-m5-first-audio-results.md`，模型／IR 选择见 `docs/validation/2026-11-10-m7-editor-assets-results.md`。

## 入口与文档

设计文档见 `docs/design/`（11-19 路线图与 11-25 第 12 步设计）；原型和 Node 检查见 `docs/prototypes/README.md`，浏览器原型不是正式实现的证据；当前音频源码在 `include/`、`src/`，桌面适配在 `adapters/juce/`，构建／渲染／验收入口见 `docs/validation/audio-entrypoints.md` 和 `docs/validation/desktop-entrypoints.md`，验收选择见 `docs/validation/acceptance-matrix.md`。`.superpowers/` 是本机工作快照（已忽略、不在 Git 中），旧记录里指向它的路径只在原机器上有效。

## 实时引擎（M1／M2）

M2 API、线程归属、容量与停止顺序见 `docs/validation/realtime-entrypoints.md`。M1 Engine 同步加载仍不可与 process 并发；RealtimeEngine 的销毁必须在外部回调停止并 join 后，requestStop 本身不是 join。

## 控制与状态（M3）

M3 控制命令、迁移、快照与 Rig／DAW 区别见 `docs/validation/control-state-entrypoints.md`。受控计划的 postParameter 使用控制事务及全引擎 sequence；旧图入口保留按地址合并的 mailbox。使用一致的 readDawState，不拼接不同来源的图和控制快照。

## 桌面适配（M4）

M4 构建／参数／状态／生命周期与签名暂存见 `docs/validation/desktop-entrypoints.md`。桌面构建只消费锁定源目录、不自动安装。prepare／release／销毁必须先停回调并 join；只允许一个音频消费者。

## NAM 与 Cab 素材（M5）

M5 NAM 默认关闭；按锁定清单预先 stage 依赖，配置不联网。用户素材验收用 `BESSEL_TEST_USER_ASSETS=ON` 或 verifier 的 `--user-assets` 明确要求；默认通用套件通过不能代替本机真实素材验收。变更支持的 NAM 架构／尺寸时重核私有 DSP 状态预算与 reset 无分配契约。

素材模块（Cab／NAM）在 `prepared_assets.cpp` 里统一包上采样率适配（`makeRateAdaptedModule`）和旁路（`makeBypassable`），模块自身仍只接受自己的采样率；NAM WaveNet 仍只支持已验证的那一种网络结构（`head_scale` 字段除外）。

## 正式面板、预设库与检查器（M7）

M7正式面板已有模型／IR选择与移除，见 `docs/validation/2026-11-10-m7-editor-assets-results.md`。后台任务由processor拥有；生命周期先失效／join再取主锁，UI快照不等大型准备。原生120位置库入口见 `docs/validation/preset-bank-entrypoints.md`，矩阵／AU／真实窗口见 `docs/validation/2026-11-10-m7-preset-bank-results.md`。最新模块选择／底部详情及键盘已接入，五配置矩阵、AU和真实窗口限定验证见 `docs/validation/2026-11-11-m7-module-inspector-results.md`；不能把组件测试或浏览器原型当作原生窗口通过。

编辑器读到处理器忙（`EditorState::contended`，缓存状态、无编辑令牌）时，若当前显示的不是忙碌状态，且距上次空闲读取不超过 `contendedHoldMs`（500 ms），就保持当前显示，否则显示为忙；规则在 `BesselEditor::holdsBusyRead`（11-17 起，12-01 抽成纯函数）。测试这类时序时按编辑器自己的读取判定（`lastFullReadMs()`），不要用测试自己另读一次处理器的结果来判定：它和编辑器那次读取不是同一次（还可能和宿主线程抢锁、加剧编辑器读不到的情况），见 `docs/validation/2026-12-01-phase1-cleanup-tsan-results.md`。

## 信号图与图编辑

桌面层由信号图驱动，见 `docs/validation/2026-11-11-m7-generic-graph-results.md`。图编辑一律走 `include/bessel/application/graph_edit.hpp` 的纯值命令和处理器的 `requestEditorGraphEdit`，按实例 ID 寻址并带编辑令牌；不要再按固定链重建图或在适配层写某种模块组合的特例。界面目视检查可手动运行 `editor_snapshot` 测试组生成离屏图，它不是验收证据。

## 网格路由：四条轨道（12-01 起，取代 11-12 并联路由、11-17 起的 FM9 式自由连线和 11-28 的 Split／Merge 点）

结果见 `docs/validation/2026-12-01-phase2-grid-routing-results.md`。核心规则在 `include/bessel/application/graph_edit.hpp` 的“Tracks”一节；引擎仍是通用 DAG，轨道只是应用层与编辑器的模型。

- **轨道**：网格是四条水平轨道 A–D（`gridRows`），每条 12 格（`gridColumns`）。一条轨道从左到右依次经过它的模块（每个模块的第一个输入、第一个输出），空格直通，不放直通格（`utility.shunt` 只在引擎里保留，供旧预设读入）。格子的列就是信号顺序；加载预设不重排。
- **轨道的输入和末端**：输入是一个接口对（IN n，画在本轨道旁；一个接口对只供一条轨道）、上一条轨道（串联：上一条的末端接本轨道开头，可以连成 24／36／48 格）或上一条轨道上 Split 的 B；末端是一个接口对（OUT n，画在本轨道旁；一个 OUT 只接一条轨道）、下一条轨道（串联，原来的 OUT 移到串联的末端）或回到配对 Merge 的 B（只有 Split 下方那条轨道）。没有输入的轨道是关着的：上面的模块“停放”，没有连线、不出声。空轨道没有末端时读作关着（给空轨道选输入时，同号 OUT 空着就一并接上）。
- **Split／Merge**：节点放在格间间隙（间隙 g 在第 g−1 列与第 g 列之间，0 紧接 IN，12 紧接 OUT），间隙存在节点的 `layoutSlot`（`junctionSlot`，仅表示位置，与模块的格子一样）。只能向下相邻一条轨道分叉；Split 的 A 沿本轨道继续，B 到下一条轨道，那条轨道上的模块必须在 Split 与 Merge 之间（没有 Merge 时从 Split 起）；Merge 永远不在 Split 左边。下方轨道改选独立 OUT 时自动去掉 Merge，改回“Merge into track above”时加回。命令新加的 Merge 两路电平各为 0.5（两份同一信号求和后仍是 0 dB，不突跳 +6 dB）；参数自身的默认值仍是 1，旧预设逐样本不变；Merge 电平旋钮双击复位到该 Merge 自己的起始电平（`mixGains`），不复位到 1。已分叉出来的轨道不能再分叉（不嵌套）。移除 Split 必须给出策略：`keepChildInParent`（下方模块按顺序移进本轨道并联范围之后的空格，格子不够就拒绝）或 `discardChild`（连同模块删除）；不允许静默丢模块，也不静默改声音：下方轨道串联进下一条轨道时拒绝，先给它选 OUT。
- **辅助输入（aux）**：模块第一个之后的输入（声码器的 `mod`、音色匹配的 `ref`、混音器的 B–D）不画线，在模块卡片里用平铺下拉选来源：输入端点或任一模块的输出（含多输出模块的其他输出，例如分频器的 High），拒绝成环；网格上只在模块上方显示 “SC: …” 徽标。多输出模块的第一个输出走轨道，其余输出只能接辅助输入。删除模块时它的辅助连接一起去掉（混音器的 B–D 来源不再并入轨道）。
- **命令**：一律是 `graph_edit.hpp` 的纯值函数（失败不改输入）：`addToTrack`、`moveOnTracks`、`swapNodes`、`removeFromTrack`、`replaceOnTrack`、`setTrackInput`、`setTrackOutput`、`addSplit`、`moveJunction`、`removeSplit`、`setAuxInput`。每个命令先读出 `trackLayout`，改它，再由 `buildTracks` 重写全部轨道连线，结果必须读回同一布局且不成环，否则拒绝。处理器 Kind 只剩 swap／place／remove／insert／replace／input／output／split／junction／unsplit／aux／convert，全部经 `requestEditorGraphEdit` → `startGraphJob`（撤销历史）。`insert` 不给格子时取 `first` 所在轨道上它之后的第一个空格（输入电平 `g` 之后：IN 1 那条轨道从第 0 列起）。
- **不升 schema**：轨道完全由图、格子（含 Split／Merge 的间隙）和 `inputRows`／`outputRows` 读出，不存额外元数据；单元测试覆盖保存后读回同一布局（串联空轨道、下方轨道独立 OUT、Split 与 Merge 同一间隙、停放的模块）。
- **旧预设**：加载不改动文档（保存的状态逐字节不变、不算修改）。编辑器看到的和编辑时用的是 `normalizeTracks` 的结果：去掉只有一个输入的直通格（连线原位替换，求和顺序不变），两根线的分叉／合流变成 Split／Merge（复制与单位求和，逐样本相同），再按连线布局到轨道上；只有连线集合与原来完全相同才接受。整理出来、尚未保存的 Split／Merge（`EditorJunction::stored` 为假）在检查器里旋钮禁用，显示 “Older routing format” 提示和 Convert 按钮（`Kind::convert`：把整理后的图经 `startGraphJob` 保存，一步撤销，声音不变）。第一次图编辑同样把整理后的图保存下来（声音不变，`legacy_v9_routing_opens_plays_and_reads_as_tracks` 用 `tests/fixtures/v9-routing` 守住）。整理不了的（三根以上的线汇于一点、同一信号重复求和等）照原样播放，编辑器显示 `routingLocked` 的原因并拒绝路由编辑（原地换模块文件不算路由编辑，照常可用）。
- **编辑器**：点轨道上的间隙（开着的轨道）打开平铺菜单 “Split to track …”；Split／Merge 画成间隙里的菱形（S／M），单击选中（参数在下方检查器），拖到本轨道另一个间隙移动它，右键菜单移除（有下方模块时两项：保留／删除）；IN／OUT 标记的菜单（平铺）选输入：None／IN 1–4／From track above，末端：None／OUT 1–4／To track below／Merge into track above。关着的轨道画成虚线。拖模块到空格是移动（同一或另一条轨道），拖到模块上是交换。

## 撤销／重做

链路编辑的撤销／重做见 `docs/validation/2026-11-12-undo-redo-results.md`：凡经 `startGraphJob` 的编辑自动进历史；新增的编辑入口不要绕开它。撤销只回退链路，共有模块保留当前参数。

## 效果模块与参数

无素材效果模块在 `src/modules/effects/`，见 `docs/validation/2026-11-12-effects-and-parameters-results.md`。改变已有参数的含义、范围或默认值时，把 `currentPresetSchema` 加一，并在 `src/persistence/parameter_migration.cpp` 加一步（旧定义＋换算函数），旧工程和预设打开后声音必须不变；已经安装给本人试用的版本用过的 schema 号不能再赋予新含义。见 `docs/validation/2026-11-19-parameter-migration-compressor-results.md`。各版本含义见下面“预设 Schema 演进”。新增效果时：参数只在 `effectParameters()` 定义一次；继承共用的旁路基类；用按设计意图推导的参考信号测试（不是复算自己的公式），并加入无分配检查。编辑器参数一律走 `requestEditorParameter`，不要为某个模块手写面板或直接触碰 DSP 对象。

## Drive 型号

具体单块型号见 `docs/validation/2026-11-12-drive-models-results.md`：原有四种（`drive.overdrive`／`mid_boost`／`hard_clip`／`fuzz`）各是独立结构，按电路家族的公开拓扑做行为模型，测试参考值由电路取值手算，必须逐样本不变。文档和界面不得把任何驱动说成对某个实物的仿真或已与实物对比。

**目录驱动（11-29 起，12-01 精简）**：见 `docs/validation/2026-11-29-drive-models-results.md`。12-02 起（schema 10）目录驱动由 `src/modules/effects/drive_topologies.cpp` 的八套电路核处理，每个型号露出自己的面板（见下一条“驱动拓扑核”）；`DriveModel` 表（`src/modules/effects/drive_models.cpp`，由私人目录脚本生成，不要手改）只提供标题、浏览器分组和核起步用的 Drive／Tone 默认值，原来共用的 `VoicedDrive` 结构已删除；类型 ID 是 `drive.m###`（数字 = 目录 06 中 Drive 行的顺序，永不重排、不复用）。12-01 起只保留精选的 20 款，标题编号 01–20，原有四种 21–24，命名见下面“目录精简”。编辑器：Drive 和箱头共用 `ModelBrowser`（`modelCatalogueFor` 给出各自的分组、风格筛选），卡片上是 MODEL 按钮，不再用下拉框。对照表在私人目录 `product info/13-驱动型号对照表.md`。

**重点效果（12-02，3C，schema 10）**：结果见 `docs/validation/2026-12-02-phase3c-effect-topologies-results.md`。
- 10 款目录压缩与 7 款目录颤音原是基础模块的设置，现在由 `src/modules/effects/effect_topologies.cpp` 的核处理，各有自己的面板：VCA、FET、光电、变跨导、单块压缩；经典、偏置、和声（分频后高低频反相）、声像、光电、斩波颤音。基础 `dynamics.compressor`、`modulation.tremolo` 不变。
- 移相、延迟、混响的目录型号仍在 `effects.cpp` 的原结构里，只对指名的型号加面板：2 款单旋钮移相（Speed，Mix 在 Expert）、2 款 vibe（Speed／Intensity／Mode／Volume）、7 款延迟加的控制、2 款弹簧（Dwell／Tone，其余在 Expert）、2 款板式（无 Early）。这些分支都按型号判断，`reverb.room` 与其他型号不受影响（非默认设置的逐位校验在记录里）。
- 一个 ID 在同一模块族（压缩、颤音）里只有一个含义；FET 的 Attack／Release／Ratio 是 1–7 旋钮和档位，用自己的 ID（`fet_attack` 等），旧的毫秒值不映射过去。新加的延迟控制默认值等于型号原来的固定值，用同样的浮点表达式，所以默认时逐位不变（磁带的 Flutter 是新行为，例外）。
- 开关在有音频之后过渡至少 20 ms，过渡中在相邻档位之间插值（FET 比率、声像波形）。
- 非 VCA 压缩的输出默认值按“在吉他电平上与 schema 9 的同一型号一样响”来定（`topology_compressors_keep_their_level`），迁移时旧 Makeup 不接过去。FET 与变跨导的 Input 加在信号上，检波电平先平滑再加 Input，所以拉动 Input 不会冒出来。

**驱动拓扑核（12-02，schema 10）**：20 款精选驱动由八套核处理：Clean／Treble boost、双联增益、运放反馈环、透明／电子管、失真、法兹、贝斯前级、特殊（磁带、Bit Crusher）。核、型号、面板的对照表在 `docs/validation/2026-12-02-phase3b-drive-topologies-results.md`；原有四种通用驱动仍用各自的结构，逐样本不变。参数规则：
- 每个参数 ID 在所有目录驱动里只有一个含义、范围和显示名（`topology_drives_show_their_own_controls` 检查）。驱动量：`gain`／`drive`／`distortion`／`fuzz`／`sustain`／`boost`（0–10）；输出：`level`／`volume`／`output`（dB）；`tone` 0–100 % 由暗到亮；`filter` 顺时针变暗；`bass`／`treble`／`low`／`lo_mid`／`hi_mid`／`presence`／`bright` 0–10、默认 5 即平直（测试检查）；双峰的提升量用 `low_peak`／`high_peak`；顺时针衰减的 Bass／Treble 用 `bass_cut`／`treble_cut`。与箱头同名的 ID（如 `volume`、`bright`）含义可以不同：显示名是按 ID 全局取的，所以只用两边都合适的显示名。
- Expert 页：`ex_input`（乐器／线路电平开关，旧 `input`，60 ms 过渡）、`ex_low_cut`（旧 `low_cut`，20 Hz 时实际是 1 Hz 高通，不要用锁存之类文档之外的状态）。
- 与过采样支路相混的干净部分必须经过同样的上下采样滤波器（`aligned`），否则会梳状抵消；分频后的混合要在两段之间混，不要拿原始干声与分频后的和相混（分频点会抵消）。每个核都隔直（5 Hz；吉他的音不对称，对称削波也会出直流），贝斯前级的低频段不经过隔直。
- 9→10 迁移：旧 Drive 到型号的驱动量控制，旧 Level 到输出控制，旧 Tone 只到有 Tone 旋钮的型号，其余丢掉（例如 Treble Boost 没有输出旋钮、Bit Crusher 没有驱动量）；不做方向相反的映射。被删的驱动型号也在这一步换成保留型号。
- 旋钮和开关在有音频之后至少用 20 ms 过渡，滤波器在过渡中每 4 帧重算；音频线程不分配，静音不出非规格化数（`topology_drives_*` 测试）。

**目录精简（12-01）**：见 `docs/validation/2026-12-01-catalogue-trim-results.md`。正式目录只保留本人确认的精选 208 款（私人目录 `product info/16`、`17`、`18`）：箱头 57、驱动 20、其余 14 个效果模块 131（Reverb 15／Delay 14／Chorus 12／Flanger 11／Phaser 9／Wah 7／Compressor 10／Tremolo 7／Multitap 12／Matrix 12／Dense 9／Pitch 6／Gate 4／Enhancer 3；原不足 7 款的不硬凑），加上原有基础类型。
- **类型 ID 不变、永不复用**：入选型号沿用目录编号的类型 ID（`head.m335`、`drive.m074`、`reverb.m042`…）；删掉的编号不再分给任何型号。
- **显示编号连续**：标题前的编号是模块内的新序号，两位、无跳号（箱头 01–57，原有三种 58–60；驱动 01–20，原有四种 21–24；其余模块的原有类型排在该模块型号之后，如 `reverb.room` 16、`delay.digital` 15）。编号只用于显示和浏览器检索，不是身份；型号的身份永远是类型 ID。
- **命名**：名称用精选表的“新 BESSEL 名称”：谐音品牌名＋微调个位字母或数字（如 JCM 900→JCN 901、TS-808→TS-809），不含真实品牌全名，不超过 23 字符。测试用私人品牌词表的 FNV-1a 哈希检查名称（`hasBrandWord`），词本身不进仓库；颜色等普通词（如 Orange 指踏板颜色）不在表里。
- **被删型号**：旧预设、旧工程里引用的被删型号在解码时（`state_codec.cpp` 的 `replaceRetiredModels`，迁移之后）换成列给它的保留型号（`retired_models.hpp`），存储值和绑定全部保留，音色变成保留型号的；`migrated` 标记为真。替代型号必须与被删型号的参数完全相同（否则存储值或绑定指向不存在的参数，整个状态打不开）：同模块；合唱与镶边共用一个结构、控制随配音种类（合唱／镶边／颤音）而不同，所以还要同种类，合唱目录里的镶边配音没有保留的同类时换成保留的镶边；在此之上优先同组（驱动为同家族、箱头为同风格），该组全删时取同模块任一型号；最后取目录编号最近的。所以替代可能换前级（增益档）或混响结构，只保证参数相同、能打开。`retired_models_open_as_their_kept_replacement` 用真实参数表逐对检查。编码器拒绝未知类型，所以新文件不会再写出被删型号。
- **生成**：三个私人脚本（`09`、`11`、`14`）照旧先算出完整目录的配音（入选型号的配音与精简前逐样本相同），再由共用的 `product info/19-精选目录筛选（私人）.py` 按精选表筛选、改名、重排编号并生成被删型号表；不要手改生成的 `.cpp`。私人对照表 `08`、`10`、`12`、`13`、`15` 仍是完整目录的对照，不随精简改变。
- **浏览器**：每个模块都在一页 16×4 之内，所以目录装得下一页时没有编号范围按钮（`ModelBrowser::ranges()` 为 0），搜索框里输入编号或编号范围仍按标题编号定位；分组按钮和风格只列有型号的（精简后混响的 Sfx、矩阵与密集的倒放组等已空），由 `editor_model_browser_offers_no_empty_filters` 守住。

**目录效果型号（11-29 起，12-01 精简）**：目录 07 的条目按模块做成型号（见 `docs/validation/2026-11-29-reverb-models-results.md` 等）：类型 ID 是 `<模块>.m###`（数字 = 该模块在目录中的行序），用模块现有结构加一行配音（`effect_models.hpp`／生成的 `effect_models.cpp`，私人脚本 `product info/14-…py`），原有类型逐样本不变、标题编号排在该模块型号之后。只有在现有结构上能做出差别的条目才做；需要新算法或素材（箱体 IR、NAM 捕获、倒放）的不进选择器。12-01 起只保留精选的 131 款，数量与编号见上面“目录精简”。

## 宿主自动化

模块参数的宿主自动化见 `docs/validation/2026-11-12-host-automation-results.md`：用 `requestEditorAutomation` 分配／释放 Host Slot（001 固定给 Gain），被自动化的参数由宿主参数驱动；调用宿主通知前必须先放开处理器主锁。

- **多个手势（12-03）**：处理器可同时开着多个宿主手势，按（实例、参数、槽）区分；重复的开始忽略，结束按匹配关闭，空 ID 的结束关闭全部（只在编辑器析构时用）。结束时用开始时记下的目标和参数，不要用结束时控件当前指向的（拖动中目标可能已变）；各面板只关自己的手势。
- **对数参数的宿主读回（12-03 修正）**：被自动化的对数参数，编辑器显示的值按对数映射从宿主值换算（以前按线性换算，显示错，声音不受影响）。

## MIDI 与 Control Map

第 3 步结果见 `docs/validation/2026-11-19-midi-control-map-results.md`。

- **Control Map**：映射存在 `ControlDocument::bindings`（schema 4），在每个 Scene 中都生效，关闭 Scene 时也生效（运行时编进每个 Scene，或编进一个 ID 为 "" 的隐藏 Scene）。同一参数不能既在 Control Map 里，又被某个 Scene 自己的绑定占用。
- **音频线程**：CC 经 `RealtimeEngine::process` 的 `PhysicalEvent` 进入，不经 `postControl`。
- **编辑**：一律用 `requestEditorMidiMap`，走 `startGraphJob`，可撤销。图编辑后，失去目标的映射由 `dropStaleMaps` 删除。
- **插件目标**：
  - AU 必须保持 `aufx Bssl Hnkl`、不收 MIDI（`bessel_plugin`）；
  - VST3 用同一组代码并接收 MIDI（`bessel_vst`），第 11 步起也发送 MIDI（场景 MIDI）；
  - 并存的 `aumf` 试验版（`bessel_midi_au`，Bsmc）只暂存，不安装，同样收发 MIDI；
  - `NEEDS_MIDI_OUTPUT` 跟随各目标的 MIDI 输入设置；MIDI 输出不改变 AU 类型（只有 MIDI 输入会把它变成 aumf）；
  - `desktop_plugin_identity` 守住这三个身份；
  - 不要给 `bessel_plugin` 打开 `NEEDS_MIDI_INPUT`，否则 JUCE 会把它变成 aumf。
- **Program Change**：由处理器拥有的线程处理，只在 prepare 之后运行，prepare／release／销毁之前先 join；只有收到 PC 时才调用 `readEditorState`。
- **Standalone MIDI**：设备名只在启动和打开 Global Setup 时列出（不打开），随音频设备一起打开；经固定的无锁队列交给音频回调，不能加锁。

## 滤波与均衡、对数参数

第 4 步结果见 `docs/validation/2026-11-19-filters-eq-results.md`。

- **对数参数**：频率参数设 `ParameterDefinition::logarithmic`（最小值必须大于 0，且不能是离散值）。旋钮、宿主槽和 MIDI 映射都在对数刻度上移动。不要把原有的线性参数直接改成对数，那会改变旧宿主槽和旧绑定的含义，必须先做迁移。
- **迁移中的类型变化**：迁移步骤可以改变模块类型（`TypeChange::newType`）。从线性参数移到对数参数的绑定，要设 `BindingTarget::linear`，保持原来的扫动曲线。
- **参数名 `gain`**：只有 `utility.gain` 的 `gain` 从节点上存的值起步。效果模块可以用 `gain` 作参数名。
- **检查器旋钮（11-29 本人要求）**：小旋钮，两行各 8 个，一页 16 个；放得下就全部放在一页、不分页（箱头 15 个一页）。放不下的模块按功能分标签页（`knobPages`）：同组参数（`b1_` 段、`t2_` 抽头、`v3_` 声部；其余为 Main，排最前）不拆开、从有空位的行开始，一个标签页放得下几组就放几组，按组命名（“Band 1-2”“Main, Tap 1-2”）。数值框随窗口缩放。不要回到固定 6 个一页或上一页／下一页按钮。
- **EQ 曲线（12-03，Phase 5，schema 仍为 10）**：结果见 `docs/validation/2026-12-03-phase5-visual-eq-global-eq-results.md`。
  - 曲线画布在 `EqCurveView`（不要写进 `BesselEditor.cpp`），参数化 EQ 卡片和 Global EQ 共用。曲线只用 `peqBandResponseDb`／`peqResponseDb` 算；它和 DSP 共用 `designPeqBand`，改滤波器设计只改这一处，不要在界面里另写一套公式（`peq_curve_is_the_measured_response` 对照实际渲染）。
  - JUCE 只把可见性变化通知给变化的那个组件：曲线的计时器在自身可见且在窗口里时一直走，被父组件或最小化挡住时慢速空转、不读数据。
  - 背景频谱来自模块的 `SignalTap`（处理器的 `analysers()` 给 `eq.parametric` 接上），在消息线程上约 15 Hz 读取，只在画布和所有父组件可见、窗口未最小化时运行；不要把 FFT 或平均挪进音频回调。频谱取自旁通淡变之前的输出。
  - 指针编辑只发参数名（`bN_freq` 等），经 `requestEditorParameter`，拖动是一次宿主手势（频率和增益各一对开始／结束）；Option 拖动和滚轮只改 Q（仅 Peak）；右键菜单平铺。目标变化、行重建、窗口关闭前先 `cancelDrag` 结束手势。
  - 参数编辑不是撤销步骤（与旋钮相同）；频段改成高通／低通或改斜率会清滤波器状态、出咔嗒（参数化 EQ 原有行为，Global EQ 同样，12-03 待本人决定是否改）。
  - 双击空白：打开离点击处最近（倍频程）的关着的频段；全开时移动最近的频段。

## 预设 Schema 演进

`currentPresetSchema`（`include/bessel/domain/control_document.hpp`）当前为 10。预设和 DAW 状态都带写入时的 schema；解码时 `parameter_migration.cpp` 逐步升到当前版本，其余代码只见当前版本。正式编码器只写当前版本；读取旧版本时，它出现之前的字段不读、取默认值（`state_codec.cpp` 的 `Reader`）。测试专用的 `encodePresetAsSchema`／`encodeDawStateAsSchema` 可以按旧版本写出，写之前检查该版本还没有的字段为空，否则拒绝。

| Schema | 新增或改变 | 旧文件读入时 | 迁移步骤 | 记录 |
| --- | --- | --- | --- | --- |
| 1 | 首个保存格式 | — | — | `docs/validation/2026-11-08-m3-results.md` |
| 2 | Compressor 改用参数索引的范围与默认值 | 换算值，声音不变 | 1→2 换算 | `2026-11-19-parameter-migration-compressor-results.md` |
| 3 | 其余模块改用参数索引的范围与默认值（如 Gate 加 Expander 模式） | 换算值，旧模块行为不变 | 2→3 换算 | `2026-11-19-step1b-parameter-index-results.md` |
| 4 | Control Map（`ControlDocument::bindings`） | 读作空 | 3→4 无换算 | `2026-11-19-midi-control-map-results.md` |
| 5 | 三段 EQ 改为 Parametric EQ（`eq.three_band`→`eq.parametric`，类型变化）；绑定的 `linear` | 换类型并换算，声音不变；线性扫动保持 | 4→5 换算 | `2026-11-19-filters-eq-results.md` |
| 6 | `AssetReference::role`（Cab 的 B 麦） | 读作空（主文件） | 5→6 无换算 | `2026-11-19-amp-cab-results.md` |
| 7 | Channel、Scene Ignore／Revert、Modifier、宏 Control Map 条目、场景 MIDI | 读作空或关闭（Revert 关） | 6→7 无换算 | `2026-11-25-performance-controls-results.md` |
| 8 | Performance 页（`ControlDocument::performance`） | 读作空 | 7→8 无换算 | `2026-11-25-performance-global-results.md` |
| 9 | IN／OUT 行（`RigDocument::inputRows／outputRows`） | 各接口对在自己的行 | 8→9 无换算 | `2026-11-27-glass-cables-ports-results.md` |
| 10 | 57 款精选箱头、20 款精选驱动与 3C 的重点效果（10 款压缩、7 款颤音各自的核；2 款单旋钮与 2 款 vibe 移相、2 款弹簧与 2 款板式混响的面板；7 款延迟加的控制）改为各自的面板（Main／GEQ／Expert，`amp_topologies.hpp`、`drive_topologies.hpp`、`effect_topologies.hpp`） | 型号有的控制保留旧值（旧值等于旧默认值时取新默认值；绑定范围、Performance 限值和宿主槽位置按原值换算，保持顺序），没有的丢掉，新控制取默认值；被删箱头、驱动型号（以及控制有变的压缩、移相、混响型号的被删 ID）在这一步换成保留型号；延迟只加控制，旧值照原样、新控制取型号原来的固定值；声音按新核改变 | 9→10 换算（每个型号一条，含 278 个被删箱头 ID 和 67 个被删驱动 ID；旧默认值冻结在 `parameter_migration.cpp`）；同时换算 Channel、Modifier 目标与 Performance 页 | `2026-12-02-phase3-topologies-and-controls-results.md`、`2026-12-02-phase3b-drive-topologies-results.md`、`2026-12-02-phase3c-effect-topologies-results.md` |

预设标签与收藏（12-08）也没有升 schema：标签按位置存在预设库的 `preset-tags.json`（`PresetTags.hpp`，经库的 extras 读写、库锁下整体替换、冲突重试，损坏的文件不覆盖），收藏存在本用户的 AssetLibrary（按库路径和位置），都不进预设本身。以下改动没有升 schema，因为默认值逐样本不变：输入端点的声道与门限（11-19）、输出端点的 Stereo／Mono 与静音（11-27）、目录型号（新类型 ID，旧类型逐样本不变）、精选箱体（12-03：新类型 ID `cab.m###`，`cab.ir`／`ir.player` 逐样本不变，没有新的序列化字段）、Split 的 mode／balance／crossover 与 Merge 的 pan_a／pan_b／invert_b（12-01）、四条轨道（12-01：Split／Merge 的间隙存在已有的 `layoutSlot` 字段，其余由图读出）。

## 动态模块与参数平滑

第 5 步结果见 `docs/validation/2026-11-19-dynamics-results.md`。

- 会改变滤波器或增益的参数（交越频率、驱动、门限）必须平滑，或者由模块自己平滑过渡。滤波器沿用旧状态却立即换成新系数，会产生很大的爆音。
- 新模块的测试要包含“参数突变不产生咔嗒声”的检查，见 `effects_dynamics_parameter_changes_do_not_click`。
- 电平参数的最低值用作静音（`volumeMuteDb`）。

## 延迟、调制与空间模块

第 6、7 步结果见 `docs/validation/2026-11-19-delays-results.md` 和 `docs/validation/2026-11-19-modulation-space-results.md`。

- **延迟时间的改变**：用交叉淡化，从旧读取位置淡到新读取位置（`FadeTime`、`LayoutFade`）。不要在大范围内移动读取头，那会扫过音高并产生咔嗒声。
- **多抽头布局**：抽头的位置和增益在设置变化时算一次，不在每个采样里算。线路还从未听到声音时直接切换，不做淡化。
- **会改滤波器的参数**：交越点、分频点、共振音高要平滑过渡。被调制的谐振器用状态变量滤波器（TPT SVF），不用直接型双二阶。
- **混响**：`type` 为 0（Room）时必须与以前逐样本相同；换类型时淡出、重置，再淡入。
- **反馈环**：极小的值置 0，避免非正规浮点数。
- **单声道节点**：各抽头直接相加，不加声像；转箱用第一支话筒。

## 箱头、箱体与素材模块面板

第 8 步结果见 `docs/validation/2026-11-19-amp-cab-results.md`。

- **素材模块的参数**：NAM、Cab、IR 播放器的参数也只在 `effectParameters()` 定义，包装类（`makeAmpPanel`、`makeCabControls`、IR 播放器）从那里取。不要在控制运行时或编辑器里为它们写“只有 bypass”之类的特例。
- **旧音色不变**：给素材模块加参数时，每一级在中性值（或第一次使用前）都要完全跳过，让 `tests/fixtures/v5-assets` 的渲染逐样本不变。0 dB 的双二阶不是逐位直通。
- **用过的滤波器继续运行**：频段回到中性值时不要清空或截断其状态，那会咔嗒。
- **开关类参数**：控制运行时发开关时不带平滑帧数。模块有过声音后，开关必须自己淡变，只在加载时（还没有声音）直接切换。测试按参数定义里的平滑帧数发事件，不要一律用 64。
- **平滑计时**：每 16 帧重算滤波器的计数要跨调用累计，不要每次 render 从 0 开始，否则过渡速度随宿主块长变化。
- **一个节点多个素材**：素材按（节点、角色）区分，空角色为主文件，`b` 为 Cab 的 B 麦。处理节点素材的地方（替换、删除、复制、排序、编辑器视图）都要按角色处理，不要假设每个节点只有一个文件。
- **IR 播放器与 Cab**：IR 播放器按文件原样播放；Cab 归一到单位能量。不要把两者合成一个类型。
- **精选箱体（12-03，Phase 4，schema 仍为 10）**：结果见 `docs/validation/2026-12-03-phase4-visual-cab-results.md`。
  - 14 款 `cab.m001`–`m014`（`cab_models.hpp`／`src/modules/cab/cab_models.cpp`）不需要文件也能发声，分 1x12／2x12／4x12／Bass 四组。12-08 起 Cab 与 NAM Amp 的浏览器分 Factory／User 两边（`ModelBrowser::Shelf`）：Factory 是目录箱体，User 是素材库（`AssetLibrary`）里的文件，条目的类型写成 `file:` 加路径；User 文件让目录箱体变成带该文件的 `cab.ir`、让 Cab IR／NAM 换文件（`requestEditorModuleAsset`）。Import 把文件加进素材库并用上，Export 只导出 User 文件（原厂箱体不导出，本人 12-08 决定）。NAM Amp 只有 User 边。原来的第 15 项 Custom IR 由 User 边代替。
  - 结构：箱体低频（高通带隆起、箱体共振、开背抵消凹陷、低中）用双二阶；锥盆峰、分裂凹陷、滚降与细结构用按毫秒定长的最小相位体脉冲（任何采样率都在同一组 Hz 上设计，44.1／96 kHz 与 48 kHz 响应一致）。两者合起来归一到单位能量。
  - 两支话筒各有 6 种配音（`cabMicNames`）、Axis 与 Distance，混合沿用 `makeCabControls`（电平、声像、极性、延迟、高低切、Single／Dual）。`CabControls` 只把 `mic_a*`／`mic_b*` 转给话筒源；`cab.ir` 从不发这些 ID，必须逐样本不变。
  - Distance 带物理传播延迟（`cabMicMsPerInch` × 最多 `cabMicMaxInches`），用四点拉格朗日读延迟线，0 % 时正好是当前样本（不加延迟）；延迟有自己的平滑，不跟 64 帧参数平滑走。
  - 说明不得说成对某个实物箱体、话筒的仿真或对比。名称遵守“目录精简”规则（单元测试查品牌词）。
  - 实例名是 `spkr`（显示 SPKR），不要用编辑器特殊处理的 `cab`。
  - 多点 IR 网格（`cab.grid`，`prepareCabGrid`／`makeCabGridModule`）是为以后自有或授权的多点 IR 包准备的引擎，现在没有类型使用它；不要把未授权的第三方 IR 提交进仓库。网格点在准备阶段转最小相位并各自归一到单位能量；音频线程只做共享输入历史上的双线性加权（每 64 帧块从块首权重交叉淡化到块尾权重），不随网格大小增加分配或状态。
  - 编辑器：精选箱体的放置画布在 `CabStageView`（不要写进 `BesselEditor.cpp`），占旋钮卡前三列，旋钮按 Mic A／Mic B 两页排在后五列；拖动一次只改一个参数，经 `requestEditorParameter` 并包在 `editorParameterGesture` 的开始／结束里；画布的值只来自编辑器读回的状态。
- **宿主不送音频时的旋钮编辑（12-03）**：没有映射到宿主槽的编辑（`manual` 命令）送进引擎后，到引擎应用前也算“等待中”（`manualWaiting`），静默期后编辑器读状态时会跑静音块把它应用。以前只有图、映射和积压算等待，旋钮编辑要等宿主重新送音频才生效。处理器关闭时清掉它；跑完一轮静音块（音频没有回来）仍未应用，就当作被引擎拒绝（应用时目标已有别的主人），不再等，免得一直跑静音块。
- **箱头拓扑核（12-02，schema 10）**：57 款精选箱头由 `src/modules/amp/amp_topologies.cpp` 的十套核处理（核与型号、Main 旋钮的对照表在 `docs/validation/2026-12-02-phase3-topologies-and-controls-results.md`）；原有三种通用箱头仍由 `Head` 处理并逐样本不变。核的分配与面板写在 `amp_topologies.cpp` 的型号行里（手工维护，不由私人生成脚本生成）；每个型号的配音（增益偏移、偏置、耦合与顶部低通、固定搁架与中频峰）仍取自生成的 `HeadModel` 表。参数规则：
  - 每个参数 ID 在所有箱头里只有一个含义、范围和显示名（单元测试检查）；Main 只放该型号原型面板上的控制，最多 16 个。
  - `geq_<Hz>` 是五段图示均衡（只在前置网络核上），`ex_` 是 Expert 页（每个箱头都有）；编辑器的 `knobPages` 把它们各自放在单独一页（GEQ、Expert），即使旋钮总数不到一页。
  - 三旋钮无源音调网络的响应由网络节点方程的行列式算出（双线性变换成三阶 IIR），单元测试用独立的复数节点求解对照；电位器两端不低于其阻值的 0.5 %。
  - 新核：音频线程不分配（无分配测试覆盖全部型号），开关与旋钮改动不咔嗒（`topology_heads_change_without_clicks`），静音不出非规格化数。
- **箱头**：输出要隔直；说明不得说成对某个实物的仿真或已与实物对比（名称规则见下一条“箱头型号”）；实例名用 `head`，不要用编辑器特殊处理的 `amp`、`cab`。
- **箱头型号（11-28 起，12-01 精简）**：见 `docs/validation/2026-11-28-amp-head-models-results.md`。每个型号是独立类型，类型 ID 是 `head.m###`（数字 = 手册目录序号，永不重排、不复用），型号的标题、风格与配音数据在 `HeadModel` 表（`src/modules/amp/head_models.cpp`）；表由仓库外的私人目录生成，不要手改。12-02 起精选型号的声音由拓扑核产生（见上一条），原有三种仍是 `Head` 结构。12-01 起只保留精选的 57 款：标题是两位连续编号（01–57，原有三种 58–60）加精选表名称（谐音品牌名＋微调个位字母或数字，见“Drive 型号”一节的“目录精简”；取代 11-29 的“品牌谐音＋型号音节缩写＋原型数字照原样”）。私人对照表 `product info/10-箱头型号对照表.md` 仍是完整 335 款目录的对照。`head.clean`／`edge`／`high_gain` 的各固定级保持中性，必须逐样本不变。编辑器：添加菜单里箱头只有一项“Amp”（NAM Amp 不进这个族）；选中箱头后，卡片里的型号按钮打开型号浏览器（`ModelBrowser`：按名称自然排序，增益、风格筛选（只列有型号的组和风格），模糊搜索，搜索框里输入编号或编号范围按标题编号定位；一页 16×4 铺满，目录装得下一页时没有编号范围按钮；各页并排、随手势或拖动连续滑动，松手停在整页上，滚轮一格一页；滚轮上滑／手势左滑到下一页、下滑／右滑到上一页，与系统滚动方向设置无关；左键选中不关、右键选中并关闭），不要换回下拉框或翻页按钮。名称（编号之后）不超过 23 个字符。

## 路由与工具模块

第 9 步结果见 `docs/validation/2026-11-20-routing-tools-results.md`。

- **端口只在 `effectPorts` 定义**：描述符、图编辑和编辑器都从这里取。轨道走第一个输入／输出，其余输入是辅助输入（见“网格路由：四条轨道”）。
- **多端口模块**：放进格子就接在轨道上（第一个输入／输出）；其他输入在卡片里选来源，其他输出只能作辅助输入的来源。删除时轨道接通，辅助连接一起去掉。
- **多端口模块不用 `Effect` 基类**：`Effect` 只有一进一出。它们各自实现旁通，旁通时输出什么要写在类的注释里。
- **编辑器读模块状态**：一律经过处理器拥有的 `TapBoard`，按实例 ID 取，不直接碰 DSP 对象。桌面层用注册表扩展接上取样缓冲。
- **按钮型参数**（单位 "button"）：
  - 只在 0 → 1 时动作，模块运行之前收到的值不算；
  - 不进入 Scene；
  - 编辑器发 0 之前，要等处理器至少跑过一个音频块。
- **内部总线**：
  - 按 plan 建立，不经过注册表共享；
  - 含发送或返回模块的 plan 每次最多处理 `internalBusDelayFrames` 帧，保证延时恒定；
  - 不要为别的模块改分块上限。
- **Control Map 的等分**：只用于单位为 "segment" 的参数。其他选项参数必须保持四舍五入，因为旧工程恢复时会按保存的 CC 位置重新映射。

## 音高类模块

第 10 步结果见 `docs/validation/2026-11-21-pitch-results.md`。

- **模块里的音高检测**：用 `RealtimePitchTracker`。
- **第二输入口**：声码器的调制端、音色匹配的参考端都是 `effectPorts` 里的第二个 audio 口，作为辅助输入在模块卡片里选来源（例如 IN 2，`setAuxInput`）。第一口放载波或本地信号，它走轨道，旁通和删除时保留的是它。
- **存在工程里、由处理器生成的数据**（如音色匹配的曲线）：存成单位为 "curve" 的参数，不出旋钮，不进 Scene。写回用 `requestEditorParameters`，要么全部写入，要么全不写。
- **移调为 0 时直接输出原信号**：移调器在比例为 1 时仍有延迟，与干声混合会产生梳状滤波。
- **按实例保存的采集状态**（如音色匹配的采集）：图编辑会重建模块，所以模块总是从 `TapBoard` 给它的状态接着来，在第一次运行时读取，不能在构造时清零。采集什么时候结束由处理器决定（`forgetToneMatches`）：图编辑只保留候选 rig 里还在的实例，新文档全部结束，采样率变化全部结束。新增发布新文档的入口时也要调用它。
- **演奏中的参数改动**：即使改动没有平滑帧数，模块在运行中也要平滑过渡；不要在增益回到 0 时跳过或清空滤波器。

## 演奏控制（第 11 步）

第 11 步结果见 `docs/validation/2026-11-25-performance-controls-results.md`。

- **一个参数只有一个主人**：MIDI 映射、宏目标、Modifier 目标、宿主槽、Stomp、Scene 自己的绑定互不重叠。每个编辑入口（`requestEditorMidiMap`／`requestEditorMacro`／`requestEditorModifier`／`requestEditorAutomation`）都要检查其余几类；新增占用参数的入口时同样检查双向。
- **先检查再接受**：凡运行时编译会拒绝的情况（离散参数要整数、曲线 0–64、绑定预算、Modifier 目标上限 16），请求函数在接受前就要拒绝，不能让后台任务失败。绑定预算用 `withinBindingBudget`：Control Map 的条目在每个 Scene 里各算一次，宏条目按目标数算。
- **Channel**：Scene 值 > 所选 Channel 的值 > 基础值。删除模块时，`forgetControls` 连同它的 Channel、Scene 的 Channel 选择、Scene Ignore、Control Map 条目和 Modifier 目标一起删掉（新模块可能拿到同一个 ID）。设为 Scene Ignore 时，模块当前所用的 Channel 成为基础 Channel。
- **Modifier**：
  - 按从流开始计数的 32 帧网格推进（`modifierInterval`），引擎在块内的网格点上与宿主事件按偏移合并，所以与宿主分块无关；
  - 输出叠加在 `refresh()` 里，不写入基础值、Scene 值或 Channel 值；宿主槽优先；
  - 目标必须是模块会平滑的数值参数（`smoothingFrames > 0`，不是选项、开关、按钮或曲线）；
  - 事件缓冲为网格点预留空间，但永远给宿主事件留位置；
  - 包络跟随只听主输入（通道 0–1）。
- **宏**：可以放进 Control Map（schema 7）。宏手动移动时，若任一目标被宿主占用，整笔拒绝。模块删除后没有目标的宏连同它的映射一起删除。
- **场景 MIDI**：只在 Scene 命令进入一个 Scene 时发送（加载不发；重选同一 Scene 只在“重发”打开时发）。音频线程经 `RealtimeEngine::takeSceneMidi` 取一次，写在 `processBlock` 输出 MIDI 的第 0 帧。空闲应用、prepare 预滚和离线恢复都丢弃，不会晚发。收到的 MIDI 永远不转发（空块、抢不到回调和宿主旁通时都清空输出）。
- **Scene Revert**：默认关闭（编辑留在 Scene 里，与以前相同）；打开后，离开或重选一个 Scene 会丢掉进入以来的编辑（Scene 值和 Channel 选择，不含 Channel 自身的值）。“保存值”指进入该 Scene 时的样子，不是最近保存的预设（11-25 本人决定）。

## 演出与全局（第 12 步）

设计取舍见 `docs/design/2026-11-25-step-12-performance-global-design.md`，结果见 `docs/validation/2026-11-25-performance-global-results.md`。

- **数据放在哪里**：
  - Song、Setlist、脚踏布局放在预设库文件夹的 `performance.bessel-set`，用 `PresetBank::readExtra`／`writeExtra` 在库锁下整体读写；
  - 本机设置放在 `Global Setup.json`（`GlobalSetup`），测试用 `BESSEL_GLOBAL_SETUP` 或 `BESSEL_ASSET_LIBRARY` 隔离；
  - Performance 页放在预设里（schema 8 的 `ControlDocument::performance`）；
  - 写文件时不持有处理器主锁。
- **段落召回**：只经 `requestEditorRecall`。
  - 当前绑定的位置只切 Scene，保留编辑，发场景 MIDI；
  - 其他位置用 `requestEditorLoadPreset` 的 `scene` 参数直接在目标 Scene 打开，不先响默认 Scene，也不发场景 MIDI。
- **脚踏开关**：
  - 音频线程只把外接控制器的按下／松开写进固定大小的单生产者单消费者环，被开关占用的 CC 不进 Control Map；
  - 短按、长按的判定和动作执行都在已有的 Program Change 线程里，不新增加载线程或引擎入口；
  - 屏幕开关直接调用 `requestEditorSwitch`。
- **一个 CC 只有一个主人**：开关占用的 CC 不能再映射（参数映射与宏映射）；当前声音已映射的 CC 不能设为开关；以后加载的预设若有冲突，开关优先，Control Map 窗口标出该条不生效。开关 CC 限 1–119 且不是 32（Bank Select 和宿主停止键发的通道模式消息不能做开关）。
- **Performance 页**：它是视图，不是参数的新主人。改值走 `requestEditorParameter`（限在上下限内），增删走 `startGraphJob`（可撤销）；删除模块时由 `forgetControls` 一起删掉。
- **只在独立版生效的全局处理**：输入校准和 Global EQ 在 `StandaloneBridge` 里做。音频线程只 try_lock 取新设置，取不到就下一块再取。插件里不做，否则同一个工程在不同机器上声音不同。
- **Global EQ（12-03，Phase 5，取代三段监听 EQ）**：
  - 每个输出对（OUT1–OUT4）五段，各段 On、Type、Slope、Freq、Gain（±12 dB）、Q，外加每路总开关；只存在 `Global Setup.json` 的 `outputEq`，绝不进预设、DAW State 或撤销历史。旧文件的 `monitorEq`（三段）读成 OUT1 的 1–3 段（Q 最低 0.2），4–5 段关闭，OUT2–4 关闭；两者都在时以 `outputEq` 为准；只写 `outputEq`。
  - 处理用四个内置 `eq.parametric`（与模块同一套滤波器和平滑），`prepare` 时立即套用当前设置；回调只 try_lock，非有限样本时复位并静音该路，不分配。
  - 写文件的各处只改自己的字段：`GlobalEqPanel::store` 先读文件、只换正在编辑的那一路；独立版的 Global Setup 保存先重读文件、只写自己的字段。拖动中只把正在编辑的那一路推给音频（`onLive(pair, eq)`，独立版合并进自己持有的四路，文件变化时不覆盖正在拖动的那一路），手势结束才写文件；写失败要提示、保留未保存状态。曲线按设备实际采样率画（`setOutputSampleRate`，取桥接器 `preparedRate()`，不是会话里请求的采样率）。
  - 插件里面板可看可改（改的是本机文件），但不处理、也没有频谱；面板说明写明“Standalone only”。入口：Tools → Global EQ… 面板（OUT 1–4 标签）和 OUT 标记检查器的 `Global EQ (this machine)` 标签。
- **后来补做的规则**：
  - 预设专用布局在载入任务提交时才换（载入失败不换）；只有有专用布局的预设才换布局，同一布局保持当前页，手动选的布局不被没有专用布局的预设覆盖；
  - 锁定式开关没有长按（请求时拒绝；旧文件读入时去掉）；音频线程对锁定式开关不按“重复”丢弃；
  - 宿主自动化的旁通由脚踏切换时，在消息线程上按宿主参数当前值切换，忙时重试，换了 rig 就放弃；
  - Performance 页滑杆拖动是一次宿主手势；行重建或窗口关闭前先结束未结束的手势；
  - 独立版 MIDI 输出：音频线程只写固定大小的队列，后端自己的线程发送；停止时先停设备再 join 发送线程，开始时丢掉旧消息；
  - 输出静音不保存（启动时总是不静音）；Global Setup 的其他修改不改变用户手动调过的窗口大小。
- **备份与导入**：
  - 导入一定先预览，已占用的位置和本机设置默认保留，只有勾选才替换；
  - 预览之后被改过的位置不替换；
  - 不认识的格式什么都不改；
  - 测试只用临时目录。

## DI 试听与等响 A/B（Phase 6，12-03）

设计 §13.1。证据：`docs/validation/2026-12-03-phase6-di-audition-results.md`；打磨清单：`docs/validation/2026-12-03-listening-pass-checklist.md`。

- **组成**：
  - 核心 `include/bessel/engine/audition.hpp`、`src/engine/audition.cpp`：解码后 DI 的检查（单声道或立体声、0.25 s–5 min、8–384 kHz、全有限）、离线重采样（Kaiser 窗 sinc，制表）、哈希，以及音频线程上的 `AuditionPlayer`。
  - 处理器：`BesselProcessor::audition*` 与 `readAudition`。
  - 界面：`AuditionBar`（Tools → DI Audition，网格底部的一条）。
  - 都不写进预设、DAW State、Global Setup 或撤销历史；DI 路径也不保存。
- **播放**：
  - 只有 `auditionPlay(true)` 会开始播放：加载、`prepareToPlay`、宿主状态、打开编辑器都不会；`prepare`、宿主 `setStateInformation`、新加载、Reset、关闭工作台或编辑器都会让它停止。
  - 播放时 DI 替换主输入，所有实时输入（主输入、IN2 侧链、IN3／IN4）一起淡出；开始、停止、每次跳转（Loop 回绕、Loop 改变、Restart）都是 10 ms 直线交叉淡化。直线交叉淡化保证“整周期 Loop 原样连续”，不要换成等功率。淡出的一侧要读过终点，所以终点离素材末尾不到一个淡化长度的 Loop（包括默认的整段）提前一个淡化长度结束。
  - DI 在 `render` 开头、电平表和调音表读输入之前写入；独立版的输入校准在处理器之前做，所以 DI 不会再被校准一次。
  - 空闲应用和离线渲染（`isNonRealtime`）都不给 DI。
- **实时安全**：
  - clip 由消息端的 `shared_ptr` 持有，音频线程只在 `try_lock` 下读裸指针，抢不到这一块就是静音；换 clip 在非音频线程，旧 clip 也在那里释放。
  - 解码与重采样在处理器拥有的 `jthread` 里做，线程本身由 `auditionLoaderMutex` 管：锁顺序为 auditionLoaderMutex → auditionMutex → assetLifecycle → mutex。加载线程结束时要取 auditionMutex，所以持有 auditionMutex 时不得 join 它。
  - `prepareToPlay` 和析构先停止并 join 加载线程，然后才 `prepare` 播放器、取主锁。采样率改变时按新采样率重新转换；正在加载的文件（`loading`）重新加载，不退回到上一个 DI。转换期间不能播放。
  - 加载失败时旧的 DI 也一并移除：工作台显示的就是会播放的。
  - 会通知宿主的调用（`readEditorState`）在取 auditionMutex 之前做，防止宿主同步回调 `setStateInformation` 时死锁。
  - 音频线程不分配（`audition_audio_thread_does_not_allocate`，以及处理器、桥接器的 `AllocationProbe` 用例）。
- **测量与补偿**：
  - 测的是链末端主输出（补偿之前），K 加权（BS.1770 预滤波＋RLB 高通，各声道相加，无门限），只算完整的 Loop 遍数，且至少 2 s。
  - 只在 DI 完全在响、该块没被门控时测；每次重新开始（换了 rig 请求、引擎控制修订号变了即拧了旋钮、Loop 长度变了、Restart、Capture／切换）先跳过 0.5 s 预热。改 Loop 或加载新 DI 时清掉两个槽的读数：不同素材的电平不互相比较。
  - 读数带 `applied`（rig 请求号）和 `generation`（`restartLevel` 计数），只有两者都对得上时才记到当前槽，旧读数不会被当成新槽的读数。
  - Match：B 的补偿为 A 减 B，限 ±18 dB；任一槽未测好或低于 −70 dB 时拒绝并说明原因，开着时重新测得太小也让补偿回到 0；B 补偿后峰值超过 −0.5 dBFS 时提示可能削波。补偿只作用于主输出末端、只在 DI 播放时（停止后实时输入不被补偿），20 ms 斜坡，不改任何参数。
- **A／B 与零污染**：
  - Capture 存当时的宿主状态字节和它的键（`auditionKey`），以及当时的预设库绑定（等待中或忙时拒绝）。键只含用户设定的东西：三个引擎计数置 0，运行中的回读（Modifier 下的实际值、参数来源、MIDI 绑定的接管状态、来源是否已连接）去掉，因为恢复会重置它们、音频线程会改写它们。
  - 切换走 `restoreState(…, audition=true)`：与宿主恢复相同，但不清撤销历史（历史项是整个 rig，退回去仍成立）、只丢掉候选 rig 里没有的模块的音色匹配采集、不清预设库绑定。切换时，槽与第一次切换前的 rig 在同一个预设上 Capture 的，绑定该预设；否则解除绑定，保存永远不会写进别的预设。
  - 第一次切换前的 rig 和绑定存在 `auditionOriginal`（主锁下）。`auditionHeld()` 要同时满足三条：original 不为空；`latest` 还是那次切换的请求；切换仍在等待应用，或当前 rig 的键等于所播槽的键（等待期间 `saved()` 可能还是切换前的 rig，不能拿来比较）。满足时 `getStateInformation` 原样写 original，四个预设保存入口都拒绝。
  - 在候选音色上做的任何改动（拧旋钮、宿主自动化、Scene、MIDI、图编辑、载入预设）都让键或 `latest` 变化，original 随之放开并清掉（之后改回原值也不再持有），那就是用户自己的 rig 了：可保存，Reset 不把它改回去。
  - Reset（以及关闭工作台或编辑器）在仍持有时恢复 original 和它的绑定。Adopt：把补偿写进 OUT 1 的 `level.gain`（普通参数编辑；OUT 1 没有电平模块、被宿主自动化或超出范围时拒绝），并放开 original。
  - 宿主 `setStateInformation` 结束整个 A／B 会话；original 只在宿主状态真正载入后才放开，载入失败时仍保存 original。
  - 例外：引擎自己的计数（`ControlFrame` 的 generation、controlRevision、lastSequence）每应用一次 rig 都会前进，宿主的普通恢复也一样，所以 Reset 之后保存的字节只在这三个计数上与切换前不同。测试比较时把它们置 0 再逐字节比较（`audition_ab_session_never_reaches_a_saved_state`）。

## 宿主不送音频与空闲应用

宿主可能长期不送音频块（Logic 停止状态下的非活动轨）：已发布未应用的 Rig 会一直等待。编辑器状态与工程保存都必须在这种状态下正确，测试里要有“恢复后不调用 processBlock”的用例；不要假设 pending 是瞬时的。

宿主不送音频时的空闲应用与宿主参数名见 `docs/validation/2026-11-13-idle-apply-and-host-names-results.md`：引擎只能由 `processBlock` 或 `readEditorState` 的空闲应用运行，二者靠 `consumer` 互斥，音频回调抢不到时输出静音而不等待。自己逐块推进音频的测试程序把 `idleApplyMilliseconds` 设为 −1。

## 调音表

调音表见 `docs/validation/2026-11-13-tuner-results.md`：音频线程只把主输入拷进固定的无锁环形缓冲。

12-08 起（本人要求）：顶栏常驻紧凑调音表（`InlineTuner`：音名居中，两边各 5 个 LED，每格 10 音分，±3 音分内中间两格亮“调准”色），编辑器每 0.1 秒读一次（全屏打开时每次刷新读）。点它打开全屏调音表（点 ✕ 或面板外关闭）。旁边的 Mute 与全屏里的 Mute 是同一个开关，开关全屏不改变它；只在窗口可见时静音，关窗不留静音，也不保存（每个窗口打开时都不静音）。原来的 Thru／“显示时静音”设置和顶栏小读数设置已删除。脚踏切换调音表：打开全屏并静音，再踩关闭并取消静音。A4 仍存在 Global Setup。

## 宿主速度与选项参数

宿主速度与“选项”参数见 `docs/validation/2026-11-13-delay-tempo-sync-results.md`：模块通过 `Processor::setTempo` 得到速度；选项型离散参数的名称只在 `effectParameterChoices` 定义，编辑器显示为步进旋钮。

## Scene

Scene 见 `docs/validation/2026-11-13-scenes-results.md`：每个 Scene 对每个可编辑参数都有显式值（图编辑后由 `completeScenes` 保证），切换只投递 `scene` 控制命令；Scene 一旦开启不可在编辑中移除；显示值、未准备状态的编辑和保存都按“当前 Scene”取值，不要直接读写 `baseValues`。

## 电平与型号选择

电平与型号选择见 `docs/validation/2026-11-14-levels-drive-models-replace-results.md`：输入电平 `g` 与输出电平 `level` 是不上网格的模块（`offGridSlot`），显示在 IN／OUT 圆圈里，不可移动、交换、替换或删除；界面一律用分贝，宿主参数 001 的线性映射与文字往返约定不变。同一类别下的多个型号（Drive、箱头）在卡片的 MODEL 按钮打开的型号浏览器里切换（11-29 起，原为下拉框），走 `replace` 图编辑。检查器标题等纯文字组件不接收鼠标点击（`setInterceptsMouseClicks(false, false)`），并由 `editor_every_visible_control_is_reachable_by_the_pointer` 守住“看得见的控件点得到”。Drive 型号的输出按参考电平自动补偿，见 `docs/validation/2026-11-17-model-menu-and-drive-calibration-results.md`。

## 外观（Night／Day／跟随系统／自定义）

结果见 `docs/validation/2026-11-26-appearance-results.md`。颜色一律按角色取自 `Appearance.hpp` 的 `currentPalette()`（背景、面板、输入框、按钮、线、正文、说明、强调色及其上的文字、旁通、错误、调准），不要再写死颜色；新组件若显式 `setColour`，须在 `BesselEditor::applyTheme` 里随主题重设。外观存在 `Global Setup.json`（本机设置，不进预设），在 Global Setup 的 Display 里选；默认 Night。自定义只改强调色色相与背景色调，正文／说明／错误色与强调色由 `customPalette` 自动调亮或调暗到 WCAG 4.5:1（调准绿 3:1），由 `appearance_palettes_keep_text_readable` 守住。切换主题会重建滑杆与下拉框的文字框（JUCE 行为），已输入的 TextEditor 文字由 `applyTheme` 统一改色。强调色取色器开在面板内，弱引用面板，面板销毁时关闭。

## 菜单栏与布局

结果见 `docs/validation/2026-11-26-menu-bar-layout-results.md` 和 `docs/validation/2026-11-27-layout-tap-glass-results.md`。

- **行的顺序**（设计坐标 1000×760）：最上面一行是品牌、Settings／Preset／Block／Tools 四个菜单（12-08 起 Settings 在前，插件里也一样）、Undo／Redo、Tap 和速度（可直接输入）、Library／MIDI／Live，调音表和 Mute 在最右；第二行紧挨网格上方：预设、Save／Save As、Scene、NAM／IR 素材库、IN／OUT 电平表；中间是网格；下面是模块编辑区（身份卡、旋钮、电平与操作三张卡）；最底一行是状态和提示。
- **等比缩放**：设计按宽高比例中较小的一个等比缩放并居中（`View`／`viewOf`），圆形在任何窗口形状下都保持圆形；色带横跨整个窗口。绘制、`resized`、命中、连线手柄、菜单锚点和调音表层都经过它；不要再用分开的 x／y 比例。网格几何只在 `BesselEditor::gridLeft／gridStepX／gridTop／gridStepY` 定义一次。
- **菜单**：分组标题＋分隔线，每一项只调用已有命令。菜单项每次打开时现建，执行前 `runMenuCommand` 再校验一次；Block 菜单复用模块右键菜单的 `moduleMenuEntries`／`runModuleCommand`。Settings 里的外观和窗口大小与 Global Setup 走同一条写入路径（`storeGlobal` → `applyDisplay`）。
- **Global Setup（12-08 本人要求）**：编辑器里居中的面板（`GlobalPanel`），下面的编辑器变暗；点左上 ✕ 或面板外关闭。左边是分区名，右边各分区（标题＋分隔线）滚动。没有 Apply／Enable：每个选择立即应用并保存。插件里只有 Tuner（A4）、Display、General；Standalone 用 `addSection` 把 Audio、Channels、MIDI、Input & EQ 放在前面（`GlobalPanel::Body`，控件仍归 `StandaloneMain` 所有）。
  - Standalone 改设备、采样率、缓冲、主声道对、通道或 MIDI：先 `DeviceSession::disable`（停回调并 join、关设备），再 `configure`，Audio on 时 `enable`；打开成功（或音频关着）才写进 `Global Setup.json`，打不开就取消勾选 Audio on 并显示原因，下次启动仍用上次能用的选择。等待选择硬件时，Global Setup 开着就每 2 秒重读设备列表。Audio on 开关不保存，Mute output 也不保存。MIDI 输入输出是下拉框（None＋本机设备名）。
  - 启动时按 `deviceStartup` 决定：没有保存过设备（第一次运行）就打开 Global Setup；保存的设备（含 MIDI）有一个不在本机，就打开 Global Setup、用 `globalNotice` 写明哪个找不到，保持静音，用户选了任何一项才开声音；都在就直接打开音频。运行中设备停止（拔掉）同样关闭音频并提示。任何情况下都不自动换成别的设备。
  - 自动化启动设 `BESSEL_STANDALONE_NO_AUDIO`（非空）：启动时不打开声卡，改选项也不会自己打开（只有手动勾 Audio on 才开）；`--verify-closed` 不建窗口也不开设备。
- **预设浏览器（12-08 本人要求）**：Preset 按钮（没绑定位置时文字就是 “Preset”）打开盖住整个编辑器的 `PresetBrowser`：顶行 ✕、File、Factory、User、Favorites、By Tag、搜索（名称或编号，“5” 与 “005” 都是位置 5）。筛选规则只在 `presetMatches` 定义：Factory／User 互斥（都不选是全部），收藏、标签（同组任一、跨组都要）和搜索再缩小；空位置只在 User 里列出。单击预设就载入，双击（JUCE 依次送单击、单击、双击；第一下已载入）只关闭浏览器，不再发第二次载入；单击正在响的预设不重新载入（编辑不丢）；单击空位置只选中。声音与载入或保存时不同（12-09 本人要求；比较的是可保存的整个声音，当前 Scene 不算改动，输入电平即宿主参数 001 算改动；正在载入／忙或不能存成预设的声音不算，不问）时，单击别的预设先在浏览器上问 Save／Don't Save／Cancel（Esc 只取消提问）：Save 存到当前位置（没有位置时打开 Save As），存完且声音已与所存一致才载入，存失败或取消 Save As 就不载入并留言；提问期间同一双击的后续点击只记下“载入后关闭”。基准由处理器在新文档（载入、空白、宿主状态）真正被采用后丢掉、落定后再取一次（载入失败时旧的改动仍算改动），保存成功时更新，改名、导入和标签不动它；只有浏览器单击会问，脚踏、Program Change、Setlist 照旧直接载入。右键标签只写被点的那一个标签位、Rename 只写改动的标签位，别的窗口同时改的标签不被覆盖；载入时重读标签文件。File：Import library（原 Choose library）、Export library（与 Live 窗口同一备份格式）、Import preset（只在选中空位置时可用，存进该位置，不改变正在响的声音）、Export preset（`.besselpreset`，从库里读，不是当前声音）、Rename。右键：收藏、标签（扁平，分组标题）、Rename、Export；空位置的右键是新建空白、存当前声音、导入。
  - 写位置时标签的规则：Save 保留；Save As、Rename、Import preset 用表单或文件里的；备份带上每个预设的标签（旧备份没有就不动）。Rename 从库里读预设再按新名字存（`requestEditorStorePreset`），未保存的编辑仍未保存；本窗口绑定的位置被改名时跟到新版本，下一次 Save 不会因令牌过期被拒。
  - Factory 库暂时为空（只做筛选和空状态）；`PresetBank` 首次访问会写入，所以不能直接指向 App 包里的只读目录，做出厂库时另想读取方式。
- **添加菜单（12-08 本人要求）**：一层、只列模块名（不加“类别 /”前缀），按分隔线分组，不加小标题。分组和每个模块的种类只在 `ModelBrowser.cpp` 的 `blockGroups()` 定义一次，添加菜单、替换菜单和卡片的 TYPE 下拉都读它，不要在编辑器里写类型 ID 的判断。合并的种类（Drive 含 Dynamic Distortion；Compressor 含 Multiband；Filter 含 Formant、Resonator；EQ 是 Parametric／Graphic；Delay 含 Multitap、Ten-Tap、Dense、Matrix）在 TYPE 里换，换种类就是 `replace` 图编辑（参数回新类型默认值，可撤销）；同一目录的型号仍在 MODEL 浏览器里选。Cab IR 与 IR Player 不在菜单里（Cab IR 是 Cab 浏览器 User 边的文件；IR Player 只为旧预设保留）。`editor_block_menu_reaches_every_module_type` 守住“每个类型只属于一个种类”。
- **网格点击**：单击空格只选中并高亮它（`selectedCell`），右键或双击打开添加菜单，模块编辑区的 Add module... 也行（Logic 中右键菜单的回传仍未确认，所以不能只靠右键）。单击开着的轨道上的间隙打开 Split 菜单；IN／OUT 标记单击选中它的电平（没有电平或不是本轨道自己的接口时打开它的菜单），右键打开菜单。（11-27 的拖拽画线、画线穿过模块、O|I 端口和 11-28 的 Split／Merge 点已随四条轨道下线。）
- **Tap tempo**：Tap 键按原型规则（间隔超过 3 秒重新开始，取最近 5 次，20–300 BPM）算速度，处理器在每块处理前交给内部时钟（时钟复位后仍保持）；宿主送速度时用宿主的，Tap 与速度输入禁用。速度框可直接输入 20–300 BPM（12-08），其他输入显示回当前速度。速度不存进预设。
- **扁平外观**（11-27 起，替代玻璃效果；这是现行外观）：模块圆盘、旋钮、按钮、下拉框、勾选框、数值框和面板卡片都是单色填充加细边，没有渐变、高光或阴影；按钮等由 `FlatLook` 画。悬停／按下在网格模块（`ModuleButton::Spring`）和下方控件（`FlatLook` 的 `eased`，每次只多要一次重绘、不保留定时器）上都有短暂过渡，首次绘制即为静止状态。模块颜色由 `moduleTint` 在强调色色相附近的窄范围内取低饱和色调，路由／工具类为灰色，不用彩虹色。仍须通过调色板对比度测试。

## 网格动画、连线点与 IN／OUT 行

结果见 `docs/validation/2026-11-27-glass-cables-ports-results.md`（11-27 的“玻璃模块”外观已被同日的“扁平外观”取代，见上一节；下面只保留仍有效的动画规则）。

- **模块动画**：模块圆盘的外观见上一节“扁平外观”（`moduleTint` 着色，文字黑白按对比度取，`textOn`）。悬停、按下、选中走 `ModuleButton::Spring`，只在有东西在动时以 60 Hz 重绘、静止即停；不要提高编辑器自己的 30 Hz 定时器（它驱动 `refreshFromProcessor` 和空闲应用）。命中测试和测试断言不得依赖动画相位；静止帧必须完整画出选中状态。
- **连线点（shunt）**：12-01 起不再放；只在整理不了、路由锁定的旧预设里照原样显示（线上的“+”槽，没有动作）。
- **IN／OUT 行**：每行旁的 IN／OUT 可以显示任意一个接口对。行存在 `RigDocument::inputRows／outputRows`（总是 0–3 的排列，预设 schema 9 起保存，旧预设读作各在自己的行）。接口对、端点 ID、电平与通道都不变，宿主参数 001 仍是主对的输入电平。12-01 起由轨道决定：轨道选了哪个 IN／OUT，那一对就画在这条轨道旁（`buildTracks` 交换排列）；没有单独的“改行”编辑。所有“标记在哪一行”的计算都经过 `interfaceRow`／`interfacePairAt`（核心）或编辑器的 `markerPoint(state, …)`，不要再把 pair 当行号。
- **声卡通道**：Standalone 里 IN／OUT 菜单也能选声卡通道，经 `BesselEditor::setDeviceChannels` 交给 Global Setup Channels 同一行的选择并立即应用（音频开着时先停回调、关设备，再按新通道打开；打不开时退回原来的选择并提示），仍是本机设置、不进预设。插件里没有这一组。

## IN／OUT 设置：电平、静音、立体声／单声道、电平表

结果见 `docs/validation/2026-11-27-io-mute-mono-meters-results.md`。

- **一个 IN／OUT 就是一对插孔**（接口对 n = 通道 2n、2n+1），所以“配成立体声”是这个端口自己的设置，不是把 IN1 和 IN2 合起来：IN 用端点的“声道”（左／右／左右平均／立体声），OUT 用 `utility.output` 的 channel（Stereo／Mono：两声道的半和送到两个插孔）。单声道的 OUT 不显示这一项。
- **静音**：`utility.output` 的 mute（Off／On），约 5 ms 斜坡（`outputMuteRampMs`），停在正好 0 和正好 1。静音随预设保存，和电平一样；Standalone 设备页的 Mute output 是另一回事（本机、全部输出）。被静音的 OUT 在网格上画成红色并写 MUTED。
- **引擎**：输出端点没有输出端口；引擎给它一块自己的输出缓冲，端点处理器写进去，引擎再拷到接口（计入样本预算）。默认值（Stereo、不静音）逐样本不变，所以没有升预设 schema。不要给输出端点加端口，也不要把这些参数放到 `utility.gain` 上。
- **电平范围**：IN／OUT 电平仍是 −60 到 +24 dB（不缩到 +12：会截断已有预设，并牵动宿主参数 001 的约定）。
- **每个端口的电平表**：处理器在 `render` 结束时按总线测峰值（输入总线 n = IN n+1，输出总线 n = OUT n+1），经 `MeterFrame::inputPairPeaks／outputPairPeaks` 交给编辑器；不复用 Standalone 设备页的峰值。
- 阻抗、幻象电源、话放、表情踏板校准、SEND／RETURN、耳机、USB 路由属于硬件，等硬件阶段；MIDI THRU 与“收到的 MIDI 永远不转发”冲突，未经本人决定不做。
