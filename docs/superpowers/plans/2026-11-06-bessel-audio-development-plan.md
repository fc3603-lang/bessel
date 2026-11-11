# BESSEL 音频核心与产品交付开发计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking. 后续用户已授权实施并继续至 M3；M4 及以后按依赖推进，设备、安装与后台任务仍须遵守具体授权。

**Goal:** 从现有无音频原型推进到独立音频核心，以及能在 Logic Pro、Cubase 中使用的 AU／VST3 和 Standalone，按阶段证明声音、状态、实时安全及交互一致性。

**Architecture:** 延续已选的独立核心＋JUCE 适配路线。领域文档、控制、资源准备、实时执行分开；所有客户端通过命令和状态快照操作同一引擎。先以解析参考信号建立可测核心，尽早验证宿主，再接真实 Amp/Cab、切换与正式界面，最后扩充算法和硬件。

**Tech Stack:** C++20、CMake／CTest、Clang；JUCE 只用于桌面适配。依赖的版本、许可证和哈希在 M0／M4／M5 各自接入时锁定，不使用浮动分支。M4 已接入锁定 JUCE；M5 首个切片已接入可选锁定 NAM 与标准库 Cab 分区卷积。

**Spec:** [顶层设计](../../design/2026-11-04-bessel-platform-design.md)、[核心契约](../../design/2026-11-04-bessel-core-contracts-design.md)、[工作流](../../design/2026-11-04-bessel-workflows-design.md)、[控制栏与参数区](../../design/2026-11-06-bessel-performance-shell-design.md)、[验收矩阵](../../validation/acceptance-matrix.md)。拖放采用 2026-11-06 最新修订，覆盖旧文档中“插入并顺延”的早期描述。

计划日期：2026-11-06；初始执行状态记录：2026-11-08（Asia/Shanghai）。当时 M0／M1 基础离线核心、M2 并发生命周期及 M3 控制／保存／恢复已验证，M4 在做分层验收，M5 及以后尚未实现；最新状态见下面续记。用户明确主要宿主为 **Logic Pro、Cubase**。AU 因此进入首轮桌面范围，取代顶层草案中“AU 可后置”的优先级。

续记 2026-11-10：用户复核后要求继续，按允许的依赖顺序先完成下述 M7 第一项：原草稿布局的共用 JUCE 编辑器、真实 Gain 与主输入／输出峰值和 RMS。Debug／Release／ASan＋UBSan／TSan 各27/27，原生 AU 四配置通过；独立版实际窗口操作保持设备关闭。见[首个正式编辑器结果](../../validation/2026-11-10-m7-first-editor-results.md)。随后接入 M5 真实 NAM／Cab 离线切片，见[首个声音后端结果](../../validation/2026-11-10-m5-first-audio-results.md)；模型／IR选择随后已接入并通过四桌面配置各34/34，见[面板资产入口](../../validation/2026-11-10-m7-editor-assets-results.md)；其余M7与M4待验项保留。

## Global Constraints

- 品牌 HANKEL DSP；产品 BESSEL；描述 Amp Modeling & Multi-Effects。
- 四条 lane、显式 IN/OUT、四组逻辑接口；画面位置不隐含连线。设备实际总线能力单独协商，不保证每个宿主都有四路物理输入输出。
- 拖到占槽直接交换槽位和信号位置，其他模块不顺延；空槽拖动只改布局；instanceId／parameterId 不随位置变化。多端口角色不兼容、走线交叉或无合法路径时完整回退。
- 核心不依赖 JUCE、窗口、声卡或宿主对象。首版确定性单音频线程执行；初版图为 DAG，包含侧链依赖。
- 音频 process 不做文件／网络访问、锁等待、动态分配或大型对象析构；旧计划确认不再被引用后在非实时侧回收。
- Scene 不重建音频图；加载／图准备失败保留当前音色。模型权重可只读共享，可变 DSP 状态每实例独立。
- 插件运行期维持固定报告延迟 L；超预算的新图保持 pending。停止 transport 不能直接等同于允许重配置。
- 声音算法版本、参数语义版本、文档 schema 和资产哈希分别记录。原型 JSON、0–100 旋钮、模拟 Tuner／Meter 不成为正式数据格式或真实功能。
- 使用自有／获授权的 DI、模型和 IR；无声卡许可时只离线渲染。真实设备、扬声器输出、系统音量和插件安装覆盖需要对应具体授权。
- 不自动发布、合并、发消息、创建凭据或启动持续后台开发。计划完成不等于整个设计草案逐项获批。

## Review Focus

1. Preparing 期间旋钮、Scene 和宿主控制改变：新图提交不能回滚兼容目标的最新控制值；由 M2、M3、M6 测试。
2. 旧异步结果迟到、提交已入队才取消／销毁：不能覆盖新请求、悬空引用或在音频线程释放；由 M2、M6 测试。
3. 宿主无编辑器恢复、离线首块、pending 延迟：必须恢复一致声音并按生命周期启用，不能先输出错误音色；由 M3、M4、M8 测试。
4. 模型限采样率、坏资源、超大块、静音和非有限输入：明确拒绝／转换／隔离，不出现未定义输出；由 M1、M5、M8 测试。
5. 双实例／双计划／尾音叠加与 DI 试听：状态不串用、资源峰值受限，试听补偿不污染正式 Rig；由 M5、M6、M8 测试。

---

## 1. 结论和规划基线（实施前）

以下为制定计划时的基线；当前交付见 [M0／M1 验收记录](../../validation/2026-11-06-m0-m1-results.md) 和 [M2 验收记录](../../validation/2026-11-07-m2-results.md)。

**下一步是音频核心开发。第一项应交付“可重复运行的离线音频工程”，随后建立图执行与安全切换；不是立刻堆 Amp 型号，也不是继续把模拟旋钮做得更完整。**

| 当前内容 | 已有证据／限制 |
| --- | --- |
| 产品方向、图与控制契约、界面原型 | 文档与可点击 HTML 已存在；部分工程默认仍为提案 |
| 四路端点、交换、走线和 Tap | 有两条 Node 检查；只验证原型中的纯逻辑／处理器 |
| Preset、Tuner、Meter、MIDI 界面 | 浏览器原型；无真实音频、音高检测或外部 MIDI |
| C++ 核心、DSP、资源加载、AU／VST3／Standalone | 均无源码、构建目标或可运行产物 |
| Git、CI、依赖锁定 | 当前 bessel-main 没有 Git 元数据；文档历史提交描述不能代替当前版本标识 |
| 本机工具 | arm64、macOS 26.2；Apple Clang 17.0.0、CMake 4.3.3、Node v24.14.0、make、auval 可用；未发现 ninja |
| 本机宿主 | /Applications 可见 Logic Pro.app；未发现 Cubase.app，未启动或检查版本／许可证 |

