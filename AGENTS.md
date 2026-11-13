# BESSEL 开发约定

品牌 HANKEL DSP；产品 BESSEL；描述 Amp Modeling & Multi-Effects。本仓库为独立项目，源码、构建、预设和验证入口均在本仓库内管理。

## 项目方向

软件综合效果器：AU（Logic Pro）、VST3（Cubase）与 Standalone，后续硬件。路线为独立音频核心＋JUCE 桌面适配。先读 `docs/design/2026-11-04-bessel-platform-design.md`。当前已有 M0／M1 独立离线核心、M2 并发准备／提交／退役、M3 参数／Scene／控制所有权／状态持久化，以及 M4 内部 Utility 桌面薄适配。2026-11-10 新增 M7 首个共用正式面板切片：默认 Gain 串行图、宿主参数与真实主总线峰值／RMS，见 `docs/validation/2026-11-10-m7-first-editor-results.md`。随后接入 M5 可选 NAM 与 Cab 离线链，实际用户模型支持范围、依赖、资产、命令与验收见 `docs/validation/2026-11-10-m5-first-audio-results.md`。模型／IR 选择已接入正式 UI，见 `docs/validation/2026-11-10-m7-editor-assets-results.md`；实际 DAW／设备及实琴听音仍待完成，设计默认提案不视为逐项获批。

## 开始工作

