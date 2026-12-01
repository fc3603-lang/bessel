# BESSEL 分区域开发细则

本文件是各区域细则的单一事实源：承接根 `AGENTS.md` 中按区域划分的细则与里程碑背景。`AGENTS.md` 只保留通用规则、每个区域的硬性禁令和指向这里的指针；改动某个区域前先读对应小节。两处冲突时以 `AGENTS.md` 和用户最新指令为准。`docs/design/` 下 2026-11-04、11-06、11-17 的文件是历史设计基线，不再更新，与本文件冲突时以本文件为准；`docs/validation/` 下的记录是当时的证据，规则以本文件的最新写法为准。

## 里程碑现状

当前基线（2026-12-01，提交 `53f56ca` 之后）：M0–M5 与 M7 已有实现切片；产品路线图（`docs/design/2026-11-19-product-target-roadmap.md`）第 0–12 步已在离线与组件测试层面完成，其后又做了外观、菜单栏布局、扁平模块与连线点、IN／OUT 行（schema 9）、Split／Merge 点，以及箱头、驱动、混响、延迟、调制、预置族的目录型号。各步证据见下面各小节指向的 `docs/validation/` 记录。实际 DAW／设备及实琴听音仍待完成，设计默认提案不视为逐项获批。

早期里程碑：M0／M1 独立离线核心、M2 并发准备／提交／退役、M3 参数／Scene／控制所有权／状态持久化、M4 桌面薄适配；M7 首个正式面板见 `docs/validation/2026-11-10-m7-first-editor-results.md`，M5 可选 NAM 与 Cab 见 `docs/validation/2026-11-10-m5-first-audio-results.md`，模型／IR 选择见 `docs/validation/2026-11-10-m7-editor-assets-results.md`。

## 入口与文档

设计文档见 `docs/design/`（11-19 路线图与 11-25 第 12 步设计仍在用，其余为历史基线）；原型和 Node 检查见 `docs/prototypes/README.md`，浏览器原型不是正式实现的证据；当前音频源码在 `include/`、`src/`，桌面适配在 `adapters/juce/`，构建／渲染／验收入口见 `docs/validation/audio-entrypoints.md` 和 `docs/validation/desktop-entrypoints.md`，验收选择见 `docs/validation/acceptance-matrix.md`。`.superpowers/` 是本机工作快照（已忽略、不在 Git 中），旧记录里指向它的路径只在原机器上有效。

## 实时引擎（M1／M2）

M2 API、线程归属、容量与停止顺序见 `docs/validation/realtime-entrypoints.md`。M1 Engine 同步加载仍不可与 process 并发；RealtimeEngine 的销毁必须在外部回调停止并 join 后，requestStop 本身不是 join。

## 控制与状态（M3）

M3 控制命令、迁移、快照与 Rig／DAW 区别见 `docs/validation/control-state-entrypoints.md`。受控计划的 postParameter 使用控制事务及全引擎 sequence；旧图入口保留按地址合并的 mailbox。使用一致的 readDawState，不拼接不同来源的图和控制快照。

## 桌面适配（M4）

M4 构建／参数／状态／生命周期与签名暂存见 `docs/validation/desktop-entrypoints.md`。默认核心不依赖 JUCE；桌面构建只消费锁定源目录、不自动安装。Objective-C++ 的 JUCE 符号须与 C++ 一样隐藏，实际格式加载回归覆盖宿主符号混用问题。prepare／release／销毁必须先停回调并 join；只允许一个音频消费者。

## NAM 与 Cab 素材（M5）

M5 NAM 默认关闭；按锁定清单预先 stage 依赖，配置不联网。用户素材验收用 `BESSEL_TEST_USER_ASSETS=ON` 或 verifier 的 `--user-assets` 明确要求；默认通用套件通过不能代替本机真实素材验收。变更支持的 NAM 架构／尺寸时重核私有 DSP 状态预算与 reset 无分配契约。

素材模块（Cab／NAM）在 `prepared_assets.cpp` 里统一包上采样率适配（`makeRateAdaptedModule`）和旁路（`makeBypassable`），模块自身仍只接受自己的采样率；NAM WaveNet 仍只支持已验证的那一种网络结构（`head_scale` 字段除外）。

## 正式面板、预设库与检查器（M7）