方案取舍：完整引擎和效果库全部做好再接宿主，会太晚发现状态／延迟问题；先把原型包成插件，会掩盖核心缺口。推荐“小核心闭环→早期宿主验证→真实 Amp/Cab 纵向闭环→完整产品”，复用现有设计，并优先验证不可晚改的边界。

## 2. 开发顺序、依赖与阶段出口

| 顺序 | 阶段与交付 | 放行必须观察到什么 | 后续依赖 |
| --- | --- | --- | --- |
| M0 | 工程与离线验证底座 | 无界面构建／测试／渲染从干净目录跑通，零测试不能算通过 | 所有后续阶段 |
| M1 | 可编译的信号图和基础 DSP 契约 | 解析输入证明顺序、分支、声道、延迟及独立状态正确 | M2、桌面薄适配 |
| M2 | 实时执行、提交与资源退役 | 取消／乱序／队列满／销毁均可重复验证，process 无禁用操作 | M3、M4、M6 |
| M3 | 参数、Scene、保存与声音版本 | Scene 不建图，控制归属明确；跨进程恢复相同配置与输出 | 正式预设、自动化、UI |
| M4 | AU／VST3／Standalone 薄适配 | Logic AU、Cubase VST3、独立版分别验证；不等完整 UI | M6、M8 |
| M5 | 一个真实 Amp 后端＋Cab 卷积 | 两实例真实处理；参考输出、许可、CPU／内存和音质证据 | M6、M8 |
| M6 | 尾音、预加载、旁路与延迟重配置 | 真实 Delay／Reverb、侧链及切换压力下旧声音安全保留 | 完整纵向样机 |
| M7 | 正式编辑器接引擎 | 原型确认操作均走真实命令；显示生效／pending／失败 | 可操作的纵向样机 |
| M8 | 完整纵向样机验收 | 两路 Amp/Cab、控制、恢复、DI A/B、两个宿主闭环 | 才可扩大效果库 |
| M9 | 目标硬件候选可行性 | 在候选 ARM 设备上实测相同 Rig 和输出，不按桌面 CPU 推断 | 硬件预算、模型复杂度 |
| M10 | 可用测试版与后续首发 | 按品类补真实算法、资源库和演出体验，逐模块独立验收 | 商业首发另定范围 |

允许的并行只有三条：M0 后的算法／资产许可与参考渲染调查可和 M1–M3 并行；M1 和 M2 基础接口稳定后，M4 薄适配可和 M3 并行；M3 命令／快照协议固定后，M7 可先做最小正式面板。它们分别拥有 modules/assets、adapters、ui 的文件，不同时修改核心公共接口。M8 是共同汇合点。

M4 不需要等待真实 Amp，但其最终放行要补齐 M3 状态／Scene。M5 的最终放行依赖 M2 生命周期及 M3 参数／声音版本。M6 的核心过渡试验可在 M2／M3 后用测试计划推进，真实 Amp 组合与宿主结论再汇合 M4／M5；宿主环境暂缺不阻断独立核心研发。M9 不阻塞桌面样机，但应先于大量扩展模型或宣称硬件兼容。

首轮本机验证以 macOS 的 Logic AU、Cubase VST3、Standalone 为目标；Cubase 尚未就绪的项目单列外部环境缺口。Windows x64 延续顶层草案作为候选平台分支，是否纳入首个测试版最迟 M10 前确认；它的构建／扫描／实宿主检查不作为首轮 macOS 核心工作的前置条件。

以下按依赖和结果推进，不承诺日历日期。M0 完成后才能估算工程成本，M4 宿主试验和 M5 后端测量完成后再估算测试版工期；不把一个 Amp 原型的耗时外推成完整效果器工期。

## 3. 拟新增文件与模块接口

以下均为**拟建结构**，不是现有源码。实现者可在同一职责内细分文件，公共边界变更必须同步测试和计划。

| 拟建路径 | 职责 |
| --- | --- |
| CMakeLists.txt、CMakePresets.json、cmake/ | bessel_core、bessel_render、bessel_core_tests；后续 AU／VST3／Standalone 目标 |
| include/bessel/domain/、src/domain/ | 稳定身份、RigDocument、参数／端口描述、schema 与 DeviceProfile |
| include/bessel/engine/、src/engine/ | 图验证／编译、缓冲与延迟计划、Engine、提交队列、计划回收 |
| src/control/、src/application/ | Scene／绑定、命令回执、快照、撤销重做、布局路由及完整事务 |
| src/modules/utility/、amp/、cab/、dynamics/、time/ | 真实 DSP 模块；测试算子仅位于 tests/support/ |
| src/assets/、src/persistence/ | 后台导入、哈希、许可元数据、版本化编码和安全保存 |
| adapters/juce/、ui/ | AU／VST3／Standalone 的平台接入，正式界面；核心不反向依赖 |
| tools/render/、tools/bench/、tools/validation/ | 离线渲染、固定工作负载、音频指标、实时禁用操作检测 |
| tests/unit/、integration/、stress/、host/、fixtures/ | 确定性核心测试、并发／资源压力、各宿主记录、合成与授权输入清单 |
| third_party/manifest.json、licenses/ | 接入时记录精确版本、源码／二进制哈希、许可及分发条件 |
| outputs/validation/<run-id>/ | 每轮日志、音频、JSON 指标、环境和源码清单；生成物不当作源码 |

首批公共接口建议（在 M0／M1 形成头文件；错误、容器、编码实现留在内部）：

```cpp
struct ProcessSpec { double sampleRate; uint32_t maxBlockFrames; uint32_t maxChannels; };
struct AudioBlockView; // 预先持有的分平面 float 缓冲视图；含实际帧数／声道数，不拥有内存
struct ProcessContext; // sample position、tempo、transport；零帧不推进音频时间
struct ParameterEvent; // generation、稳定地址、sampleOffset、controlRevision、物理值
struct RuntimePlan; struct PlanToken; struct SubmitResult; struct AppliedSnapshot;
struct RigDocument; struct DeviceProfile; struct CompileResult;

CompileResult compileRig(const RigDocument&, const DeviceProfile&, const ProcessSpec&);
// 仅非实时线程调用：资源解析、分配、校验、预热在 prepare/compile 服务完成。
void Engine::prepare(const ProcessSpec&);
SubmitResult Engine::submitPrepared(PlanToken);
void Engine::process(AudioBlockView, std::span<const ParameterEvent>, const ProcessContext&) noexcept;
AppliedSnapshot Engine::readApplied() const; // 非实时消费者；读已发布的一致快照
void Engine::collectRetired();               // 仅非实时线程
```

