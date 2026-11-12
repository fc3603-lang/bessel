# M2 并发准备与块边界提交入口

M2 在独立核心上新增 [`RealtimeEngine`](../../include/bessel/engine/realtime_engine.hpp) 与 [`RigService`](../../include/bessel/application/rig_service.hpp)。M1 的 `Engine`、同步 `loadRig` 和[离线渲染入口](audio-entrypoints.md)继续保留；`Engine::loadRig` 仍须在停止处理时调用，不可与 `Engine::process` 并发。

本页描述保留的 graph-only 入口。M3 新增受控计划、Scene 和持久化，相关参数命令／sequence／快照规则以 [控制与状态入口](control-state-entrypoints.md)为准；两条入口共享生命周期与停止责任。

## 构建与检查

在项目根目录执行，需要 C++20 编译器、CMake ≥3.25、Python ≥3.9；核心使用标准库与线程库。

```sh
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug --no-tests=error --output-on-failure
build/core-debug/bin/bessel_core_tests --list
```

M2 时注册 12 个 CTest 项；当前 M3 共 17 项，在原有分组外增加 `core_control`、`core_state`、`core_version`、`core_control_integration` 和 `state_process`。`core_` 前缀对应 C++ 测试分组，`offline_tools`／`state_process` 是 Python CLI 检查。

只复核 M2 相关分组可执行：

```sh
ctest --preset core-debug -R '^core_(queue|guard|transaction|service|stress)$' --no-tests=error --output-on-failure
```

完整配置使用 `core-debug`、`core-release`、`core-asan`（ASan＋UBSan）、`core-tsan`；每个配置需独立 configure／build／test。保存命令、退出码、日志、环境和源码哈希的入口是：

```sh
python3 tools/validation/verify-core.py
```

脚本还运行两项原型检查；可用 `--presets core-debug core-release` 缩小配置集合，报告须注明未运行配置。以上是可运行命令，不代表本页已执行或通过；本轮实际结果见 [M2 验收记录](2026-11-07-m2-results.md)。

## 推荐调用方式

处理器拥有 engine 和 service，UI 只发起请求、读取状态。下列片段共享同一生命周期；`document`、`profile`、递增的 `revision`、音频 `block` 由适配层提供。

```cpp
#include "bessel/application/rig_service.hpp"

// 非实时侧：构造一次。spec 与 options 在生命周期内不可改变。
bessel::RealtimeEngine engine{{48'000.0, 128, 2}};
bessel::RigService service{engine}; // 默认自有一个编译 worker。
std::uint64_t gainSequence = 0; // 非实时侧持有，只用于 g / gain。

auto request = service.beginRequest(std::move(document), profile, ++revision);
// 只有 outcome == accepted 时 ticket 才代表已保留的请求。
// accepted 仅表示接收；UI 不能据此显示“已应用”。
```

```cpp
// 单一音频线程，回调之间不可重入；block 及其缓冲在调用期间有效。
engine.process(block);
```

```cpp
// 非实时侧定期执行；即使 UI 关闭也须继续收集。
auto active = engine.readApplied();
auto status = service.readRequest(request.ticket);
auto receipts = engine.collectRetired();

// 对当前 generation 的同一地址使用严格递增且非零的 sequence。
// 此例要求当前 Rig 确有 g / gain；检查返回值后再更新 UI。
if (active.ticket) {
    auto posted = engine.postParameter(active.generation, "g", "gain", 0.5f,
                                       ++gainSequence);
}
// 持久保存本次读到的 receipts；收集并释放后的旧 ticket 会变为 invalidTicket。
```

`readApplied()` 是当前计划元数据快照，初始无活动计划时 generation 为 0；它不是等待请求完成的操作。使用 ticket 对照请求，使用 generation 绑定参数目标。`stats()` 返回独立原子计数的值快照，各字段读取不构成同一瞬间的事务快照；不要跨线程读取 M1 `Engine::stats()` 的引用。

## 请求、取消与回收

- `beginRequest` 先保留固定仓库槽，再允许编译；成功接受的 full-Rig `editRevision` 必须严格递增。可省略 `expectedGeneration`；传入时既在接收时检查，也在音频提交边界复核。调用方先 `readApplied` 再传值，两次调用之间音频可能已提交新 generation 而被同步 `rejected`；要表达“相对此刻已应用的图”，设 `expectAppliedGeneration=true`，由引擎在接收的临界区内只读一次并固定下来。仓库满返回 `busy`，不扩容。
- 新请求的接收会替代旧请求意图，包括旧的已排队计划。音频线程在有效、非零帧块边界原子认领请求：B 在 A 认领前被接收，A 不得应用；B 在 A 认领后接收，则 A 可以先应用。只有应用成功才递增 generation。零帧、非法块不提交；无活动计划时输出静音。
- 可见状态为 `preparing` → `ready` → `commitQueued` → `applied` → `retired`，也可转为 `rejected`、`superseded`、`cancelled`。`busy` 是调用结果，不是“已应用”状态；读取状态可能尚未反映音频确认的取消或替代。
- `cancel(ticket)` 在提交认领前成功，认领后返回 `tooLate`。排队后的取消仍保留计划，直到音频确认，或调用者已停止所有回调并完成 shutdown。正在编译的请求也保留租约直到编译完成；取消不能立即腾出这些槽。
- `collectRetired()` 在非实时侧返回回执并销毁可回收计划。若 A 已应用又被 B 退役，期间没有收集，仍返回 A 的 `applied` 和 `retired` 两份回执。回执按仓库槽扫描，不是全局时间顺序。持续不收集最终导致 `busy`；重复收集不会重复返回已返回的回执。槽复用有 serial／requestId 校验，不能用 slot 下标代替完整 ticket。

