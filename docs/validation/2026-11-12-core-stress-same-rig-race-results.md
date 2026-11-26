# `core_stress` 偶发失败：same-Rig 编辑的 generation 竞争（2026-11-12）

## 现象

`tests/stress/control_lifecycle_test.cpp` 的 `control_10000_commands_concurrent_prepare_snapshot_save_and_retire` 在四进程并行的 ASan 运行中偶发失败于 `CHECK(request.outcome == RequestOutcome::busy)`。此前已在 `5489d3a` 上复现，与当日桌面层改动无关。

## 诊断

先让失败处打印实际结果、票据、调用前后的已应用 generation 以及 `service.readRequest(ticket)` 的状态与诊断。修复前的基线（`fcbfdfc`，core-asan，四进程并行）第 36 轮得到：

```
beginPreset outcome 2 n 6699 revision 68 ticket 4294967295/0/0
generation before 65 after 66 receipt state 0 outcome 8
```

即 `beginPreset` 同步返回 `rejected`、票据为空（`readRequest` 为 `invalidTicket`，没有诊断可读），而已应用 generation 恰在调用前后从 65 变为 66。`beginRequest` 的同步拒绝只有四个条件：revision 不递增（68 > 67，不成立）、rigId 为空（不成立）、计数溢出（不成立）、`expectedGeneration` 与当前 generation 不符。只剩最后一项。

## 根因（服务缺陷，不是测试假设过窄）

`RigService::beginPreset` 在 `sameRigEdit` 下先调 `control.readApplied().generation`，再调 `control.beginRequest({revision, expected, rigId})`。两次调用各自进入引擎的控制互斥区，但音频线程提交新图不经过该互斥量。上一个编辑已排队、尚未被音频认领时，音频若恰在两次调用之间应用它，`beginRequest` 看到的 generation 就比服务刚读到的大 1，请求被同步拒绝。

调用方没有传入任何 generation，这个“过期”完全产生在服务内部；被拒时也没有票据和诊断。文档（`control-state-entrypoints.md`）对 `beginPreset` 的同步结果只描述了接收／忙／停止，以及异步的 `rejected`／`superseded`／`cancelled` 终态，所以测试的断言与契约一致，不应放宽。

桌面层 `adapters/juce/BesselProcessor.cpp` 的编辑路径同样走 `sameRigEdit`，快速连续编辑时会遇到同一窗口（本次未在桌面层验证其表现）。

## 修复

- `RequestInfo` 增加 `expectAppliedGeneration`；`ControlHandle::beginRequest` 在自己的临界区内**只读一次**当前 generation，用它同时作为期望值和比较值。
- `RigService::beginPreset` 不再预读，改为对 `sameRigEdit` 设该标志。
- 音频 `process` 路径未改动，仍不加锁、不分配。

第一次修改只把读取挪进了临界区，但 `beginRequest` 里仍读了两次（赋值一次、比较一次），新增的回归用例依然失败（5/5，每次 1–3 个拒绝）：音频发布 generation 不持锁，两次读之间仍可能变化。改为单次读取后消失。

接收之后才出现的新 generation 仍按原契约在 `submitControlled` 与音频提交边界使候选以终态 `rejected` 结束，这一点未改变。

## 回归测试

新增 `control_same_rig_edit_begin_never_rejects_against_a_racing_commit`（stress 组）：内联执行器使每个编辑在 `beginPreset` 返回前即已排队，音频线程紧循环处理，连续 4000 次 same-Rig 编辑，同步结果只允许 `accepted` 或 `busy`。修复前单进程 3/3 失败，修复后通过。原用例的断言保留为“只允许 busy”，失败时改为输出上述诊断信息。

## 验证

环境：macOS 26.2，arm64，Apple clang 17.0.0，CMake 4.3.3。代码为 `fcbfdfc` 加本次提交的改动（验证在提交前的工作树上进行，之后只新增了本文件与两处文档说明）。未打开声卡或任何音频输出。

| 检查 | 结果 |
| --- | --- |
| core-asan，4 个 `bessel_core_tests --group stress` 进程并行 × 100 轮 | 400 份日志均为 `4 cases, 0 failures`，无 sanitizer 报告 |
| core-tsan，同法 × 30 轮 | 120 份日志均为 `4 cases, 0 failures`，无 TSan 报告 |
| `ctest --preset core-debug` | 30/30 通过 |
| `ctest --preset core-asan` | 30/30 通过 |
| `ctest --preset core-tsan` | 30/30 通过 |

并行循环的日志在会话临时目录中，未入库。

## 未验证与遗留

- 未构建或运行任何 desktop／amp 配置；`RequestInfo` 新增的是末尾带默认值的字段，现有聚合初始化不受影响，但桌面层未实际编译确认。
- 原失败的出现概率约为 2–36 轮一次，100 轮无失败是强证据而非证明；确定性依据是上面的排除法与新回归用例在修复前后的对比。
- 直接使用 `beginRequest` 并自行传 `expectedGeneration` 的调用方仍有“读后再传”的固有窗口，这属于调用方显式给出的期望，按契约同步拒绝；已在 `realtime-entrypoints.md` 注明。
- `submitControlled` 因 generation 过期而拒绝候选时不带诊断码，调用方只能看到 `rejected` 终态；是否补一个诊断码未在本次处理。

## 合并到 feature/generic-graph（2026-11-13）

经本人同意（“合进来”）无冲突合并。合并后：core-debug／asan／tsan 各 31/31，desktop-amp-debug／asan／tsan 各 46/46，desktop-macos-debug 42/42，desktop-amp-release 43/43；`core_stress` 在 core-debug、core-tsan、desktop-amp-release 各连续重复 60 次无失败（合并前在 Release 上约两次失败一次）。AU 探针 PASS、auval SUCCEEDED，已重装。重复次数有限，不能证明竞争绝不再现。
