# M3 控制、预设与状态入口

本页记录当前标准库 C++20 独立核心的控制路径。公共类型见 [control_document.hpp](../../include/bessel/domain/control_document.hpp)，应用入口见 [rig_service.hpp](../../include/bessel/application/rig_service.hpp) 和 [realtime_engine.hpp](../../include/bessel/engine/realtime_engine.hpp)。M1 同步 Engine 与 M2 graph-only 请求仍保留；旧 [M2 入口](realtime-entrypoints.md)中的延后功能说明不适用于本页 controlled 路径。

实际可控模块为 `utility.gain` 的 `gain` 与 `bypass`。gain 使用物理单位 `linear`、范围 [-16,16]、schema 1、默认 64 帧平滑；bypass 为离散 [0,1]，不平滑。Scene、macro、Stomp、Host Slot 是核心数据／控制机制；本页不表示已有 JUCE、DAW 宿主、声卡、真实 Amp／Cab 或 M6 无缝切换验证。

## 线程与拥有关系

处理器持有 `RealtimeEngine` 和 `RigService`，UI 可以独立销毁。单一音频线程调用 `process`，不可重入；所有构造、请求、codec、文件、快照读取与回收均在非实时侧。`process` 不拥有传入的 planar float 缓冲或 `ParameterEvent` span；地址字符串和事件须活到本次调用结束。

`RigService` 默认拥有一个异步编译 worker。`beginPreset` 持有文档副本，依次验证结构／版本／资产，编译 DSP 图与真实参数目录，再编译控制程序。`submitControlled` 校验图、规格、目录、Rig ID 和容量一致性，接管计划及控制对象。失败保留活动音色；准备时不读取音频侧可变状态。

音频侧独占配置值、有效目标、Scene、物理位置／接管状态、Host Slot、macro 当前位和临时 Stomp；这些数组在准备期分配。所有 Scene 与 macro 叶目标预先展开并检查连续控制所有权冲突。`PreparedControl::activate`／`apply`／`takeEvents`／`publish` 属于音频侧；`compileControl`／`prepareTransition`／`snapshot` 属于非实时侧。直接使用低层 `PreparedControl` 时，调用方须保证旧程序活到 activation，读快照时固定程序寿命；优先由 engine 管理这些责任。

## 请求接收、应用与收集

以下代码使用真实公共 API。先建立一次 engine／service，非实时侧提交请求；默认 worker 在后台准备，不能在返回后假定已经应用。

```cpp
#include "bessel/application/rig_service.hpp"
#include "bessel/persistence/state_codec.hpp"

bessel::RigPreset examplePreset() {
    bessel::RigPreset p;
    p.graph.rigId = "example";
    p.graph.nodes = {{"i", "utility.input"}, {"g", "utility.gain"},
                     {"o", "utility.output"}};
    p.graph.connections = {{"i", "out", "g", "in"},
                           {"g", "out", "o", "in"}};
    p.controls.baseValues = {{{"g", "gain"}, 0.5f}};
    return p;
}

// 非实时侧；以下对象由处理器持有。
bessel::RealtimeEngine engine{{48'000.0, 128, 1}};
bessel::RigService service{engine};
std::uint64_t editRevision = 0;
std::uint64_t controlSequence = 0;
auto request = service.beginPreset(examplePreset(), {}, ++editRevision,
                                   bessel::RigLoadMode::replaceRig);
```

`BeginResult.outcome == accepted` 只表示预约／派发成功。请求经过 `preparing`、`ready`、`commitQueued` 才能在有效非零帧块边界成为 `applied`，也可能 `rejected`、`superseded`、`cancelled`。成功接收的 full-Rig `editRevision` 严格递增；新请求替代更旧的意图。取消在音频认领之前成功，之后返回 `tooLate`。准备失败的诊断通过 `service.readRequest(ticket).diagnostics` 读取。

```cpp
// 单一音频线程的离线块示例；真实回调采用同样的 process 调用。
float input[128]{}, output[128]{};
const float* inputs[] = {input};
float* outputs[] = {output};
engine.process({inputs, outputs, 128});

// 非实时侧定期读取；一次 process 不保证 worker 已准备好。
auto requestStatus = service.readRequest(request.ticket);
auto active = engine.readApplied();
auto planReceipts = engine.collectRetired();
```

`collectRetired()` 也重试保留在 Ready 中的提交；提交队列满时不需要重编译。持续不收集最终使仓库 `busy`。收集回执后应在调用方保存：槽复用后旧 ticket 会失效。回执按仓库扫描，不保证全局时间顺序；同一计划可先返回 applied，后来返回 retired。

## 控制命令、所有权与水位