自管编译 worker 时，先调用 `engine.control()` 获取可复制的 `ControlHandle`，在派发前 `beginRequest`。任务即将编译前必须用 `startPreparation(ticket)` 固定租约；只有返回 `accepted` 才编译，并保证每条完成／异常路径最终调用 `submitPrepared` 或 `reject`，包括期间已取消的任务。编译使用 `control.processSpec()`，不得把其他规格的计划提交给 engine。

`submitPrepared(ticket, std::move(plan))` 在所有返回结果下都接管传入计划。队列满返回 `busy` 时，原计划保留在 `ready`，应使用 `submitPrepared(ticket, nullptr)` 重试；不要重新编译或提交第二份计划。`collectRetired()` 也会扫描一次 Ready 槽并尝试入队。编译／预算／规格失败保留当前活动计划与其 DSP 历史；迟到的旧任务不能复活已替代请求。

移出内容后的 RuntimePlan 的 `valid()` 为 false，不能提交。收集回执时先构造完整返回值，再消费确认并回收；分配／诊断复制异常不会吞掉尚未返回的回执，可在非实时侧重试。

## 参数与回调责任

graph-only 计划的 `postParameter` 仅在非实时侧调用，复制地址字符串；原字符串只需活到调用返回。instanceId／parameterId 非空，每个最多 255 字节；value 必须有限，generation 必须匹配当前活动计划，sequence 必须非零且对该 generation／地址严格递增。相同地址合并为最新值；不同地址超过 `parameterCapacity` 返回 `busy`。已接受的 mailbox 更新在后续块边界应用，并发更新可能延至下一块；返回 `accepted` 不保证模块存在或参数已生效，非法目标由处理统计体现。受控计划的同名方法走 M3 事务及所有权校验，需要收集控制回执。

`process` 的 `ParameterEvent` span 保留 sampleOffset 路径：地址和事件内存须活到调用结束，事件按 offset 升序且在当前帧范围内。每次调用最多接收 `maxAudioEvents` 个音频线程事件，超额计入 `invalidEvents`。mailbox 事件在块起点，之后才是该次调用的音频线程事件。graph-only 替换从新文档值开始，不按同名 ID 迁移旧控制值；M3 受控入口显式选择替换、同 Rig 迁移或 DAW 恢复。

每个 engine 只有一个音频消费者。音频线程只调用 `process`；构造、请求、编译、参数投递、状态读取和回收均在非实时侧。输入／输出是调用者持有的 planar float 缓冲；允许准确原地及通道置换，禁止部分偏移重叠。缺失／null 输入为静音，输出指针必须有效，通道数不超过 spec；`process` 不拥有缓冲。较大帧块由现有计划分段处理。

`RealtimeOptions` 固定仓库、提交队列、参数地址和音频事件预算；元数据及最坏地址存储合计受 64 MiB 构造预算约束，DSP 内存另受 `compileRig` 的 `DeviceProfile` 约束。音频每块最多取 `commitQueueCapacity` 个 token、扫描 `parameterCapacity` 个 mailbox，每个 mailbox 至多两次一致性读取；这些是有界工作量，不是设备 deadline 证明。

## worker 与停止顺序

默认 `RigService` worker 在 `close()`／析构时停止并在非实时侧 join。请求持有文档、profile、registry 的副本；自定义模块工厂仍须自行保证捕获值的生命周期。关闭取消本 service 尚可取消的请求，之后编译完成不再向提交队列发布；音频已认领的请求仍可完成应用。单独关闭 service 不停止另行拥有的活动音频计划。

注入的 `Executor` 应尽快返回，并最终执行或销毁收到的每个 `Task`；不可无限持有。丢弃最后一份未执行 task 会取消其预约；任务构造／派发异常也取消预约，已开始编译的租约仍等待完成。任务通过拥有的控制句柄与共享状态生存，不捕获裸 engine／service 指针；service 关闭或销毁后再执行排队任务是安全的空操作。外部执行器及它捕获的对象由调用者管理；不要依赖重复执行任务来重试请求。

```cpp
// 非实时侧停止：适配层负责下面标出的外部步骤。
service.close();
engine.requestStop(); // 可与 process 并发；后续处理输出静音。
// 现在停止并 join 所有可能调用 engine.process 的外部回调。
engine.finishShutdownAfterAudioStopped();
auto finalReceipts = engine.collectRetired();
```

`finishShutdownAfterAudioStopped()` 不依赖额外回调即可排空／回收，且可重复调用。engine 析构也执行此流程，因此析构前必须完成同样的外部停止／join；`requestStop()` 本身不是 join。`ControlHandle` 可比 engine 活得更久：新工作返回 `stopped`，已有编译任务仍可释放租约、读取和收集回执。任何方法都不得与同一个 C++ 对象的析构并发。

## 证据范围

transaction／service 用例覆盖确定性乱序、取消、容量、generation、参数与关闭；queue／guard 和合成并发 stress 提供机制证据。分配探针与守卫只覆盖已接入的路径，sanitizer 结果也须按配置单独报告。它们不证明真实宿主／声卡兼容、回调 deadline、无 dropout、无缝切换、真实 Amp／Cab 音质或 M3 迁移能力。实际配置、失败／未运行项、源码绑定及日志统一见 [M2 验收记录](2026-11-07-m2-results.md)。