PlanToken 由非实时计划仓库持有／回收；音频线程只处理有界句柄，不用 shared_ptr 的最后一次引用释放代替实时回收设计。AudioBlockView 的输出所有权、输入输出别名和无输入清零规则在 M0 头文件注释及测试里固定；未分配端口保持静音。

## 4. 分阶段执行任务

### M0：建立能运行且不会假通过的音频工程

**产物／文件：** 根 CMake 文件，tools/render/main.cpp，tests/unit/smoke_test.cpp，tests/fixtures/manifest.json，tools/validation/capture-run.py，third_party/manifest.json，docs/validation/audio-entrypoints.md。

**接口：** 产生 bessel_core 库、bessel_render 工具、bessel_core_tests 测试程序。约定 bessel_render render／compare 子命令；命令失败必须返回非零状态。

- [x] 核对当前来源和工作区，决定恢复原 Git 仓库还是创建独立历史；保留原文件，不捏造旧提交。Git 尚不可用时生成源码 SHA-256 清单记录基线，不能填虚假提交号。
- [x] 固定 C++20、构建选项、离线 core-debug／core-release、ASan+UBSan 和 TSan 分离配置；默认关闭桌面和设备初始化。M0 不需要引入 JUCE。
- [x] 先写“恒等处理保持输入／未连接输出为零／非有限结果失败”的 smoke；测试程序缺失或零测试时构建验收失败。固定输入 [0, 1, -1, 0.25]，不是空断言。
- [x] 建立最小缓冲与 Engine::prepare/process 契约，通过恒等测试；创建脉冲、正弦、扫频、静音和确定随机输入生成器，记录种子／哈希。WAV 编解码属于工具侧。
- [x] 从独立构建目录构建、运行 CTest、生成并重新读取一份 float WAV；记录采样率、声道、帧数、预期样本及完整命令／退出码。
- [x] 新入口经过实际运行后写 README；再接入可用 CI 的配置。没有远端权限时交付本地检查，不把“写了 CI YAML”称为远端通过。

**放行：** 干净构建和测试均退出 0；实际注册并运行至少一个音频测试，输出样本与输入一致、无 NaN/Inf。失败测试能令命令非零；全跳过不放行。映射 V08 的基础子集，不宣称实时或音色已验证。

### M1：信号图、基础模块与参考渲染

**产物／文件：** domain/rig_document.hpp，engine/graph_compiler.hpp/.cpp、buffer_plan.cpp、latency_plan.cpp；src/modules/utility/；tests/unit/graph_test.cpp、block_test.cpp、latency_test.cpp；tests/support/test_modules.hpp。

**接口：** 消费 ProcessSpec、RigDocument、DeviceProfile；产生 compileRig、准备好的 RuntimePlan，以及结构化诊断（节点／端口／失败类型）。错误不能只是一段未定位的文字。

- [x] 先写稳定 ID、端口兼容、非法音频环／侧链环、多输出与未连通路径测试；非法提交不能修改原图。四组逻辑端点分别送不同标记信号，验证不会串路。
- [x] 实现 Input／Output、Gain、显式 mono/stereo 转换、Split／Merge 和测试固定延迟；合流增益、极性及转换规则版本化。建议首版 stereo→mono 使用 (L+R)/2，作为工程提案记录。
- [x] 用测试算子 G(x)=2x、S(x)=x² 验证非交换顺序：S(G(x))=4x²，G(S(x))=2x²；只交换两个 Gain 不能证明顺序改变。测试算子不出现在产品模块菜单。
- [x] 用两路已知增益、反相、脉冲验证 Split/Merge 和独立实例历史；整理布局不得改输出哈希。复制实例只复制配置，不共享可变历史。
- [x] 用人工 17 样本算法延迟验证并联补偿；另加 48 kHz 下 5 ms 的意图 Delay，证明其 240 样本效果时间没有被补偿抹掉。模块 latency／tail／warmup 分开报告。
- [x] 参数化测试 44.1／48／96 kHz、32／64／128／256／512／1024 帧，并加入 0、1、31、127、257、4097 帧和可变序列。超过准备容量按预分配上限分段，零帧不推进音频时间；事件偏移随分段调整。
- [x] 定义非有限输入策略并测试：建议受影响输入样本清零并计数，不在 process 格式化日志；非法采样规格在 prepare 侧拒绝。显式采样率重准备，不能沿用旧状态。

**放行：** 所有解析参考测试通过；基础 float 参考建议 maxAbsError≤1e-6，无 NaN/Inf、越界或声道串扰。此阈值只用于基础测试，不推广到 Amp、卷积或跨 SIMD。映射 V01／V02／V03／V08 的已实现子集。

### M2：实时边界、事务提交与异步生命周期

**实际产物／文件：** include/bessel/engine/realtime_engine.hpp、detail/spsc_queue.hpp、realtime_guard.hpp；src/engine/realtime_engine.cpp、realtime_guard.cpp；src/application/rig_service.cpp；tests/unit/transaction_test.cpp、rig_service_test.cpp、queue_test.cpp、guard_test.cpp；tests/stress/lifecycle_test.cpp。仓库与状态机封装在 RealtimeEngine::Impl，保留 M1 Engine。

**接口：** submitPrepared、readApplied、collectRetired；命令携带 requestId／editRevision／generation。回执至少区分 accepted、applied、rejected、superseded、busy；状态机与核心契约一致。

- [x] 先建立可控任务调度器和真实执行器测试：慢 A／快 B，B 取代 A 后 A 不得迟到覆盖；提交进队列后再次核验令牌。测试控制时间，不靠随意 sleep 碰运气。
- [x] 实现 Preparing→Ready→CommitQueued→Applied→Retired 及失败终态；Draft 属于调用者文档，校验在非实时 compileRig 内进行，不伪造持久的 Draft／Validating 状态。新计划只在块边界提交，非实时仓库在音频确认退役后释放。
- [x] 测试准备失败、取消、队列满、重复回执、已 applied 后撤销、processor 级 service 关闭与引擎销毁；错误时旧 generation 继续运行且渲染仍正确。真实 UI／插件关闭留待 M4／M7。
- [x] 控制侧多来源先串行化，再送预分配有界队列；连续值合并、离散事务 busy／重试分开。用最小队列容量强制溢出，不能靠大容量掩盖问题。
- [x] 检测音频线程 new/delete（含对齐与数组形式）、受控锁、文件入口 hook 及计划析构；完成静态代码／依赖人工审阅与运行期守卫，明确不拦截任意系统调用／私有分配器，第三方库在 M5 重查。
- [x] Debug 下跑 ASan+UBSan，另跑 TSan；Release 跑真实独立音频／观察线程压力。两种场景各 10000 次请求，均触发提交／取消／退役，最终回执完整、资源全部回收；四配置各 12/12 CTest。