确认活动 controlled 请求后，非实时侧投递命令。`generation` 绑定活动图；`sequence` 必须非零并且在该 engine 所有已接受控制之间严格递增，跨图切换也不能重置。

```cpp
auto current = engine.readApplied();
if (current.generation != 0) {
    bessel::ControlCommand c;
    c.generation = current.generation;
    c.sequence = ++controlSequence;
    c.kind = bessel::ControlCommandKind::manual;
    c.address = {"g", "gain"};
    c.value = 0.75f; // manual 使用物理参数单位。
    auto posted = engine.postControl(std::move(c));
    // 检查 posted.outcome；accepted 仍须等音频侧判定。
}
auto controlReceipts = engine.collectControlReceipts(); // 非实时侧周期调用。
```

`postControl` 拥有命令字符串；generation、不可变地址／范围等错误可立即拒绝，动态所有权由音频侧整笔判断。accepted 占用固定事务槽，直到终态回执被收集；容量满返回 `busy`。`collectControlReceipts` 返回 ticket、sequence、实际 generation、controlRevision 及 applied／rejected／stopped，并释放返回的槽；返回值构造失败不消费回执。Scene／macro fanout 整笔应用或整笔拒绝，一次成功命令只增加一次 `controlRevision`。

| 命令 | 值与策略 |
| --- | --- |
| `manual` | 物理单位；编辑当前 Scene 的显式值，否则编辑 base。已获得物理所有权时须 `explicitRelease=true`；Host 占用时仍拒绝。 |
| `scene` | `id` 指定已编译 Scene；不重建图，不增加图 generation，不清除 DSP 历史；清除临时 Stomp。 |
| `physical`／`disconnect` | `id` 指 source；physical 值为 [0,1]。disconnect 保留位置及已获得的所有权。 |
| `macro` | `id` 指 macro，值为 [0,1]；所有叶目标按 manual 所有权规则原子应用。 |
| `bindHost`／`hostValue`／`releaseHost` | slot 是稳定身份，值为 [0,1]；绑定要求空槽、有效且未被占用的目标。 |
| `stomp` | 仅临时离散 bypass，值为 0／1；momentary 跟随值，非 momentary 在 1 时翻转。Host 占用目标时整笔拒绝。 |

物理 takeover 有 `immediate`（使用记忆位置）、`pickup`（到达／跨过锚点）、`hold`（发生实际移动才接管）。等待中的手动编辑更新锚点并检查可达性；已接管后，断连也不隐式放弃所有权。Host 占用在自动化静止时仍优先，相关绑定读回为 `hostSuspended`。Scene 切换不重绑 Host。`ControlState` 公开 source、绑定状态／锚点／最后位置、连接状态和 Stomp；这些是运行状态。

`ControlDocument.macros` 保存定义；`ControlState.macros` 的 `MacroReadback{id,position,hasValue}` 保存最近实际 macro 位置，包含物理输入驱动 macro 的位置。普通 Rig 保存不包含这组运行位置；DAW 状态保存并恢复它。macro 位置本身不表示所有叶目标当前仍由它占有。

controlled 计划上的 `postParameter` 同样走 manual 事务、engine 全局 sequence 和控制回执，占用控制容量，不合并。保留的 graph-only 路径使用每 generation／目标单调的 mailbox sequence，同目标合并；两者语义不能混用。`process` 传入的音频线程 `ParameterEvent` 保留 sampleOffset，controlled 计划也受所有权与目录平滑约束；它不产生非实时事务 ticket，不能靠 lastSequence 判断这种事件已完成。

## 三种装载政策与身份

`beginPreset(preset, profile, editRevision, mode, restore, adoptPresetHostBindings)` 明确选择政策；`restore` 仅允许且必须用于 `restoreDaw`。推荐 DAW 恢复使用专用 `beginRestore`。

| mode | 激活时采用的状态 |
| --- | --- |
| `replaceRig`（默认） | 新预设配置与 defaultScene；默认保留最新音频侧已占用的旧 Host Slot。传 `adoptPresetHostBindings=true` 才采用候选预设 Host 映射。 |
| `sameRigEdit` | 要求当前 controlled Rig 身份一致。准备期建立语义兼容映射，激活时迁移最新音频已应用的配置、Scene、目标、接管、macro、Stomp 与 Host 状态；新目标采用草稿配置。 |
| `restoreDaw` | 使用保存的 frame 与 Host 映射／值，不继承当前活动 Rig 的 Host。物理源恢复为断连，重连遵循声明的 takeover。 |