- 查看工作目录、Git 状态、任务范围及实际构建／测试入口，保护已有未提交改动。
- 做功能开发或验收时加载 `.agents/skills/bessel-development/SKILL.md`，使用 `docs/validation/acceptance-matrix.md` 选择相关验收。
- 设计文档见 `docs/design/`；原型和 Node 检查见 `docs/prototypes/README.md`；当前音频源码在 `include/`、`src/`，构建／渲染／验收入口见 `docs/validation/audio-entrypoints.md`。技能中的“无音频入口”描述属于此前基线，以当前实际入口及验收记录为准。
- M2 API、线程归属、容量与停止顺序见 `docs/validation/realtime-entrypoints.md`。M1 Engine 同步加载仍不可与 process 并发；RealtimeEngine 的销毁必须在外部回调停止并 join 后，requestStop 本身不是 join。
- M3 控制命令、迁移、快照与 Rig／DAW 区别见 `docs/validation/control-state-entrypoints.md`。受控计划的 postParameter 使用控制事务及全引擎 sequence；旧图入口保留按地址合并的 mailbox。使用一致的 readDawState，不拼接不同来源的图和控制快照。
- M4 构建／参数／状态／生命周期与签名暂存见 `docs/validation/desktop-entrypoints.md`。默认核心不依赖 JUCE；桌面构建只消费锁定源目录、不自动安装。Objective-C++ 的 JUCE 符号须与 C++ 一样隐藏，实际格式加载回归覆盖宿主符号混用问题。prepare／release／销毁必须先停回调并 join；只允许一个音频消费者。
- M5 NAM 默认关闭；按锁定清单预先 stage 依赖，配置不联网。用户素材验收用 `BESSEL_TEST_USER_ASSETS=ON` 或 verifier 的 `--user-assets` 明确要求；默认通用套件通过不能代替本机真实素材验收。变更支持的 NAM 架构／尺寸时重核私有 DSP 状态预算与 reset 无分配契约。
- M7正式面板已有模型／IR选择与移除，见 `docs/validation/2026-11-10-m7-editor-assets-results.md`。后台任务由processor拥有；生命周期先失效／join再取主锁，UI快照不等大型准备。原生120位置库入口见 `docs/validation/preset-bank-entrypoints.md`，矩阵／AU／真实窗口见 `docs/validation/2026-11-10-m7-preset-bank-results.md`。最新模块选择／底部详情及键盘已接入，五配置矩阵、AU和真实窗口限定验证见 `docs/validation/2026-11-11-m7-module-inspector-results.md`；不能把组件测试或浏览器原型当作原生窗口通过。
- 桌面层由信号图驱动，见 `docs/validation/2026-11-11-m7-generic-graph-results.md`。图编辑一律走 `include/bessel/application/graph_edit.hpp` 的纯值命令和处理器的 `requestEditorGraphEdit`，按实例 ID 寻址并带编辑令牌；不要再按固定链重建图或在适配层写某种模块组合的特例。界面目视检查可手动运行 `editor_snapshot` 测试组生成离屏图，它不是验收证据。
- 无素材效果模块在 `src/modules/effects/`，见 `docs/validation/2026-11-12-effects-and-parameters-results.md`。新增效果时：参数只在 `effectParameters()` 定义一次；继承共用的旁路基类；用按设计意图推导的参考信号测试（不是复算自己的公式），并加入无分配检查。编辑器参数一律走 `requestEditorParameter`，不要为某个模块手写面板或直接触碰 DSP 对象。
- 模块参数的宿主自动化见 `docs/validation/2026-11-12-host-automation-results.md`：用 `requestEditorAutomation` 分配／释放 Host Slot（001 固定给 Gain），被自动化的参数由宿主参数驱动；调用宿主通知前必须先放开处理器主锁。
- 首次 Logic 试用反馈与修正见 `docs/validation/2026-11-12-first-logic-feedback-results.md`。信号方向为从左到右（同列从上到下）：拖到空位或在指定格子添加时，用 `orderByLayout` 把该模块移到格子对应的链路位置；这是显式图编辑，加载预设不重排。素材模块（Cab／NAM）在 `prepared_assets.cpp` 里统一包上采样率适配（`makeRateAdaptedModule`）和旁路（`makeBypassable`），模块自身仍只接受自己的采样率；NAM WaveNet 仍只支持已验证的那一种网络结构（`head_scale` 字段除外）。
- 宿主可能长期不送音频块（Logic 停止状态下的非活动轨）：已发布未应用的 Rig 会一直等待。编辑器状态与工程保存都必须在这种状态下正确，测试里要有“恢复后不调用 processBlock”的用例；不要假设 pending 是瞬时的。
- 并联路由见 `docs/validation/2026-11-12-parallel-routing-results.md`。Split／Merge 是不占格子的分叉点（`isJunctionNode`），位置由连接推出、不存储；用 `addParallelPath`／`removeParallelPath` 创建和折叠，折叠从不隐式丢弃模块。
- 链路编辑的撤销／重做见 `docs/validation/2026-11-12-undo-redo-results.md`：凡经 `startGraphJob` 的编辑自动进历史；新增的编辑入口不要绕开它。撤销只回退链路，共有模块保留当前参数。
- 具体单块型号见 `docs/validation/2026-11-12-drive-models-results.md`：每个型号是独立的模块类型，按电路家族的公开拓扑做行为模型，测试参考值由电路取值手算；文档和界面不得把它们说成对某个实物的仿真或已与实物对比，名称不指向具体产品。
- 调音表见 `docs/validation/2026-11-13-tuner-results.md`：音频线程只把主输入拷进固定的无锁环形缓冲，音高分析（`detectPitch`）在读取方线程上做；不要把分析挪进 process。
- 宿主不送音频时的空闲应用与宿主参数名见 `docs/validation/2026-11-13-idle-apply-and-host-names-results.md`：引擎只能由 `processBlock` 或 `readEditorState` 的空闲应用运行，二者靠 `consumer` 互斥，音频回调抢不到时输出静音而不等待；不要新增第三个运行引擎的入口。自己逐块推进音频的测试程序把 `idleApplyMilliseconds` 设为 −1。
- 宿主速度与“选项”参数见 `docs/validation/2026-11-13-delay-tempo-sync-results.md`：模块通过 `Processor::setTempo` 得到速度，包装别的模块的类必须转发；选项型离散参数的名称只在 `effectParameterChoices` 定义，编辑器显示为步进旋钮。
- Scene 见 `docs/validation/2026-11-13-scenes-results.md`：每个 Scene 对每个可编辑参数都有显式值（图编辑后由 `completeScenes` 保证），切换只投递 `scene` 控制命令；Scene 一旦开启不可在编辑中移除；显示值、未准备状态的编辑和保存都按“当前 Scene”取值，不要直接读写 `baseValues`。
- 电平与型号选择见 `docs/validation/2026-11-14-levels-drive-models-replace-results.md`：输入电平 `g` 与输出电平 `level` 是不上网格的模块（`offGridSlot`），显示在 IN／OUT 圆圈里，不可移动、交换、替换或删除；界面一律用分贝，宿主参数 001 的线性映射与文字往返约定不变。同一类别下的多个型号（目前只有 Drive）在检查器的 MODEL 下拉框里切换，走 `replace` 图编辑；弹出菜单不要用嵌套子菜单。
- 复用已有规划、调试、测试和审查技能；简单任务不叠加无意义步骤。并行仅用于独立任务并明确文件归属。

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