完整 Rig 替换从目标文档值开始。Preparing 期间兼容控制迁移、Scene 与所有权在 M3 实现；交叉淡化与尾音在 M6，不以本阶段切换宣称无缝。

**放行：** 故障注入全部得到规定回执和旧声音；无 sanitizer 报告，守卫覆盖的禁用操作计数为 0；循环至少 10,000 次提交／取消／退役且仓库回到稳定容量。这个次数是本计划的工程起点，不是充分安全证明。映射 V07／V09。

### M3：参数、Scene、控制权、预设与恢复

**实际产物／文件：** `src/control/control_runtime.cpp` 集中参数／Scene／绑定编译与有界运行；`src/persistence/state_codec.cpp` 集中 codec／原子保存／身份辅助。公共域类型、engine／service 集成、`tests/unit/control_test.cpp`、状态／控制集成／并发／跨进程检查已接入；入口见 [M3 文档](../../validation/control-state-entrypoints.md)。

**接口：** ParameterAddress=instanceId+parameterId；产生基础值／Scene 覆盖／有效值／控制来源快照；Rig 保存与 DAW 完整状态是不同入口。编解码类型不进入 DSP 公共接口。

- [x] 先写参数单位／范围／归一化版本测试，再实现平滑和 sampleOffset 消费；越界值、未知参数、旧 generation 事件必须有明确策略。
- [x] 测试 Scene A 固定值、B 踏板范围及不同目标切换；pickup／hold／immediate、无解 pickup、断连和 Host Slot 占用分别读回。Scene 切换 generation 不变，controlRevision 增加，无资源加载或图编译。
- [x] 测试移动保持 ID、复制生成 ID 且不复制宿主占用、删除保留失效映射、撤销恢复原 ID；宿主槽不按 UI 顺序重建。首版槽数 128、Scene 数 8 沿用草案作为可调整提案，M4 试验后再锁定。
- [x] 分开测试“普通音色库导入”和“DAW 完整恢复”：已有 Host Slot 占用时导入带冲突映射的 Rig，默认保留宿主槽身份，不匹配目标失效并提示；只有显式采纳预设映射才替换。DAW 完整恢复还原保存快照的映射和值，Scene 切换不得重映射 Host Slot。
- [x] 准备新路由时改变旋钮、Scene、宏与 Host Slot，提交边界迁移兼容目标的最新控制值；删除目标旧事件失效，不写入新节点。容量不足返回 busy／拒绝，不能无界工作。
- [x] 建立一致快照发布；只序列化同一 generation+controlRevision。Preparing 时保存，跨进程重新打开应恢复已提交声音，recoveryDraft 仅作为草稿。
- [x] 保存 Rig 不默认写入临时 Stomp／试听补偿；DAW 状态保存规定的有效控制目标。用临时文件＋替换并注入写入失败，旧文件仍可打开。
- [x] 测试缺资产、哈希不符、更高 schema、未知算法／参数版本、损坏文件；新工程受影响输出静音，当前演奏时新加载失败保持原声音；迁移生成副本。

**放行：** 配置读回一致；相同版本／输入／预热后恢复渲染误差符合对应模块规格。generation 不因 Scene 改变；无跨快照混合，旧数据未被破坏。映射 V04／V05／V06，准备期间并发补充 V07。

执行说明：当前 schema 1 不迁移未知旧／未来格式，规范化生成副本、原始数据拒绝且保留；只验证 Utility Gain／Bypass。物理绑定 bypass 与临时 Stomp 重叠明确拒绝。真实 DAW、UI、模型及尾音仍属后续范围。最终四配置、独立审查与边界见 [M3 记录](../../validation/2026-11-08-m3-results.md)。

### M4：尽早接入 Logic、Cubase 与 Standalone

**产物／文件：** adapters/juce/BesselProcessor.cpp、BusMapper.cpp、HostParameterBridge.cpp、HostStateBridge.cpp、StandaloneMain.cpp；tests/host/logic-au.md、cubase-vst3.md、standalone.md；相应 CMake 目标与隔离输出配置。

**接口：** 只适配核心 AudioBlockView／ProcessContext、参数事件和已发布状态；不复制一套 JUCE 专用 Rig／DSP。先用 Gain＋测试延迟暴露格式问题，正式菜单不提供测试算子。

- [x] 固定 JUCE／格式 SDK 版本、许可、编译器与标识；首轮 macOS 采用 JUCE 的 AU（AUv2）、VST3、Standalone。Windows VST3／Standalone 为可独立推进的候选分支。AU 的四字符 manufacturer/plugin code、Bundle ID 和宿主参数 ID 在发布前锁定；不假定原型 UI 技术栈可直接沿用。
- [x] 输出留在 build／隔离目录，关闭自动复制到系统插件目录。先做核心调用和格式验证；Logic 必须扫描 AU 的安装／验证操作另按明确授权执行，不能把格式验证冒充 Logic 验证。
- [x] 明确 mono→mono、mono→stereo、stereo→stereo 及辅助总线组合。单轨默认不虚构四组可用声卡通道；四个逻辑端点通过显式 BusMapper 连接，缺端口返回可重映射诊断。
- [ ] **Logic AU：** 扫描／验证、插入轨道、不打开编辑器恢复工程、播放／停止、参数手势、自动化回放、Bounce 和工程重开；脉冲与旁路参考轨比较宿主对齐。auval 成功只是前置证据。
- [ ] **Cubase VST3：** 单独执行加载、离线导出、automation、工程重开／无编辑器首块、不同总线和宿主延迟对齐。记录实际版本；尚无宿主环境时保持“未验证”，不拿 Logic 结果代替。
- [ ] **Standalone：** 默认设备关闭，先测选择和配置状态机及离线同核输出；获准后才测真实声卡、设备断连重连、采样率变化。错误不能触发自动出声或改变系统音量。
- [ ] 测试 host tempo／transport 对核心时钟的输入、变速和跳转；外部同步时 Tap 不覆盖宿主。测量实际参数事件粒度，未证实采样精度就不宣称样本精确。
- [ ] 若 Windows 分支并行启动，先建立同核心构建／单测／VST3 扫描证据；远端机器和 Cubase 不可用时记录缺口，不能宣称 Windows 已支持，也不能据此暂停 macOS 核心工作。是否纳入测试版在 M10 前明确。

**放行：** 三种适配分别有产物身份与操作证据；目标宿主工程保存／重开声音与映射正确，离线输出与核心参考一致。M3 尚未合入时只允许标“薄适配 smoke 通过”。映射 V03／V04／V06／V10。

