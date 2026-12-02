# 2026-12-02 `desktop_editor_presets` 偶发失败：原因与修正

基于提交 `b9d3fdf`（`feature/generic-graph`），**不含**当时主工作树里未提交的第 3A 阶段改动（合并后的复跑见第七节）（本次在独立工作树里把分支重置到 `b9d3fdf` 再复现）。所以这个偶发失败在第 3A 阶段之前就有。修正只改测试文件 `tests/desktop/editor_presets_test.cpp`，没有改处理器；在第 3A 工作树上没有复跑。

证据目录（本机，`outputs/` 不入库，在主工作树里）：`/Users/fc/BESSEL/outputs/2026-12-02-editor-presets-flake/`。下文的子目录都相对它。

## 一、现象（12-02 矩阵）

1. desktop-amp-debug：`editor_presets_latching_alias_and_per_preset_layouts` 在 `waitEditor` 的检查处失败，终端打出 `waitEditor timeout: busy=1 loading=0 pending=1 contended=1 status=Preset library ready`（`outputs/2026-12-02-phase3a/matrix-final2/desktop-amp-debug.log`）。
2. desktop-amp-tsan：`editor_presets_stale_rows_changed_backups_and_held_switches` 在第 1097 行 `p.requestEditorPerformanceSet(renamed)` 失败（同目录 `desktop-amp-tsan.log`）。

## 二、不是卡死（证据充分）

- 当时以为是 `waitEditor` 等满 25 s、空闲应用一直拿不到主锁。实际上那次整组只用了 13.6 s（同一日志），本次复现的两次失败整组各 5–6 s（`before/failures.txt` 的 `t=`），挂起采样脚本（超过 20 s 就 `sample` 进程）一次都没触发。
- 原 `waitEditor` 在等待循环结束后又读了**三次**（打印诊断一次，`CHECK` 两次）。“timeout” 那一行只要循环后的那次读取是忙的就会打出，并不说明等了 25 s。`contended=1 pending=1` 是缓存读取（`try_lock` 没拿到）固定给出的值，不说明有东西一直占着锁。

## 三、原因

### 1. `waitEditor` 判定用的不是结束等待的那次读取（证据充分）

- 开关线程（`programChanges_`，`prepareToPlay` 时启动）每 10 ms 自己处理踏板按下和 Program Change：测试 `cc(...)` 之后，加载任务由它**稍后**在另一个线程上发起。
- 因此 `until()` 里的 `waitEditor` 常在任务开始前就读到“空闲”，结束等待；紧接着的再读（诊断／`CHECK`）如果恰好落在开关线程刚发起任务之后，就读到忙，测试失败。
- `status=Preset library ready` 也对得上：`startEditorJob` 先 `editorBusy.store(true)`、后更新缓存里的状态文字；这中间的缓存读取看到忙、但文字还是上一次完整读取的。
- 复现：原测试 desktop-amp-debug、8 路并发 120 次整组，2 次失败（`before/l3-r1.log`：`latching_alias…`，打出同类 timeout 行；`before/l3-r4.log`：`footswitches_press_hold_and_page`，没打 timeout 行但 `CHECK` 那次读到忙），都在第 47 行（原 `CHECK`）。
- 直接证据（临时诊断，已删除）：等待结束后 30 ms 内每 0.2 ms 读一次，3 次整组运行共抓到 7 次“读到空闲之后 2–22 ms 又变忙”，全部来自 `until()` 里的 `waitEditor`，状态是 `Loading preset 5／10`，其中一次正是 `contended=1 pending=1 status=Preset library ready`（`probe-busy-after-idle/`）。

### 2. 踏板按下后紧接着改演出设置，撞上开关线程持锁（证据较充分）

- `requestEditorPerformanceSet` 用 `try_lock` 取主锁，拿不到就拒绝且**不写** `lastError`（界面 `LivePanel::send` 据此显示 “Busy: try again”，属设计内行为）。
- 测试在 `cc(127)` 之后立刻改设置。开关线程处理这次按下时调用 `readEditorState()` 读当前页，完整读取期间持有主锁。
- 复现：desktop-amp-tsan 单跑该用例 40 次（8 路并发），1 次失败，诊断行 `perfset refused error='' busy=0 contended=1 pending=1`：没有任务在跑（`busy=0`），错误为空（是 `try_lock` 没拿到），紧接着的读取仍是缓存读取（`tsan-stale-before/`）。
- 另一个临时诊断（desktop-amp-debug）显示按下后 11–22 ms 测试的读取连续 10–12 次拿不到锁，6 次运行里 3 次落在 30 ms 观察窗口内。持锁的是开关线程这一点是按代码推断的（该用例此时没有其他线程会取这把锁），没有用栈直接证明。