M7正式面板已有模型／IR选择与移除，见 `docs/validation/2026-11-10-m7-editor-assets-results.md`。后台任务由processor拥有；生命周期先失效／join再取主锁，UI快照不等大型准备。原生120位置库入口见 `docs/validation/preset-bank-entrypoints.md`，矩阵／AU／真实窗口见 `docs/validation/2026-11-10-m7-preset-bank-results.md`。最新模块选择／底部详情及键盘已接入，五配置矩阵、AU和真实窗口限定验证见 `docs/validation/2026-11-11-m7-module-inspector-results.md`；不能把组件测试或浏览器原型当作原生窗口通过。

编辑器读到处理器忙（`EditorState::contended`，缓存状态、无编辑令牌）时，若当前显示的不是忙碌状态，且距上次空闲读取不超过 `contendedHoldMs`（500 ms），就保持当前显示，否则显示为忙；规则在 `BesselEditor::holdsBusyRead`（11-17 起，12-01 抽成纯函数）。测试这类时序时按编辑器自己的读取判定（`lastFullReadMs()`），不要用测试自己另读一次处理器的结果来判定：它和编辑器那次读取不是同一次（还可能和宿主线程抢锁、加剧编辑器读不到的情况），见 `docs/validation/2026-12-01-phase1-cleanup-tsan-results.md`。

## 信号图与图编辑

桌面层由信号图驱动，见 `docs/validation/2026-11-11-m7-generic-graph-results.md`。图编辑一律走 `include/bessel/application/graph_edit.hpp` 的纯值命令和处理器的 `requestEditorGraphEdit`，按实例 ID 寻址并带编辑令牌；不要再按固定链重建图或在适配层写某种模块组合的特例。界面目视检查可手动运行 `editor_snapshot` 测试组生成离屏图，它不是验收证据。

## 布局与信号方向

首次 Logic 试用反馈与修正见 `docs/validation/2026-11-12-first-logic-feedback-results.md`。信号方向为从左到右（同列从上到下）：拖到空位或在指定格子添加时，用 `orderByLayout` 把该模块移到格子对应的链路位置；这是显式图编辑，加载预设不重排。

## 并联路由

并联路由见 `docs/validation/2026-11-12-parallel-routing-results.md`。Split／Merge 是不占格子的分叉点（`isJunctionNode`），位置由连接推出、不存储；用 `addParallelPath`／`removeParallelPath` 创建和折叠，折叠从不隐式丢弃模块。

2026-11-17 起改用 FM9 式网格连线（方案 `docs/design/2026-11-17-grid-routing-plan.md`，用户已批准；第一步结果见 `docs/validation/2026-11-17-grid-cables-step1-results.md`）：

- **合流**：多根线进同一个音频输入时，引擎自动求和，各路分别做延迟对齐，不需要 Merge 节点。侧链输入只接一根线；同一根线重复出现会被拒绝。
- **分流**：一个输出连多个输入就是分流。
- **连线规则**以 `gridCableProblem` 为准：
  - 从左到右，沿源格所在的行只穿过空格，在目标格前的间隙换行；
  - **回线（11-27 本人要求）**：换行的线也可以回到同一列或更早的列（例如从 Amp 的输入分出、经下一行六个效果、并回 Cab 的输出），画成一根直连线，走两行之间的通道（出右侧、沿上面那行下方的通道、从目标左侧进入），不占格子、不放直通格；同一行内仍只能从左到右；会让信号回到自身的线（环路，引擎拒绝）在图编辑里就拒绝；
  - 不同来源不能共用同一个空格；
  - 允许交叉；
  - 跨行连线落在下一列的模块或直通格（`utility.shunt`）上，要绕过占用的格子时用直通格；
  - 从 IN 直通 OUT 的线沿它的 IN 所在的行走，所以只在那一行为空时允许（IN／OUT 各在哪一行见下面“IN／OUT 行”）。