续记 2026-11-09：内部版本／许可声明和开发标识已锁定，分发资格与正式标识仍待确认。按明确授权首次安装用户 AU 并通过严格 auval；独立版最终界面复查通过，未点击 Enable。实际 VST3 九种总线组合、合法可变块、48／96 kHz reprepare 与双实例状态隔离已有四配置证据。Logic 工程、Cubase 与实际设备仍未放行，详见 [宿主前置续记](../../validation/2026-11-09-m4-host-preflight.md)。

### M5：真实 Amp 后端与 Cab IR

**产物／文件：** modules/amp/AmpBackend.hpp、AmpModule.cpp；modules/cab/Convolver.cpp、CabModule.cpp；assets/asset_store.cpp、asset_manifest.cpp；tests/integration/amp_reference_test.cpp、cab_reference_test.cpp、asset_failure_test.cpp。

**接口：** 后端封装 prepare／reset／process、采样规格、latency／warmup／cost 和版本；资源加载在非实时侧完成。输入校准、Rig Input Boost、Rig 输出补偿、最终监听音量分层。

- [ ] 并行调查候选真实后端：格式支持、许可证、商业分发、模型权重许可、参考实现、输入标定、采样率限制、状态大小和双实例成本；交付选择记录后接入一个。不能把“开源推理器”当作所有模型获授权。
- [x] 先用小型解析 IR 和直接卷积参考验证卷积，再测真实获授权 Cab。验证 mono/stereo、IR 长度、采样率不符、截断／重采样策略、极性、算法延迟和尾音。
- [x] Amp 同固定输入／预热／参数对照选定后端的独立参考输出；在接入前确定数值容差和参考的独立来源。后端限制采样率时显式拒绝，或交付有延迟与混叠测试的重采样适配。
- [x] 两个 Amp、两个 Cab 同时运行；只激励其中一支检查另一支状态不污染。相同权重可共享，reset／历史与参数不得串用。
- [ ] 测坏文件、错误哈希、资源删除、后台取消、版本缺失；旧计划继续运行。新工程缺资源遵守静音／unresolved 规则。
- [ ] 固定 Clean／Crunch／High Gain／Bass 的授权 DI 及不同输入电平做电平、频谱、混叠、CPU／内存测量；这些是评价集合，不要求用一个模型假扮四种产品音色。
- [ ] 导出离线试听文件交本人评价动态、噪声、失真质感、手感相关表现；未经真实演奏测试不能据离线文件承诺端到端手感。记录接受／需修改／未听三种状态。

**放行：** 真实后端、IR、授权与参考输出可追溯；双实例和资源失败用例通过，资源消耗有测量。本人音色评价单列，不能由测试程序代签。映射 V01／V02／V03／V06／V08／V09／V12。

2026-11-10 切片：锁定 NAM Core0.6.0，支持受限 LSTM 与用户模型的固定完整档 WaveNet；已交付 Cab、资产工厂、真实双路与独立参考。上面未勾选的完整评价集合、实时／双路成本与本人实琴音色评价保留；两秒合成试听状态为“未听”，不代替授权 DI 集合。完整范围及证据见 [M5 记录](../../validation/2026-11-10-m5-first-audio-results.md)。

### M6：侧链、时间效果、预加载与切换

**产物／文件：** modules/dynamics/Gate.cpp；modules/time/Delay.cpp、Reverb.cpp；engine/transition_plan.cpp；application/preload_service.cpp；tests/integration/transition_test.cpp；tests/stress/transition_budget_test.cpp。

**接口：** TransitionPlan 明确新旧 generation、预热、重叠峰值、尾音上限、固定宿主延迟 L 与降级策略。模块声明普通旁路、spillover／截断以及 Freeze 等持续尾音能力。

- [ ] 实现带侧链 Gate 和一个真实 Delay／Reverb；验证侧链环拒绝、声道布局与节拍同步。不能用固定延迟测试算子代替时间效果音质验收。
- [ ] 针对预先固定输入测试参数／旁路平滑与模块状态保留；为切换残差、峰值和尾音确定场景规格，再写断言，不用任意“峰值小于 1”代表无爆音。
- [ ] 双计划独立状态＋后台预热；新图失败不变声。试验新计划不断输入、旧尾音停止接收新输入，尾音到预算上限后明确淡出退役。
- [ ] 注入后台准备、双计划重叠、IR 缓存及多个退役尾音的峰值压力；容量不足拒绝新切换或采用用户事先选择的短静音策略，不暗降质量。
- [ ] 用测试计划演练 L=64：新算法延迟 32 可补足，新延迟 128 必须 pending；播放期间报告不变。停止但未完成宿主重配置时仍不得启用；Logic 与 Cubase 分别验证重配置路径。
- [ ] 快速连续切换、A/B/A 取消、尾音未完再切换、Prepare 中保存与关闭编辑器；同一 Rig 控制迁移和不同 Rig 默认 Scene 使用不同测试。

**放行：** 所有过渡组合分别标记连续切换／可保留尾音／短静音／不可用；无无限退役资源增长，旧图在失败时仍正确。只有实测过的组合可宣称连续。映射 V01／V03／V05／V07／V09。

### M7：把原型转为正式、可读回的编辑器

**产物／文件：** ui/、application/commands/、application/layout_router.cpp、application/undo_history.cpp、application/preset_slots.cpp；tests/integration/editor_command_test.cpp；tests/host/editor-workflows.md。

**接口：** 版本化命令＋AppliedSnapshot，包含 accepted／pending／applied／rejected；UI 不持 DSP 指针。几何路由在应用层校验，不进入音频 process。

- [x] 根据现有原型锁定正式 UI 实现方案，先做一条真实 Input→Gain→Output 和真实峰值／RMS 遥测；关闭编辑器声音继续。不得继续用模拟电平装饰正式处理状态。
- [ ] 正式命令实现添加、连线、占槽 SwapSignalPositions、空槽布局移动、复制、删除及撤销。以稳定 ID 和引擎回执判断成功；图事务和几何校验整体成功才提交。
- [ ] 将现有原型案例转成正式命令测试：四路平行、强制交叉拒绝、绕开占槽、Cab/Amp 直接对调、Split/Merge 角色拒绝；实际渲染证明顺序改变。纯布局操作不增加音频 generation。
- [ ] 几何搜索未找到路径时完整回退并提示调整位置；不能用遮罩藏交叉，也不能添加隐形 Split/Merge。正式路由能力独立验证，不把原型有限搜索当最终算法保证。
- [ ] 参数面板读取真实描述、单位、范围和型号能力；固定捕获模型不提供虚假的原设备 Tone Stack。浏览器菜单只列当前真正可用的模块／资源。
- [ ] 实现 120 个 Preset 位置的应用层索引、Save／Save As、占位覆盖确认及失败保护；位置数不成为核心 Rig 数量限制。正式保存不读取原型 localStorage。
- [ ] 接真实 Tuner、MIDI Control Map／Learn、Tap／BPM、Global Setup。Tuner 用生成音高、谐波／噪声／静音固定输入测试音分与稳定时间，再做本人实琴测试；MIDI 断连／突发／溢出策略必须验证。
- [ ] 输入校准、Rig Boost、输出补偿和监听增益在 UI 中明确归属；Preset 不覆盖全局校准和设备监听。缩放、键盘输入、精调及真实操作路径验证后保留记录。