same-Rig 编辑仍提交新图 generation；Scene 命令不提交新图。迁移按实例／参数身份以及类型、算法、参数定义和绑定语义判定，不能按界面位置迁移。音频先排空已有控制，再迁移该时刻最新状态；准备期间的控制不会被准备快照覆盖。紧邻切换而迟到的旧 generation 命令仅经明确兼容映射重定向，删除／不兼容目标拒绝。expectedGeneration 在接收与提交边界复核，过期候选不能覆盖更新的图。`beginPreset(..., sameRigEdit)` 的期望 generation 由引擎在接收请求的同一临界区内取“此刻已应用的 generation”（`RequestInfo::expectAppliedGeneration`），因此接收时不会因并发提交而同步返回 `rejected`；接收之后才出现的更新 generation 仍按上述规则在提交边界使该候选以终态 `rejected` 结束。

Host 目标删除或语义失配后保留 slot、精确地址、normalizedValue 与 occupied，但 `targetValid=false`。这一无效状态具有粘性：以后出现同名地址也不自动恢复自动化。`hostValue` 仍能更新无效槽的记忆值，不影响音色。显式 `releaseHost` 后再 `bindHost` 才重新建立有效绑定；显式采用的预设映射本身若带 false，也保持 false。初次载入没有旧活动映射时采用预设的映射。

非实时身份辅助函数见 [state_codec.hpp](../../include/bessel/persistence/state_codec.hpp)：`moveNode` 保留 ID；`copyNode` 分配不同 ID，不复制 Host 占用；`deleteNode` 保留孤立 Host 地址；撤销可保留／恢复输入文档副本。`importPreset(incoming,currentApplied,false)` 返回副本并保留当前 Host map，true 才采用传入 map。运行时默认保留政策取的是激活时最新音频状态；单纯调用 import 辅助函数不能替代这一点。

## 一致快照、保存与恢复

`readApplied` 只给计划元数据；保存用 `readDawState()` 的完整一致对象。`ControlFrame` 将 generation、controlRevision、lastSequence、配置 document 和运行 state 放在同一次发布中。音频使用三个预分配 POD 缓冲，非实时读者固定缓冲后复制；音频不等待读者。发布饱和或有界读取重试失败会造成快照滞后，engine 可返回上次完整 DAW 快照；尚无 controlled 发布时可能为 nullopt。

因此不能把一次返回当成“所有投递已应用”。需要确认特定控制时先核对终态回执，再核对 frame 与回执的 generation，以及 frame.controlRevision 是否已达到回执 revision；不要跨 generation 直接比较 revision。lastSequence 表示已应用命令的最大 sequence，不表示每个较小 sequence 都成功；拒绝仍以回执为准。恢复会保留文件的 lastSequence，engine 的投递序列检查则针对该 engine 已接受的命令；若使用 sequence 作为保存水位，调用方须使后续序列也高于恢复的 lastSequence，不能仅因旧水位较大就认定新控制已应用。读回描述目标值，不是平滑中某一采样值，也不包含 delay／模型等 DSP 历史。

```cpp
// 非实时保存：statePath 由调用者提供；pending 可为空或为待准备请求。
std::vector<bessel::Diagnostic> saveState(
    bessel::RealtimeEngine& engine, bessel::RigService& service,
    const std::filesystem::path& statePath,
    std::optional<bessel::PlanTicket> pending = std::nullopt) {
    auto state = engine.readDawState();
    if (!state)
        return {{"no_applied_state", "", "", "no coherent controlled state yet"}};
    if (pending)
        state->recoveryDraft = service.readDraft(*pending);
    auto bytes = bessel::encodeDawState(*state);
    if (!bytes)
        return bytes.diagnostics;
    return bessel::atomicSave(statePath, *bytes.value);
}

// 非实时侧；bytes 是调用者已读取并保留的原始文件内容。
bessel::BeginResult restoreState(bessel::RigService& service,
                                 std::string_view bytes, std::uint64_t revision) {
    auto state = bessel::decodeDawState(bytes);
    if (!state)
        return {bessel::RequestOutcome::rejected, {}};
    return service.beginRestore(std::move(*state.value), {}, revision);
}
```

调用方须保留 decode 的 diagnostics 与原始 bytes；上例仅展示恢复派发，界面错误展示应使用实际诊断。`beginRestore` 还对 typed DawState 做同等结构／版本检查，仍是 accepted≠applied。保存期间 Preparing 草稿只能作为可选 `recoveryDraft`；不能放入 committed 冒充已应用。`readDawState` 不自动附草稿，`readDraft(ticket)` 只读 service 所持该 ticket 的候选副本；`beginRestore` 应用 committed／applied，不自动应用 recoveryDraft。

