# BESSEL 开发约定

品牌 HANKEL DSP；产品 BESSEL；描述 Amp Modeling & Multi-Effects。本仓库为独立项目，源码、构建、预设和验证入口均在本仓库内管理。

## 项目方向

软件综合效果器：AU（Logic Pro）、VST3（Cubase）与 Standalone，后续硬件。路线为独立音频核心＋JUCE 桌面适配。现行规则的单一事实源是 `docs/development-rules.md`（含里程碑现状与 schema 演进）；`docs/design/2026-11-04-bessel-platform-design.md` 等 11-04／11-06／11-17 设计是历史基线，只作背景。M0–M5 与 M7 已有实现切片，范围与验收状态见 `docs/development-rules.md`；实际 DAW／设备及实琴听音仍待完成，设计默认提案不视为逐项获批。

## 开始工作

- 查看工作目录、Git 状态、任务范围及实际构建／测试入口，保护已有未提交改动。
- 做功能开发或验收时加载 `.agents/skills/bessel-development/SKILL.md`，使用 `docs/validation/acceptance-matrix.md` 选择相关验收。
- 音频源码在 `include/`、`src/`；构建／渲染／验收入口见 `docs/validation/audio-entrypoints.md`。
- 改动某个区域前，先读 `docs/development-rules.md` 的对应小节（含完整细则和验收记录指针）。下面只列各区域的硬性禁令，不能代替细则。
- 复用已有规划、调试、测试和审查技能；简单任务不叠加无意义步骤。并行仅用于独立任务并明确文件归属。

## 各区域硬性禁令

- 实时引擎：M1 Engine 同步加载不可与 process 并发；RealtimeEngine 销毁、桌面层 prepare／release／销毁都必须先停回调并 join，requestStop 本身不是 join；只允许一个音频消费者。
- 引擎入口：引擎只能由 `processBlock` 或 `readEditorState` 的空闲应用运行，不要新增第三个入口；音频回调抢不到时输出静音而不等待；自己逐块推进音频的测试程序把 `idleApplyMilliseconds` 设为 −1。
- 宿主不送音频：不要假设 pending 是瞬时的；编辑器状态与工程保存在此状态下必须正确，测试要有“恢复后不调用 processBlock”的用例。
- 状态：使用一致的 readDawState，不拼接不同来源的图和控制快照。
- 桌面构建：默认核心不依赖 JUCE；只消费锁定源目录、不自动安装；Objective-C++ 的 JUCE 符号须隐藏。
- NAM／素材：NAM 默认关闭，配置不联网；默认通用套件通过不能代替本机真实素材验收；素材模块统一在 `prepared_assets.cpp` 包采样率适配和旁路；变更支持的 NAM 架构／尺寸时重核私有 DSP 状态预算与 reset 无分配契约，WaveNet 只支持已验证的那一种网络结构。
- 面板生命周期：后台任务由 processor 拥有；生命周期先失效／join 再取主锁；UI 快照不等大型准备。
- 图编辑：一律走 `graph_edit.hpp` 的纯值命令和 `requestEditorGraphEdit`，按实例 ID 寻址并带编辑令牌；不按固定链重建图，不在适配层写模块组合特例；新编辑入口不要绕开 `startGraphJob`（撤销历史）。
- 布局：网格是四条轨道（12-01 本人要求，取代自由连线、回线和 Split／Merge 点）：格子的列就是信号顺序，空格直通、不放直通格；Split／Merge 是间隙里的节点，只向下相邻一条轨道分叉，Merge 不在 Split 左边，移除 Split 必须显式选择保留或删除下方模块；第二输入在模块卡片里选来源，不画线；加载预设不重排、不改动文档，旧连线整理不了就照原样播放并锁定路由。细则见 `docs/development-rules.md` 的“网格路由：四条轨道”。
- 效果与参数：参数只在 `effectParameters()` 定义一次，选项名称只在 `effectParameterChoices` 定义；编辑器参数一律走 `requestEditorParameter`，不手写模块面板、不直接触碰 DSP 对象；新效果加无分配检查，测试参考信号按设计意图推导而非复算自己的公式。
- 目录型号（箱头、Drive、效果）：不得说成对某个实物的仿真或已与实物对比；名称用本人 12-01 确认的精选表名称（谐音品牌名＋微调个位字母或数字，不含真实品牌全名，≤ 23 字符）；类型 ID 不变、删掉的编号永不复用；规则见 `docs/development-rules.md` 的“Drive 型号”中“目录精简”。
- 宿主自动化：走 `requestEditorAutomation`；调用宿主通知前必须先放开处理器主锁。
- 调音表：音高分析在读取方线程做，不要挪进 process。
- 速度：包装别的模块的类必须转发 `Processor::setTempo`。
- Scene：切换只投递 `scene` 控制命令；按“当前 Scene”取值，不要直接读写 `baseValues`；Scene 开启后不可在编辑中移除。
- 电平：IN／OUT 电平模块不可移动、交换、替换或删除；界面用分贝，宿主参数 001 的映射约定不变；暂不用嵌套子菜单（“Logic 中嵌套子菜单不回传选择”是未经确认的推断）。
- 演奏控制：一个参数只有一个主人（MIDI 映射、宏、Modifier、宿主槽、Stomp、Scene 绑定互斥，入口双向检查）；Modifier 不写存储值；收到的 MIDI 永远不转发；运行时会拒绝的编辑在请求时就拒绝。细则见 `docs/development-rules.md` 的“演奏控制”。
- 界面验证：不能把组件测试、浏览器原型或 `editor_snapshot` 离屏图当作原生窗口通过或验收证据。

## 必须保护的边界

- 音频 process 不做文件／网络访问、锁等待、动态分配或大型对象析构；相关改动需要运行期检查和压力场景。
- 模块／参数身份不依赖界面位置；Scene 不重建图。资源／图准备失败时保留可运行音色。
- 编译、截图、模型自报不能单独证明声音正确。证据绑定提交、工作树差异、构建配置和环境，依赖变化后重新判断适用性。
- 未经具体授权，不启动扬声器输出、打开真实声卡、改变系统音量或覆盖插件安装目录。先用离线渲染和隔离输出目录。
- 使用自有或获授权 DI、模型和 IR；业务资料与音频素材不提交到公共仓库。

## 完成与失败

交付说明变更、实际检查、证据位置和未验证项；区分已验证完成、已实现未验证、等待外部结果、等待本人、失败停止。无可执行入口不能用空测试／全跳过测试冒充通过。

同类失败连续两次且无新证据时停止盲目重试，记录预期、实际、已试路径并改用诊断；能独立解决的继续。重复错误优先用架构、类型、lint／CI 或行为回归约束。后台边界见 `docs/validation/automation-boundaries.md`。

常规工作流不授权自动发布、合并、对外发消息或无人值守持续开发；用户具体任务授权优先。