**放行：** UI 操作后引擎读回、保存数据和输出一致；错误不会出现成功状态；未接入功能显示明确状态。Tuner 精度／MIDI 时延指标在各子任务开始前固定。映射 V04／V06／V10／V11。

### M8：完整纵向样机与 DI A/B

**产物／文件：** tests/fixtures/rigs/vertical_slice.json；application/audition_session.cpp、level_match.cpp；tests/integration/audition_test.cpp；tools/bench/；docs/validation/vertical-slice-report.md。

**验收 Rig：** Input→侧链 Gate→Split→两组真实 Amp/Cab→Merge→Delay→Reverb→Output；另设两份预设和多个 Scene，覆盖不同算法延迟、Host Slot、旁路与尾音。全链不是让每次用户操作都重建整个文档。

- [ ] 用正式 UI 建立链条、交换模块、调参、切 Scene、保存、重开；绑定稳定 ID、音频和状态证据，执行 V01–V12 的样机子场景。
- [ ] 离线 DI 比较固定 Cab 对比两个 Amp；隔离引擎／状态，固定区间、预热、尾音和校准来源。重放不得重复校准，不与实时输入混合。
- [ ] 电平匹配只作用于试听链末端补偿；取消后 Rig、Scene、宿主状态和监听音量不变。静音／过短 DI 不产生自动补偿；Amp+Cab 捕获不能冒充 Amp-only。
- [ ] Logic AU、Cubase VST3、Standalone 对同输入和已准备状态比较输出与延迟；跨 SIMD 不要求逐位相等，误差按 M5 的算法规格判断。
- [ ] Release 下跑固定 Rig 的回调测量；单独记录后台加载、双计划及尾音叠加。性能与 sanitizer 分开测，不拿 Debug 耗时作产品预算。
- [ ] 获准后用真实声卡和本人乐器验证设备路由、噪声、音色、端到端延迟、长时间运行；无授权／无设备时保留为未验证，不启动输出。
- [ ] 逐项记录支持／限制：采样率、最大 IR／模型、总线、宿主版本、质量档位、过渡资格和已知问题。测试版门槛未过不能用截图代替。

**放行：** 样机相关验收行全部有证据或明确外部阻塞；有外部阻塞只能称相应子集通过。真实声音、本人与宿主评价分别记录，不能将 V01–V12 整行笼统标成全通过。

### M9：硬件候选可行性验证

**产物：** 目标 ARM 候选的构建／驱动试验、固定 Rig 音频与性能报告、DeviceProfile 初稿；不在本计划猜芯片型号或直接启动硬件产品工程。

- [ ] 依据 M5／M8 的模型、内存和 deadline 测量选择候选；核对许可和目标架构依赖。先移植核心及离线测试，再测驱动。
- [ ] 相同输入、资产、质量、规格比较桌面与候选输出；测稳态／加载／双计划／尾音峰值、内存、温升与持续运行。
- [ ] 获具体设备授权后测往返延迟和 dropout；失败时限制支持配置并提供诊断，不静默关模块。未实测的硬件配置只可标估算。

**放行：** 有候选硬件证据后再定可支持模型和硬件预算；不以桌面 Apple Silicon 成绩宣称未来硬件通过。映射 V08／V09／V12。

### M10：从样机扩成可用测试版

**顺序：** EQ／Volume／Pan、Compressor／Limiter → Boost／Overdrive／Distortion／Fuzz → 完善双 IR／Delay／Reverb → Chorus／Phaser／Flanger／Tremolo → Pitch／Octave／Detune、基础 Looper。Tuner 与真实 MIDI 已在 M7，不拖到最后才让基础演奏操作可用。具体品类可按试用反馈调整，不能把本表写成已承诺全部首发。

- [ ] 每个模块独立交付参数单位、算法／参数版本、prepare/reset、参考输入输出、延迟／尾音／成本、保存恢复、异常和本人试听记录；每批回归既有声音版本。
- [ ] 提供获授权的 Clean／Crunch／High Gain／Bass 入门内容；内置音色离线可用。120 个位置不等于已有 120 个成品音色。
- [ ] 本地资源库补分类、来源、标定、标签、筛选、收藏、缺资产重定位；云社区和 Capture 训练另立任务。
- [ ] 在 M6 测量基础上做 Setlist、演出预检和显式切换资格；未经验证不显示“无缝”。
- [ ] macOS、Logic／Cubase 的目标版本分别验收；若 Windows 纳入测试版支持，再完成对应构建／宿主／设备验收。补安装、卸载、签名／公证、干净机器、更新与回退验证。分发／发布需要后续具体任务授权。
- [ ] 首发前确定旧声音版本支持窗口、用户文档、模块清单及已知限制。第三方插件托管、合成器、完整 Capture、硬件量产均后置独立规划。

**放行：** 按实际交付模块和平台建立测试版支持清单；不是按效果类别名称覆盖率判断质量。

## 5. 验证如何执行、如何判断通过

### 5.1 现有命令与拟建命令严格分开

计划制定时可运行的只有以下两项，无音频含义；M0／M1 后新增入口见 [音频入口](../../validation/audio-entrypoints.md)：

```sh
node docs/prototypes/verify-routing.cjs
node docs/prototypes/verify-tempo.cjs
```

**以下是 M0–M8 的路线接口。** core-debug／core-release／core-asan／core-tsan 已在 M0／M1 建立并验证；transaction／control／state／assets 标签、desktop-macos 及 vertical_slice.json 仍属后续阶段，不能作为当前入口。当前渲染使用 .rig 交换格式，具体可运行示例见音频入口。 CMake presets、CTest 测试标签、CLI 参数应在各自阶段实现并记录帮助输出。默认用系统 make，不要求本机尚不存在的 ninja。