- 旧的 Split／Merge 并联仍按上面的旧规则处理，直到第 4 步把它们转成网格连线。
- **第 2 步：哪种 rig 遵守哪套规则**（`usesDrawnCables`、`cablesBroken`）：
  - **普通链**（一条路径，没有直通格）：照旧。格子只是画的位置，可以折到下一行；拖到空格时仍用 `orderByLayout` 按格子排顺序。
  - **连线 rig**（有模块连出或接进多根线，或者有直通格）：每次编辑之后都必须仍符合连线规则，否则拒绝并说明原因。拖动、插入、替换、移动都受这条约束。
  - **Split／Merge rig**：按旧规则，连线命令拒绝，并说明原因；加并联路径（branch）本身就会生成这种 rig，所以不检查。
  - 连线命令：`connectCable`、`disconnectCable`（处理器 Kind `connect`／`disconnect`）。
  - 在连线 rig 里删除模块：能直接接通前后就接通；否则变成直通格，保留全部连线（`removeKeepingCables`，FM9 的删除）。删除直通格时连同它的线一起删。
  - 在连线 rig 里替换模块：新模块接管原模块的格子和全部连线（`replaceKeepingCables`）。
  - 一律走 `startGraphJob`，计入撤销。
- **2026-11-18 起画线自动填直通格**（结果见 `docs/validation/2026-11-18-grid-cables-autoshunt-results.md`）：
  - 新画的线只连相邻两列，中间的空格自动放直通格（`connectCable`）：先试起点行，再试终点行，再试其他行；可以沿用已在传同一路信号的直通格，不能经过模块或别的信号的直通格。
  - 画线手势是开关：编辑器统一发 `connect`，处理器用 `drawCable`，已接通（直接或只经直通格，`cableDrawn`）就删除，并去掉不再通向任何地方的直通格。
  - 空格上不在线上的位置加模块走 Kind `add`（`placeUnconnected`）：放一个没有连线的模块。没有任何连线的模块也算连线 rig。旧的 Split／Merge 或折行链不接受画线时，退回到插在输出前。
  - 空白预设是 IN 经 A 行 12 个直通格到 OUT。双击直通格打开替换菜单。
  - 旧的长线仍然合法、照旧显示，不做迁移。
- **2026-11-18 起多路 I/O**（第 1 步结果见 `docs/validation/2026-11-18-multi-io-slice1-results.md`）：
  - 网格每行旁各有一个 IN／OUT（接口对 n 是通道 2n、2n+1；默认对 n 在第 n 行，可改，见下面“IN／OUT 行”）。额外端点、电平和转换器的命名用 `interfaceEndpointId`／`interfaceLevelId`／`interfaceAdaptorId`，不要手写。
  - 宿主不提供的接口是显示问题，不能导致加载失败：输入读静音，输出不写。
  - 插件里只有 IN1、IN2（侧链）、OUT1 可用（`interfaceAvailable`）。
  - 从网格前直连网格后的线沿它的 IN 所在的行走。
- **2026-11-19 起多路 I/O 第 2 步**（结果见 `docs/validation/2026-11-19-multi-io-step2-results.md`）：
  - 输入端点（`utility.input`）有两个参数：声道（左／右／左右平均／立体声）和门限（dBFS，最低 −90 即关闭），定义在 `effectParameters("utility.input")`。引擎把端点所在的接口对（它的通道和下一个）交给端点自己的处理器；默认值逐样本不变，所以不升预设 schema。
  - 插件的总线不变（`BesselProcessor()`）。Standalone 用 `BesselProcessor(Interfaces::standalone)`：额外的 IN3、IN4、OUT2–OUT4 总线固定为立体声并始终启用，只有主对的宽度可变。哪些接口可用一律用 `interfaceAvailable(input, pair, layout)`。
  - 接口对到声卡通道的对应是本机设备设置（`DeviceSettings::inputStarts`／`outputStarts`），不进预设、DawState 或宿主状态。换算只用 `requiredChannels`／`routeChannels`（纯函数，假后端可测）；JUCE 后端只打开需要的通道，并按实际打开的通道建表。
  - 声卡输出被多个 OUT 共用时求和，并在 Global Setup 列出。只在音频关闭时改对应（Disable → Apply → Enable）。
- **网格 12 列 × 4 行**：格子编号一律用 `gridSlot`／`gridRow`／`gridColumn` 换算，不要写 `% 8`、`/ 8` 或其他列数。前 8 列沿用已保存的“行 × 8 + 列”，第 9～12 列编号 32～47，这样旧工程不需要迁移。

## 撤销／重做

链路编辑的撤销／重做见 `docs/validation/2026-11-12-undo-redo-results.md`：凡经 `startGraphJob` 的编辑自动进历史；新增的编辑入口不要绕开它。撤销只回退链路，共有模块保留当前参数。

## 效果模块与参数

