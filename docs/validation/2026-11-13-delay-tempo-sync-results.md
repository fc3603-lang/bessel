# 2026-11-13 延迟跟随宿主速度

基于提交 `f93f553` 之后的工作树。本人指定的任务（“做延迟速度同步”）。

## 做了什么

### 宿主速度送到模块（核心）

此前引擎收到 `ProcessContext::tempo` 后不使用，模块读不到速度。

- `Processor::setTempo(double)`（默认空实现）。`RuntimePlan::setTempo` 在每个音频块开头由 `Engine::process`／`RealtimeEngine::process` 调用，只有速度变化（或新计划的第一块）时才遍历模块；无分配、无锁。
- 包着别的模块的两层（采样率适配 `rate_adapter.cpp`、旁路 `bypass.cpp`）转发给内层。
- 没有传走带位置与播放状态：同步只跟速度，不对齐小节线。

### 延迟的同步档位

`delay.digital` 新增离散参数 `sync`（0…5，默认 0）：Off、1/4、附点 1/8、1/8、1/8 三连音、1/16。非 Off 时延迟时间＝该音符在宿主速度下的时长（`delaySyncBeats`，四分音符为 1 拍），上限为延迟线长度 2000 ms（很慢的速度下被限制而不是报错）；`time` 旋钮的值保留，切回 Off 即恢复。速度或档位变化在音频运行中沿用原有的抽头交叉淡化。

### “选项”参数

- `effectParameterChoices(typeId, parameterId)`（`effects.hpp`）给出选项名；`EditorParameter::choices`。
- 编辑器：带选项的离散参数显示为**步进旋钮**（步长 1，文字是选项名，可键入选项名），沿用旋钮已有的拖动、自动化按钮与手势逻辑；没有做下拉框。
- 宿主参数（已自动化时）显示选项名并可从选项名解析。

### 兼容

延迟的参数目录多了一项。旧工程没有 `sync` 的值，按“已保存的参数可少于目录”的既有规则以默认值 Off 打开，声音不变。

## 测试

- `effects_delay_sync_follows_the_host_tempo`（核心）：回声落点按 拍数×60／速度×48000 手算——120 BPM 下五个档位为 24000／18000／12000／8000／6000 帧，150 BPM 的 1/4 为 19200，20 BPM 的 1/4 被限制为 96000；Off 时不受速度影响；运行中速度由 120 变 60（无参数事件）后稳态直流不出现掉落，复位后落点为 12000；越界与非整数被拒。
- `editor_delay_sync_follows_host_tempo_with_a_named_choice_knob`（桌面）：经 `processBlock` 与宿主走带接口取速度——1/8 在 120 BPM 为 12000 帧、150 BPM 为 9600 帧；旋钮步长 1、文字为选项名、拖到 1/4 后落点 19200；自动化后宿主参数名为 “Digital Delay Sync”，0／当前值／1 的文字为 Off／1/4／1/16，“1/8 triplet” 解析为 0.8，宿主写 0.6 得到 1/8；保存重开保留档位；删去 `sync` 值的旧状态重开为 Off 且时间仍为 10 ms。
- 既有的效果目录一致性、无分配检查覆盖新参数。

## 未验证与限制

- **没有在 Logic 中试过，也没有听音**：Logic 报告的速度是否如预期（含速度自动化、变速工程）没有验证。
- 没有 Tap Tempo：独立运行或宿主不提供速度时按 120 BPM。
- 不对齐小节线；速度连续变化时每次变化触发一次交叉淡化，快速的速度渐变可能听到音高之外的拖尾变化，没有测试。
- 只有延迟用到速度；颤音、移相、镶边、合唱的速率仍是赫兹。
- 步进旋钮在只有 6 个位置时拖动手感较粗；没有在真实窗口里操作过。

## 矩阵结果

core-debug／asan／tsan 各 31/31；desktop-amp-debug／asan／tsan 各 46/46；desktop-macos-debug 42/42；desktop-amp-release 43/43。AU 探针 PASS，`auval -v aufx Bssl Hnkl` SUCCEEDED，已覆盖安装到用户授权的组件目录。