```sh
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug --no-tests=error --output-on-failure

cmake --preset core-asan
cmake --build --preset core-asan
ctest --preset core-asan --no-tests=error --output-on-failure

cmake --preset core-tsan
cmake --build --preset core-tsan
ctest --preset core-tsan --no-tests=error --output-on-failure

ctest --test-dir build/core-debug -L 'graph|blocks|latency' --no-tests=error --output-on-failure
ctest --test-dir build/core-debug -L 'transaction|control|state|assets' --no-tests=error --output-on-failure

cmake --preset desktop-macos
cmake --build --preset desktop-macos

cmake --preset core-release
cmake --build --preset core-release

build/core-release/bin/bessel_render render --rig tests/fixtures/rigs/vertical_slice.json --input <authorized-di.wav> --output outputs/validation/<run-id>/render.wav --report outputs/validation/<run-id>/render.json
build/core-release/bin/bessel_render compare --actual outputs/validation/<run-id>/render.wav --reference <reference.wav> --spec <module-tolerance.json>
```

Release 测量前也要执行对应 configure／build，不能直接引用其他配置的二进制。桌面集成测试不能全部藏在 CTest mock 里：AU 格式验证、Logic 操作、Cubase 操作和真实设备记录分别保留。

### 5.2 数值、性能与听音采用不同标准

| 层次 | 判断方法 |
| --- | --- |
| 图／身份／事务 | 确定断言；ID、generation、队列结果、目标、错误类型完全符合契约 |
| 基础解析音频 | M1 的基础 float 参考 maxAbsError≤1e-6；帧数／声道／脉冲位置准确 |
| Amp／IR／重采样／时间效果 | 在实现前为各模块固定参考、预热、误差／频响／混叠／尾音标准；不能用同一实现生成“独立参考” |
| 内存／并发／实时边界 | sanitizer 零错误；已覆盖禁用入口零触发；资源有界；注明守卫未覆盖的第三方／系统调用 |
| 回调性能 | 固定 Release、机器、Rig、资产、负载和冷热缓存；报告 p50／p95／p99／p99.9、max、超 deadline 次数、dropout、峰值内存，不能只报平均 CPU |
| 设备与主观音质 | 真实操作／本人听音单列；离线正确不等于演奏延迟或音色已满意 |

建议的第一轮性能工作负载：M8 完整 Rig，44.1／48／96 kHz，各测 64／128／256 帧；32 帧作为低延迟压力档，512／1024 继续做功能和块一致性检查。模型不支持的规格必须显式拒绝或使用已验证适配，不能跳过后称全规格支持。

每个代表性可支持配置建议 5 分钟预热＋30 分钟测量，再在 48 kHz／128 帧跑 2 小时加载／切换压力。deadline=frames/sampleRate；例如 48 kHz／64 帧约 1.333 ms。候选工程目标是 p99.9<0.7×deadline，同时本轮观测超 deadline／dropout 为 0；记录 max 与环境争用。此为本计划建议，M0／M5 基准后明确接受或调整，不能先修改阈值再把旧失败称通过，也不能据有限时长保证永久零 dropout。

无设备驱动器只能报告模拟回调超时和调度结果；实际 dropout 只在真实宿主／设备运行中计量，未运行时填“未测”，不能填 0。

图内算法对齐、插件宿主轨道对齐、声卡端到端延迟是三个不同测量；人工 Delay 的有意时间单独保留。重采样、模型和驱动延迟分别计入，不用某个局部的低延迟数字代替总体验。

### 5.3 验收矩阵覆盖归属

| 验收行 | 主责阶段 | 必须留的关键证据 |
| --- | --- | --- |
| V01 路由／侧链 | M1、M6、M7、M8 | 非交换参考输出、实际 UI 重排及非法图保留旧声 |
| V02 实例独立 | M1、M5、M6 | 单支激励、reset、历史状态与参数隔离 |
| V03 延迟 | M1、M4、M6、M8 | 脉冲、意图 Delay 保留、两个宿主轨道对齐 |
| V04 身份／自动化 | M3、M4、M7 | ID／槽映射读回、真实 DAW 自动化回放 |
| V05 Scene／切换 | M3、M6、M8 | generation／controlRevision、波形、尾音、失败旧声 |
| V06 保存／资产／版本 | M3–M5、M7、M8 | 跨进程／宿主重开、缺资源与版本错误保护 |
| V07 并发／销毁 | M2、M3、M6 | 确定性乱序用例、sanitizer、退役线程日志 |
| V08 规格／块 | M0、M1、M5、M8 | 完整参数矩阵、零块时间、分段事件与输出 |
| V09 实时／性能 | M2、M5、M6、M8、M9 | 守卫、deadline 分布、dropout、重叠峰值 |
| V10 各种桌面适配 | M4、M7、M8 | 分别记录 AU／VST3／Standalone 产物与真实操作 |
| V11 UI 一致性 | M7、M8 | 用户路径＋引擎快照＋保存读回＋渲染 |
| V12 音质／硬件 | M5、M8、M9 | 授权 DI、独立参考、混叠／频谱、本人意见、候选实机 |

### 5.4 每次交付的证据包

outputs/validation/<run-id>/ 至少包含 environment.json、source-manifest.json、commands.jsonl、results.json、必要的输入／输出哈希与音频、host-notes.md。授权素材不能公开时保留受控定位和哈希，不复制到公共仓库。

记录提交及未提交差异；无 Git 时明确写“无 Git”，保存源码清单和变更文件哈希。记录 CPU／OS／编译器／依赖、配置、采样率／块长／声道／质量、Rig／模型／IR 身份、预热／尾音区间、预期与实际、退出码、未验证项。输入或依赖改变后只重跑受影响证据，不能复用已不适用批准。

最终状态采用“已验证完成／已实现未验证／等待外部环境／等待本人评价／失败停止”，不能把没有 Cubase、没有真实声卡测试或没有听音藏在“全部通过”后面。同类失败两次无新证据，记录预期、实际、已试路径并改诊断，不盲目重试。

## 6. 什么时候需要补决策

| 决策／条件 | 最迟时间 | 可以先推进的工作 |
| --- | --- | --- |
| Git 来源、依赖版本与工具入口 | M0 | 文档、现有原型检查 |
| Logic／Cubase 的具体版本、目标 OS 和测试环境 | M4 宿主验收前 | M0–M3、隔离格式构建；不要求现在先安装 Cubase |
| Amp 后端、模型／IR 来源与商业许可 | M5 接入前 | M1–M4 的测试算子、解析 IR 和接口 |
| 基础参数单位、增益归属、声音版本语义 | M3／M5 各自实现前 | 沿用核心契约，冲突形成可审阅变更 |
| 正式 UI 框架、槽数、Scene／Host Slot 数 | M4／M7 锁定前 | 核心不把原型 8 槽／0–100 写死；固定宿主列表发布前验证 |
| 音色认可、声卡路由、监听与安装许可 | 对应真实测试前 | 离线渲染、报告、测试音频和隔离构建 |
| 硬件候选和预算 | M9 | 软件测量，不能提前宣称硬件兼容 |
| 测试版效果清单、旧声音支持窗口 | M10 | 完整纵向样机和逐模块验证 |