无素材效果模块在 `src/modules/effects/`，见 `docs/validation/2026-11-12-effects-and-parameters-results.md`。改变已有参数的含义、范围或默认值时，把 `currentPresetSchema` 加一，并在 `src/persistence/parameter_migration.cpp` 加一步（旧定义＋换算函数），旧工程和预设打开后声音必须不变；`tests/fixtures/v1-state*`、`v2-state` 是 schema 1、2 的旧版样本，不能重新生成；已经安装给本人试用的版本用过的 schema 号不能再赋予新含义。见 `docs/validation/2026-11-19-parameter-migration-compressor-results.md`。各版本含义见下面“预设 Schema 演进”。新增效果时：参数只在 `effectParameters()` 定义一次；继承共用的旁路基类；用按设计意图推导的参考信号测试（不是复算自己的公式），并加入无分配检查。编辑器参数一律走 `requestEditorParameter`，不要为某个模块手写面板或直接触碰 DSP 对象。

## Drive 型号

具体单块型号见 `docs/validation/2026-11-12-drive-models-results.md`：原有四种（`drive.overdrive`／`mid_boost`／`hard_clip`／`fuzz`）各是独立结构，按电路家族的公开拓扑做行为模型，测试参考值由电路取值手算，必须逐样本不变。文档和界面不得把任何驱动说成对某个实物的仿真或已与实物对比。

**目录驱动（11-29 起，12-01 精简）**：见 `docs/validation/2026-11-29-drive-models-results.md`。目录驱动共用一个 `VoicedDrive` 结构，按 `DriveModel` 表（`src/modules/effects/drive_models.cpp`，由私人目录脚本生成，不要手改）配音；类型 ID 是 `drive.m###`（数字 = 目录 06 中 Drive 行的顺序，永不重排、不复用）。12-01 起只保留精选的 20 款，标题编号 01–20，原有四种 21–24，命名见下面“目录精简”。编辑器：Drive 和箱头共用 `ModelBrowser`（`modelCatalogueFor` 给出各自的分组、风格筛选），卡片上是 MODEL 按钮，不再用下拉框。对照表在私人目录 `product info/13-驱动型号对照表.md`。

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

## MIDI 与 Control Map

第 3 步结果见 `docs/validation/2026-11-19-midi-control-map-results.md`。

- **Control Map**：映射存在 `ControlDocument::bindings`（schema 4），在每个 Scene 中都生效，关闭 Scene 时也生效（运行时编进每个 Scene，或编进一个 ID 为 "" 的隐藏 Scene）。同一参数不能既在 Control Map 里，又被某个 Scene 自己的绑定占用。
- **来源 ID**：一律用 `midiCcSourceId`／`midiCcKey`，不要手写字符串。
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
- **Standalone MIDI**：设备只在 Enable 时枚举和打开；经固定的无锁队列交给音频回调，不能加锁。

## 滤波与均衡、对数参数

第 4 步结果见 `docs/validation/2026-11-19-filters-eq-results.md`。

- **对数参数**：频率参数设 `ParameterDefinition::logarithmic`（最小值必须大于 0，且不能是离散值）。旋钮、宿主槽和 MIDI 映射都在对数刻度上移动。不要把原有的线性参数直接改成对数，那会改变旧宿主槽和旧绑定的含义，必须先做迁移。
- **迁移中的类型变化**：迁移步骤可以改变模块类型（`TypeChange::newType`）。从线性参数移到对数参数的绑定，要设 `BindingTarget::linear`，保持原来的扫动曲线。
- **参数名 `gain`**：只有 `utility.gain` 的 `gain` 从节点上存的值起步。效果模块可以用 `gain` 作参数名。
- **检查器旋钮（11-29 本人要求）**：小旋钮，两行各 8 个，一页 16 个；放得下就全部放在一页、不分页（箱头 15 个一页）。放不下的模块按功能分标签页（`knobPages`）：同组参数（`b1_` 段、`t2_` 抽头、`v3_` 声部；其余为 Main，排最前）不拆开、从有空位的行开始，一个标签页放得下几组就放几组，按组命名（“Band 1-2”“Main, Tap 1-2”）。数值框随窗口缩放。不要回到固定 6 个一页或上一页／下一页按钮。
- **三段 EQ**：`eq.three_band` 已经不存在，读取旧文件时转成 `eq.parametric`。新代码不要再引用它。

## 预设 Schema 演进