处理器本身没有发现错误：没有卡死，忙时拒绝和缓存读取都是既定设计（AGENTS.md：引擎入口、面板生命周期；`docs/development-rules.md` 的“正式面板、预设库与检查器（M7）”和“宿主不送音频与空闲应用”）。与 12-01 的防闪烁问题同类：测试用自己另读的一次结果来判定（见 `2026-12-01-phase1-cleanup-tsan-results.md`）。

## 四、修正（只改测试）

- `waitEditor`：按结束等待的那一次读取判定；只有真的等满 25 s 才打印诊断，诊断里带调用行号（`std::source_location`）。没有加 sleep，没有放宽时限。
- 新增 `setAccepted(p, set, audio)`：改设置被拒、且错误为空（没拿到锁）或为 “Busy: try again”（有任务在跑，或开关线程刚发起的加载还在等音频）时，放一个无 MIDI 的音频块、1 ms 后再试，最多 300 ms（小于 500 ms 的长按时间，免得 `stale_rows…` 里的按下被当成长按）；其他拒绝原样返回。`stale_rows…` 第 1097 行（现第 1120 行）改用它。
  - 第一版不放音频块、最多重试 2 s。`checker` 审查指出：开关线程已经发起加载时，`graphPending()` 要等音频块才会变假，而这个测试程序关掉了空闲应用（`idleApplyMilliseconds = -1`），光重试永远等不到。TSan 下 16 次整组里 3 次正好在新用例的 `setAccepted` 处失败（`tsan-first-helper/`），之后才改成现在这样。
- 新增回归用例 `editor_presets_pedal_loads_race_the_test_reads`：两个闩锁开关（下一段／上一段），来回切换 20 轮，每次按下都换一个预设位置（5 ↔ 10），每次“下一段”按下后立刻改设置，再用 `until()` 等位置和当前预设。

回归用例是否有效：用**原** `waitEditor`（循环后再读并 `CHECK`）和不重试的改设置编译同一用例，desktop-amp-debug 8 路并发 96 次，**7 次失败**，全部在原 `CHECK`（`old-helpers-new-case/`）；最终修正后同样 96 次 0 失败（`after/debug-case/`）。改设置的竞争在这 96 次里没有触发，它只靠上面 TSan 的那 1／40 证明，回归用例对它是压力覆盖，不是确定复现。

## 五、验证

最终代码（`setAccepted` 放音频块的版本），8 路并发，日志全部保留在 `after/`，汇总在 `after/SUMMARY.txt`：

| 配置 | 内容 | 结果 |
| --- | --- | --- |
| desktop-amp-debug | 新用例单跑 | 96／96 通过 |
| desktop-amp-debug | `--group editor_presets`（35 个用例） | 320／320 通过 |
| desktop-amp-tsan | `--group editor_presets` | 16／16 通过，无 ThreadSanitizer 报告 |
| desktop-amp-tsan | `stale_rows…` 单跑 | 40／40 通过 |
| desktop-amp-tsan | 新用例单跑 | 40／40 通过 |
| desktop-amp-tsan | 新用例单跑，临时记录重试耗时 | 80／80 通过；只有 2 次需要重试，最长 28 ms，远低于 300 ms 上限 |

对比：修正前 desktop-amp-debug 同样负载下 2／120 次整组失败（约 1.7%；按这个比例，320 次全过纯属侥幸的概率约 0.5%）；TSan 下 `stale_rows…` 修正前 1／40。只跑了 `editor_presets` 组，没有跑完整 8 配置矩阵（只改了这个测试文件）。

## 六、未做／待定

- 处理器行为没改：踏板按下的同时在 Live 面板里改设置，可能偶尔显示 “Busy: try again”，需要再点一次。是否让 `requestEditorPerformanceSet` 像 `freshState` 那样短暂重试取锁，需另行决定；本次没有改。
- `requestEditorPerformanceSet` 没拿到锁时不写 `lastError`，所以 `LivePanel::send` 会显示上一次留下的、无关的错误，而不是 “Busy: try again”（`checker` 读代码发现，未复现）。`setAccepted` 遇到这种残留错误会直接判失败，不会掩盖真正的拒绝。是否让处理器在这条路径上写入忙碌提示，另行决定。
- 本组其他直接调用 `requestEditor…` 并期待立即接受的地方（例如 `requestEditorSwitch` 之后）没有逐一改成重试，只改了有证据的那一处。
## 七、合并到第 3A 之后复跑（12-02）

第 3A 提交为 `f3b7c80`；本修正（测试文件与本记录）合入其后的工作树，在合并后的树上：

- `ctest -R '^desktop_editor_presets$'`：desktop-amp-debug、desktop-amp-tsan 各一次，都通过。
- 直接连跑 `--group editor_presets`（37 个用例，含新回归用例）：desktop-amp-debug 20 次、desktop-amp-tsan 5 次，全部通过，没有 ThreadSanitizer 报告。