普通预设保存用 `makePresetForSave(state.committed,state.applied)`，再 `encodePreset`／`atomicSave`。它保留 base／Scene 配置与 Host map，不将当前物理位置、活动 Scene 选择、macro 当前位或临时 Stomp 写成默认音色。需要主动固化当前有效音色时，使用 `captureCurrentSound`：它返回副本，将有效值写入 base 和当前 Scene，并更新图的 base 参数；不会改活动运行对象，也不会自动移除绑定或 Host。DAW 保存使用 `makeDawState` 或 engine 返回对象，包含运行状态与可选草稿。

codec 为有界二进制 schema 1，校验 checksum、UTF-8、长度、计数、枚举、有限值、重复身份与清单。`validatePreset` 返回规范化副本；空模块清单补为 builtin 算法／参数 schema 1、quality `standard`。不支持的 schema／算法／参数／quality 版本明确拒绝，不隐式迁移或改写原文件。当前 schema 1 是未发布开发格式，包含 `HostSlot.targetValid` 和 macro readback；不承诺兼容较早 WIP 字节。codec 只检查结构；真实参数范围、语义恢复与配置可支持性由控制编译器进一步检查。

`validateAssets` 在非实时侧读取外部资产，检查缺失／不可读与 SHA256 不匹配；状态文件不嵌入资产。codec 本身不加载资产。结构、资产或编译失败不改变当前活动音色；编码失败不写文件。`atomicSave` 在目标旁独占创建临时文件，检查写／flush／close 后 rename；失败清理自己创建的临时文件，保留原目标，支持 `duringWrite`／`beforeRename`／`rename` 故障注入。它不保证 fsync 崩溃持久性、元数据保留或并发写者顺序，不能推导其他文件系统／平台保证。

## 固定容量与当前支持边界

`ControlLimits` 默认参数 64、Scene 8、Host Slot 128、展开 binding 128、source 128、macro 128、Stomp 64，元数据估算预算 4 MiB；工程上限分别为 512／32／256／512／512／512／512。macro 叶目标总数、各 Scene 展开总数与 Stomp 目标总数分别受 maxBindings 约束。控制 ID／命令字符串最多 255 字节且无 NUL；节点／连接／资产等也计入控制元数据预算。这些是当前工程容量，不是永久产品数量。

`RigService` 使用默认控制容量，并把 maxParameters 限为 engine.parameterCapacity 与 512 的较小值。`RealtimeOptions` 默认 repository 8、commit queue 4、parameter 64、maxAudioEvents 256、control 64，构造时合计元数据预算 64 MiB；DSP 内存另受 `DeviceProfile` 约束。codec 独立上限为总字节 4 MiB、累计项目 16384、单字符串 16384 字节；codec 接受不代表能在当前 engine 容量内编译。

Scene 中重复展开的连续 owner、不可解 pickup、不同 Stomp 重叠目标均在准备期拒绝。目前 schema 1 不保存 Stomp 覆盖下物理控制的隐藏底层目标，故编译器拒绝任何 Scene 物理／macro 展开绑定与 Stomp bypass 的目标重叠；不能以看似成功的 DAW 保存替代这项限制。所有控制循环有界并不等于设备 deadline 或无 dropout 证明。

## 关闭与检查入口

非实时侧先 `service.close()`，取消仍可取消的请求并 join 默认 worker；活动音频由 engine 独立持有。再 `engine.requestStop()`，由适配层停止并 join 所有可能调用 process 的外部回调，之后才可 `finishShutdownAfterAudioStopped()`、收集最终计划／控制回执和析构。requestStop 可以与 process 并发，但它不是 join。任何方法不能与同一对象析构并发。注入 Executor 须尽快返回并最终执行或销毁每个 task；关闭后任务成为安全空操作，调用方仍负责外部执行器的寿命。

在仓库根目录执行：

```sh
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug --no-tests=error --output-on-failure
ctest --preset core-debug -R '^core_(control|state|version|control_integration)$|^state_process$' --no-tests=error --output-on-failure
build/core-debug/bin/bessel_core_tests --list
python3 tools/validation/verify-core.py
```

CMake 当前注册 17 个 CTest 项：15 个 `core_` 分组（smoke、graph、blocks、latency、parameters、process、queue、guard、transaction、service、stress、control、state、version、control_integration），以及 Python `offline_tools` 和 `state_process`。`state_process` 驱动 `bessel_state_probe --fixture DIRECTORY`／`--restore STATE OUTPUT.f32`，真实跨进程比较恢复状态与离线采样。Release、ASan＋UBSan、TSan 分别使用 core-release、core-asan、core-tsan 独立配置／构建／测试。以上为入口说明，不是通过记录；结果、源码绑定与未验证项以本轮验收记录为准。