`currentPresetSchema`（`include/bessel/domain/control_document.hpp`）当前为 9。预设和 DAW 状态都带写入时的 schema；解码时 `parameter_migration.cpp` 逐步升到当前版本，其余代码只见当前版本。正式编码器只写当前版本；读取旧版本时，它出现之前的字段不读、取默认值（`state_codec.cpp` 的 `Reader`）。测试专用的 `encodePresetAsSchema`／`encodeDawStateAsSchema` 可以按旧版本写出，写之前检查该版本还没有的字段为空，否则拒绝。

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

以下改动没有升 schema，因为默认值逐样本不变：输入端点的声道与门限（11-19）、输出端点的 Stereo／Mono 与静音（11-27）、目录型号（新类型 ID，旧类型逐样本不变）。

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
- **箱头**：输出要隔直；说明不得说成对某个实物的仿真或已与实物对比（名称规则见下一条“箱头型号”）；实例名用 `head`，不要用编辑器特殊处理的 `amp`、`cab`。
- **箱头型号（11-28 起，12-01 精简）**：见 `docs/validation/2026-11-28-amp-head-models-results.md`。每个型号是独立类型，类型 ID 是 `head.m###`（数字 = 手册目录序号，永不重排、不复用），同一个 `Head` 结构按 `HeadModel` 表（`src/modules/amp/head_models.cpp`）配音；表由仓库外的私人目录生成，不要手改。12-01 起只保留精选的 57 款：标题是两位连续编号（01–57，原有三种 58–60）加精选表名称（谐音品牌名＋微调个位字母或数字，见“Drive 型号”一节的“目录精简”；取代 11-29 的“品牌谐音＋型号音节缩写＋原型数字照原样”）。私人对照表 `product info/10-箱头型号对照表.md` 仍是完整 335 款目录的对照。`head.clean`／`edge`／`high_gain` 的各固定级保持中性，必须逐样本不变。编辑器：添加菜单里箱头只有一项“Amp”（NAM Amp 不进这个族）；选中箱头后，卡片里的型号按钮打开型号浏览器（`ModelBrowser`：按名称自然排序，增益、风格筛选（只列有型号的组和风格），模糊搜索，搜索框里输入编号或编号范围按标题编号定位；一页 16×4 铺满，目录装得下一页时没有编号范围按钮；各页并排、随手势或拖动连续滑动，松手停在整页上，滚轮一格一页；滚轮上滑／手势左滑到下一页、下滑／右滑到上一页，与系统滚动方向设置无关；左键选中不关、右键选中并关闭），不要换回下拉框或翻页按钮。名称（编号之后）不超过 23 个字符。

## 路由与工具模块

第 9 步结果见 `docs/validation/2026-11-20-routing-tools-results.md`。

- **端口只在 `effectPorts` 定义**：描述符、图编辑和编辑器都从这里取。图编辑的画线、判断线是否存在、删线都带端口；只有两端端口相同，才算同一根线。
- **多端口模块**：
  - 加入时不接线，再按端口画线。
  - 删除后原位置变成 shunt，只保留模块旁通时会通过的那一路，电平不能跳。
  - 格子的空格按（来源、端口）区分。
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

- **模块里的音高检测**：用 `RealtimePitchTracker`，不要在 `process` 里调用 `detectPitch`（它会分配内存，而且计算量很大）。调音表的分析仍在读取方线程上做。这两者不同，不算违反调音表规则。
- **第二输入口**：声码器的调制端、音色匹配的参考端都是 `effectPorts` 里的第二个 audio 口，用画线接入（例如从 IN2）。第一口放载波或本地信号，这样旁通和删除时保留的是它。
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
- **只在独立版生效的全局处理**：输入校准和监听 EQ 在 `StandaloneBridge` 里做。音频线程只 try_lock 取新设置，取不到就下一块再取。插件里不做，否则同一个工程在不同机器上声音不同。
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

## 宿主不送音频与空闲应用

宿主可能长期不送音频块（Logic 停止状态下的非活动轨）：已发布未应用的 Rig 会一直等待。编辑器状态与工程保存都必须在这种状态下正确，测试里要有“恢复后不调用 processBlock”的用例；不要假设 pending 是瞬时的。

宿主不送音频时的空闲应用与宿主参数名见 `docs/validation/2026-11-13-idle-apply-and-host-names-results.md`：引擎只能由 `processBlock` 或 `readEditorState` 的空闲应用运行，二者靠 `consumer` 互斥，音频回调抢不到时输出静音而不等待；不要新增第三个运行引擎的入口。自己逐块推进音频的测试程序把 `idleApplyMilliseconds` 设为 −1。