本轮已具备确定开发顺序所需信息，余项在依赖出现前处理；不要求用户先一次回答全部工程问题。

## 7. 本次 M0／M1 执行边界与结果

**本次已完成 M0 与 M1 的第一批核心用例：** 建立工程→真实恒等渲染→Input/Gain/Output→Split/Merge→用非交换测试证明顺序→脉冲延迟／块矩阵。每个小交付先复现待实现行为，再实现并运行对应检查；完成后保存证据及明确变更，不自动扩展到整个路线。

第一批已通过真实入口重复以下结果（具体命令、输出和限制见验收记录）：输入固定 WAV 和 Rig，得到确定输出与 JSON 报告；改串联顺序会产生解析预期的差异；非法环／端口失败有定位诊断；没有连接的输出静音；零块／超大块不破坏状态。**这只是基础离线核心验收，不是 Amp 音质、实时声卡或宿主验收。**

## 8. 本轮实际检查记录（仅计划基线）

- 工作目录：/Users/fc/Documents/bessel audio/bessel-main；git status --short --branch 返回 128，not a git repository。未创建 Git、未提交。
- node docs/prototypes/verify-routing.cjs：退出 0；八端点、四路平行、交叉拒绝、模块避让、信号对调、身份保留、多端口保护；连续修改 3 accepted／3 retained。
- node docs/prototypes/verify-tempo.cjs：退出 0；实际 Tap 处理器 500 ms=120 BPM、长间隔重置、最大值限制。输出虽然写有 multi-tap averaging，但等间隔输入不能区分正确平均与只取最近间隔，因此不据此认定平均算法覆盖充分。
- routing 的连续修改循环捕获所有异常并打印计数，没有逐项断言预期接受／拒绝；3 accepted／3 retained 是观测值，不能代表完整回归保障。前面的独立 assert 对端点、路由、对调、身份与端口保护仍有效。后续移植到正式命令测试时补明确候选断言；Tempo 补非等间隔固定时间输入的精确预期。
- 原型 SHA-256：08eb8dd1765aa7ac636d65db631ec2fdec2582a699f787ae4f2ba2590956365b。
- 两项检查不证明真实 UI 浏览器路径、任何 DSP、实时性能、AU／VST3、Standalone 或本人听音；计划及后续 M0／M1 均未启动声卡、DAW 或插件安装。
- 本计划与 README 链接完成后检查路径和文档引用；音频、宿主和硬件验收保持待实现／待验证。

## 9. 宿主格式依据

用户指定 Logic Pro／Cubase 后，AU 属于首轮桌面范围。以下官方资料于本轮核对；不是 BESSEL 已通过宿主兼容测试的证据。

- [Apple：Logic Pro 与 Audio Units](https://support.apple.com/en-gb/102082)：Logic Pro 支持 AUv2／AUv3。本计划首轮采用 JUCE AUv2，不将 AUv3 扩展列为前置工作。
- [Steinberg：Cubase 插件安装与管理](https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/installing_and_managing_plugins/installing_and_managing_plugins_plugin_manager_installing_vst_plugins_c.html)：官方文档支持 VST3；用户实际 Cubase 版本仍需在 M4 记录，不假定就是该文档版本。
- [JUCE 官方 CMake API](https://raw.githubusercontent.com/juce-framework/JUCE/master/docs/CMake%20API.md)：共享代码可生成 AU／VST3／Standalone 格式目标；AU 仅 macOS。这里是路线依据，实施时必须锁定版本，不能以 master 浮动构建。
- [Apple：Logic 插件扫描与验证](https://support.apple.com/en-ie/122179)、[JUCE：总线布局与 auval](https://juce.com/tutorials/tutorial_audio_bus_layouts/)：格式验证与真实宿主扫描／使用分别验证，不能相互代替。

检索使用 agent-reach 的 search／web 路由；本机缺少 mcporter（退出 127），改用网页检索核对官方来源，未安装工具或插件。

## 10. M0／M1 执行记录

用户后续授权“先做 M0＋M1”。实际完成独立核心、同步离线图执行和工具；四配置各 7/7 CTest（25 核心＋15 CLI 用例）通过，五组独立参考渲染误差均为 0。两项工具边界缺陷已补回归并经独立复审关闭。Git 仍不可用，以源码哈希绑定结果。详见 [验收记录](../../validation/2026-11-06-m0-m1-results.md)；M2 及后续任务未自动启动。

## 11. M2 执行记录

用户随后要求继续，推进至 M2。2026-11-07 最终四配置各 12/12 CTest，通过 55 个 C++ 用例＋15 个 CLI 用例；每配置包含两种各 10000 次请求的真实并发压力。独立复审的四项发现已修正，三项独立反例重放通过，取消回执窄竞态分支经静态复核。源码无构建输入漂移，以哈希、基线差异及完整日志绑定。详见 [M2 记录](../../validation/2026-11-07-m2-results.md) 和 [API／停止约定](../../validation/realtime-entrypoints.md)。此为 M2 当轮结论；随后 M3 的执行见下一节。

## 12. M3 执行记录

2026-11-08，M3 参数、Scene、控制所有权与状态保存／恢复已完成限定核心子集。最终 Debug／Release／ASan＋UBSan／TSan 各17/17 CTest，每配置125个C++＋19个CLI，零跳过、无构建输入漂移。包含每配置10000控制命令＋101图请求的真实并发、独立进程实际音频恢复及保存失败读回。分项审查五处、整体审查两处P2已修正并独立重放；最后两处修正后重跑完整矩阵。详见 [M3记录](../../validation/2026-11-08-m3-results.md)。用户要求继续推进；M4实际实施及宿主证据另行记录，此处为 M3 历史结论，M4 后续状态见下一节。

## 13. M4 执行记录

2026-11-08，已建立锁定 JUCE、标准库总线／时钟／设备门控、128 固定参数、实际处理器／状态桥和 AUv2／VST3／自定义 Standalone 开发包。隔离 AU／VST3 音频和新实例恢复已有运行证据；原型仍未连接核心，实际 Logic／Cubase 与物理设备仍待验证，不标记 M4 全部完成。验证范围、最终矩阵和限制见 [M4记录](../../validation/2026-11-08-m4-results.md)，复现命令见 [桌面入口](../../validation/desktop-entrypoints.md)。