## 调音表

调音表见 `docs/validation/2026-11-13-tuner-results.md`：音频线程只把主输入拷进固定的无锁环形缓冲，音高分析（`detectPitch`）在读取方线程上做；不要把分析挪进 process。

## 宿主速度与选项参数

宿主速度与“选项”参数见 `docs/validation/2026-11-13-delay-tempo-sync-results.md`：模块通过 `Processor::setTempo` 得到速度，包装别的模块的类必须转发；选项型离散参数的名称只在 `effectParameterChoices` 定义，编辑器显示为步进旋钮。

## Scene

Scene 见 `docs/validation/2026-11-13-scenes-results.md`：每个 Scene 对每个可编辑参数都有显式值（图编辑后由 `completeScenes` 保证），切换只投递 `scene` 控制命令；Scene 一旦开启不可在编辑中移除；显示值、未准备状态的编辑和保存都按“当前 Scene”取值，不要直接读写 `baseValues`。

## 电平与型号选择

电平与型号选择见 `docs/validation/2026-11-14-levels-drive-models-replace-results.md`：输入电平 `g` 与输出电平 `level` 是不上网格的模块（`offGridSlot`），显示在 IN／OUT 圆圈里，不可移动、交换、替换或删除；界面一律用分贝，宿主参数 001 的线性映射与文字往返约定不变。同一类别下的多个型号（Drive、箱头）在卡片的 MODEL 按钮打开的型号浏览器里切换（11-29 起，原为下拉框），走 `replace` 图编辑。暂不用嵌套子菜单：右键 Replace 在 Logic 中无反应，原因推断为嵌套子菜单不回传选择，改为平铺菜单后尚未得到本人确认。检查器标题等纯文字组件不接收鼠标点击（`setInterceptsMouseClicks(false, false)`），并由 `editor_every_visible_control_is_reachable_by_the_pointer` 守住“看得见的控件点得到”。Drive 型号的输出按参考电平自动补偿，见 `docs/validation/2026-11-17-model-menu-and-drive-calibration-results.md`。

## 外观（Night／Day／跟随系统／自定义）

结果见 `docs/validation/2026-11-26-appearance-results.md`。颜色一律按角色取自 `Appearance.hpp` 的 `currentPalette()`（背景、面板、输入框、按钮、线、正文、说明、强调色及其上的文字、旁通、错误、调准），不要再写死颜色；新组件若显式 `setColour`，须在 `BesselEditor::applyTheme` 里随主题重设。外观存在 `Global Setup.json`（本机设置，不进预设），在 Global Setup 的 Display 里选；默认 Night。自定义只改强调色色相与背景色调，正文／说明／错误色与强调色由 `customPalette` 自动调亮或调暗到 WCAG 4.5:1（调准绿 3:1），由 `appearance_palettes_keep_text_readable` 守住。切换主题会重建滑杆与下拉框的文字框（JUCE 行为），已输入的 TextEditor 文字由 `applyTheme` 统一改色。强调色取色器开在面板内，弱引用面板，面板销毁时关闭。

## 菜单栏与布局

结果见 `docs/validation/2026-11-26-menu-bar-layout-results.md` 和 `docs/validation/2026-11-27-layout-tap-glass-results.md`。

- **行的顺序**（设计坐标 1000×760）：最上面一行是品牌、Preset／Block／Tools／Settings 四个菜单、Undo／Redo、Tap 和速度、Library／MIDI／Live、小调音表读数，Tuner 在最右；第二行紧挨网格上方：预设、Save／Save As、Scene、NAM／IR 素材库、IN／OUT 电平表；中间是网格；下面是模块编辑区（身份卡、旋钮、电平与操作三张卡）；最底一行是状态和提示。
- **等比缩放**：设计按宽高比例中较小的一个等比缩放并居中（`View`／`viewOf`），圆形在任何窗口形状下都保持圆形；色带横跨整个窗口。绘制、`resized`、命中、连线手柄、菜单锚点和调音表层都经过它；不要再用分开的 x／y 比例。网格几何只在 `BesselEditor::gridLeft／gridStepX／gridTop／gridStepY` 定义一次。
- **菜单**：一律平铺（分组标题＋分隔线，不用嵌套子菜单），每一项只调用已有命令。菜单项每次打开时现建，执行前 `runMenuCommand` 再校验一次；Block 菜单复用模块右键菜单的 `moduleMenuEntries`／`runModuleCommand`。Settings 里的外观和窗口大小与 Global Setup 走同一条写入路径（`storeGlobal` → `applyDisplay`）。
- **拖拽画线**：拖动选中模块（或连线点、IN／OUT）旁的 O／I 把手（原来的“+”）超过 6 像素就开始画线，线跟着指针，松开处就是终点；单击“+”仍是“点起点再点终点”。松开和单击空白处走同一个 `endCableAt`（IN／OUT 标记、格子里的模块、空格放新直通格、别处取消），单击模块圆盘走 `selectModule`，两者都是通常的输出→输入（11-28 起不再按落点半边选同类端口）；回到起点（它的“+”、自己的格子或标记）一律取消，不发编辑。
- **画线穿过模块（11-27）**：在起点或终点所在的行上，线经过的模块若没有任何连线（或已由这根线喂入），就串进去：从一排未连线模块的第一个画到第五个，等于把五个依次串联，不绕开中间的；已有其他连线或多端口的模块仍算挡路，改走别的行。
- **端口显示（11-27）**：没连线的端口不再画红叉。模块的端口画成 I（左，输入）、O（右，输出）小块，位置在格间间隙的中点两侧（`portChip`），相邻两个模块的 O 和 I 并排成一个 O|I，不再重叠；选中模块的 O／I 拖拽把手用同一位置。
- **Split／Merge 点（11-28 本人要求，取代 11-27 的“同类端口相连”）**：不再用模块旁的 I／O 做分叉合流（输入连输入、输出连输出、`connectAlongside`、Kind `shareInput`／`shareOutput` 已删除；落在模块哪一半都是通常的输出→输入）。每一行是一条路径（`gridPaths`）：从它第一个放置的节点（模块或直通格，按列）到最后一个；行内自己的线经过的每个格间间隙都画一个小点（不含只是从别的行拐进来的线）。每条路径有一个灰色 Split 把手（起点之前）和一个 Merge 把手（终点之后）：拖到上一行或下一行的某个点，Split＝路径第一个节点改由该点的信号喂入，Merge＝路径最后一个节点并入该点（求和）；拖已接上的把手就是移动它；拖回本行自己的端点＝回到本行的 IN／OUT（该行有的话），否则断开。路径的 Split 是首节点第一个输入上的线、Merge 是末节点第一个输出上的线；别的行接在这个节点上的 Merge／Split 属于那一行（只有这一根时除外），移动时保留，模块的其他端口也不动，这一端有几根自己的线时拒绝。拖回本行时该行的 IN2–4／OUT2–4 若已被回收，处理器按需加回（电平是新的默认值）。空主行（IN 直连 OUT）上每个间隙也是点，Split 取在输出电平之前。纯命令 `joinPath`（Kind `joinPath`，一次编辑一条撤销记录）：旧的那一端的线及因此不再承载信号的直通格、路径首端前没输入／末端后没输出的直通格一并去掉；点所在的线若直接跨空格，就在点旁的空格插入直通格，让接线正好在那个间隙离开（汇入）那一行；本行路径与点之间的空格放直通格；点在路径另一侧时是一根回线。只允许相邻两行；该点没有本行信号、有多路不同信号、会成环、已经在那里时拒绝并说明原因。不建 Split／Merge 节点（11-19 的自动求和决定不变）。
- **网格点击**：单击空格只选中并高亮它（`selectedCell`），右键或双击打开添加菜单，模块编辑区的 Add module... 也行（Logic 中右键菜单的回传仍未确认，所以不能只靠右键）。画线时单击空格仍是线的终点。未使用的 IN／OUT 标记单击仍开始画线。
- **Tap tempo**：Tap 键按原型规则（间隔超过 3 秒重新开始，取最近 5 次，20–300 BPM）算速度，处理器在每块处理前交给内部时钟（时钟复位后仍保持）；宿主送速度时用宿主的，Tap 禁用。速度不存进预设。
- **扁平外观**（11-27 起，替代玻璃效果；这是现行外观）：模块圆盘、旋钮、按钮、下拉框、勾选框、数值框和面板卡片都是单色填充加细边，没有渐变、高光或阴影；按钮等由 `FlatLook` 画。悬停／按下在网格模块（`ModuleButton::Spring`）和下方控件（`FlatLook` 的 `eased`，每次只多要一次重绘、不保留定时器）上都有短暂过渡，首次绘制即为静止状态。模块颜色由 `moduleTint` 在强调色色相附近的窄范围内取低饱和色调，路由／工具类为灰色，不用彩虹色。仍须通过调色板对比度测试。

## 网格动画、连线点与 IN／OUT 行

结果见 `docs/validation/2026-11-27-glass-cables-ports-results.md`（11-27 的“玻璃模块”外观已被同日的“扁平外观”取代，见上一节；下面只保留仍有效的动画规则）。

- **模块动画**：模块圆盘的外观见上一节“扁平外观”（`moduleTint` 着色，文字黑白按对比度取，`textOn`）。悬停、按下、选中走 `ModuleButton::Spring`，只在有东西在动时以 60 Hz 重绘、静止即停；不要提高编辑器自己的 30 Hz 定时器（它驱动 `refreshFromProcessor` 和空闲应用）。命中测试和测试断言不得依赖动画相位；静止帧必须完整画出选中状态。
- **连线点（shunt）**：画成线上的“+”槽，不当成模块；箭头只画进模块和 OUT。分叉、合流的圆点由连线推出（`forkPoints`），不存储。选中连线点时显示 Branch from here／Join a cable here／Put a module here：分叉、合流可以在任意连线点上做，模块放进连线点保留它的全部连线（`replaceKeepingCables`）。旧的 Split／Merge rig 不接受画线，这些按钮禁用。
- **IN／OUT 行**：每行旁的 IN／OUT 可以显示任意一个接口对。行存在 `RigDocument::inputRows／outputRows`（总是 0–3 的排列，预设 schema 9 起保存，旧预设读作各在自己的行）。接口对、端点 ID、电平与通道都不变，宿主参数 001 仍是主对的输入电平。改行只走 `assignInterfaceRow`（处理器 Kind `assign`，计入撤销）：与目标行上的那一对交换，交换后连线违反网格规则就拒绝。所有“标记在哪一行”的计算都经过 `interfaceRow`／`interfacePairAt`（核心）或编辑器的 `markerPoint(state, …)`，不要再把 pair 当行号。
- **声卡通道**：Standalone 里 IN／OUT 菜单也能选声卡通道，经 `BesselEditor::setDeviceChannels` 交给设备页同一行的选择并按 Apply 应用，仍是本机设置、不进预设；音频开着时拒绝并提示先关闭音频。插件里没有这一组。

## IN／OUT 设置：电平、静音、立体声／单声道、电平表

结果见 `docs/validation/2026-11-27-io-mute-mono-meters-results.md`。

- **一个 IN／OUT 就是一对插孔**（接口对 n = 通道 2n、2n+1），所以“配成立体声”是这个端口自己的设置，不是把 IN1 和 IN2 合起来：IN 用端点的“声道”（左／右／左右平均／立体声），OUT 用 `utility.output` 的 channel（Stereo／Mono：两声道的半和送到两个插孔）。单声道的 OUT 不显示这一项。
- **静音**：`utility.output` 的 mute（Off／On），约 5 ms 斜坡（`outputMuteRampMs`），停在正好 0 和正好 1。静音随预设保存，和电平一样；Standalone 设备页的 Mute output 是另一回事（本机、全部输出）。被静音的 OUT 在网格上画成红色并写 MUTED。
- **引擎**：输出端点没有输出端口；引擎给它一块自己的输出缓冲，端点处理器写进去，引擎再拷到接口（计入样本预算）。默认值（Stereo、不静音）逐样本不变，所以没有升预设 schema。不要给输出端点加端口，也不要把这些参数放到 `utility.gain` 上。
- **电平范围**：IN／OUT 电平仍是 −60 到 +24 dB（不缩到 +12：会截断已有预设，并牵动宿主参数 001 的约定）。
- **每个端口的电平表**：处理器在 `render` 结束时按总线测峰值（输入总线 n = IN n+1，输出总线 n = OUT n+1），经 `MeterFrame::inputPairPeaks／outputPairPeaks` 交给编辑器；不复用 Standalone 设备页的峰值。
- 阻抗、幻象电源、话放、表情踏板校准、SEND／RETURN、耳机、USB 路由属于硬件，等硬件阶段；MIDI THRU 与“收到的 MIDI 永远不转发”冲突，未经本人决定不做。
