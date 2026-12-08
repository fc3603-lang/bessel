# Phase 6：DI 循环试听与等响 A/B 工作台（2026-12-03）

基线 `1a2aa12`（`feature/generic-graph`）。状态：已实现，单元、桌面和 8 配置矩阵验证见下；没有在原生窗口、DAW 或真实声卡里验收，也没有用真实 DI 听音。规则见 `docs/development-rules.md` 的“DI 试听与等响 A/B”；之后的集中听音按 [打磨清单](2026-12-03-listening-pass-checklist.md) 做。

## 一、范围

- 核心（不依赖 JUCE）：`include/bessel/engine/audition.hpp`、`src/engine/audition.cpp`。
  - DI 检查：单声道或立体声，0.25 s–5 min，8–384 kHz，样本全有限。
  - 离线重采样：Kaiser 窗 sinc，32 个过零点，截止 0.95·min(1, 比值)，每样本 256 步制表；可中途取消。
  - 哈希：FNV-1a，标明比较用的是哪段 DI。
  - `AuditionPlayer`：播放、Loop、交叉淡化、测量、补偿。
- 处理器（`BesselProcessor::audition*`、`readAudition`）：后台解码（JUCE `AudioFormatManager`，WAV／AIFF）与重采样、A／B 快照、Match、Adopt、Reset。
- 界面：`adapters/juce/AuditionBar.*`。Tools → `DI Audition` 打开，是网格底部的一条，包括：
  - Load DI...、Play／Stop、Loop A–B 双滑块；
  - Capture A、Capture B、Hear A／Hear B；
  - Match 开关、Adopt、Reset、关闭；
  - 文件信息（时长、原采样率、声道、哈希、“calibration unknown”）、当前电平与 A／B 读数、补偿 dB、提示行。
- 预设 schema 不变（仍为 10）。DI 路径、补偿、A／B 快照都不进预设、DAW State、Global Setup 或撤销历史。

## 二、播放与实时安全

- 只有 Play 会开始播放。加载、`prepareToPlay`、宿主恢复状态、打开编辑器或工程都不会；重开工程后没有 DI，也不播放。
- 播放时 DI 替换主输入，所有实时输入（主输入、IN2 侧链、IN3／IN4）一起淡出，不混合。不打开声卡，不改系统音量。
- 开始、停止、Loop 回绕和跳转都是 10 ms 直线交叉淡化：旧的读头继续读过终点，新的读头从起点淡入。整周期的 Loop 因此原样连续。终点在素材末尾 10 ms 以内的 Loop（包括默认的整段）提前 10 ms 结束，使旧读头仍有素材可读。
- 短于 0.1 s 的 Loop 播整段。
- 立体声 DI 进单声道输入时取平均；单声道 DI 送到所有主输入声道。
- 音频线程：
  - 只 `try_lock` 读 clip，抢不到这一块就输出 DI 静音；
  - 不分配、不读文件、不等锁；
  - clip 在消息端释放。
- 解码与重采样在处理器拥有的线程里做，由单独的锁管理线程（持有会话锁时不 join）。`prepareToPlay` 与析构先停止并 join 它，然后才取主锁。采样率改变后按新采样率重新转换；如果当时正在加载，就重新加载那个文件。加载失败时旧 DI 也移除。
- 离线渲染（`isNonRealtime`）与空闲应用不给 DI。独立版的输入校准在处理器之前做，所以不作用于 DI。

## 三、测量、Match 与 Adopt

- 测量点：链末端主输出，补偿之前。
  - 方法：K 加权（BS.1770 预滤波＋RLB 高通），各声道相加，无门限，−0.691 dB 偏移。
  - 范围：只算完整的 Loop 遍数，至少 2 s。每次重新开始先跳过 0.5 s 预热。
  - 另有约 400 ms 的短时表，以及采样峰值。
  - 换 rig 请求、引擎控制修订号变化（拧了旋钮）、Loop 改变、加载新 DI 时重新开始；后两者还清掉两个槽的读数。
  - 都在音频线程做简单累加，经序号计数发布；比较和计算在读取方。
- 读数带 rig 请求号与重启计数。不是当前槽、当前 rig 的读数不会记进槽里。
- Match：
  - A 为参考，B 的补偿为 A 减 B，限 ±18 dB，20 ms 斜坡，只作用于主输出末端；
  - 任一槽未测好、静音或低于 −70 dB 时拒绝并说明原因（开着时重新测得太小，补偿回到 0），不会出现 inf／NaN；
  - 补偿只在 DI 播放时生效，停止后实时输入不被补偿；
  - 超过限幅时提示“limited”，B 补偿后峰值超过 −0.5 dBFS 时提示可能削波。
- Adopt：
  - 把补偿乘进 OUT 1 电平模块的 `gain`（普通参数编辑，经 `requestEditorParameter`）；
  - 然后清空会话，正在响的 rig 成为用户自己的；
  - OUT 1 没有电平模块、`gain` 被宿主自动化或结果超出范围时拒绝。

## 四、A／B 与零污染

- Capture 存当时已应用的宿主状态字节、它的键（三个引擎计数置 0 后的字节）和当时的预设库绑定。
- Hear A／B 走与宿主恢复相同的路径，但不清撤销历史，只丢掉候选 rig 里没有的模块的音色匹配采集。在别的预设上 Capture 的槽，切换时解除绑定。
- 第一次切换前的 rig 和绑定保存为 original。只要后来没有别的图请求、当前 rig 的键仍等于所播槽的键：
  - `getStateInformation` 原样写 original；
  - 预设保存（四个入口）拒绝，提示先 Adopt 或 Reset。
- Reset、关闭工作台或编辑器时把 original 恢复回来。
- 在候选上拧旋钮、自动化、Scene、图编辑、加载预设都会让 original 失效，那时的 rig 算用户自己的：可以保存，Reset 不改回。
- 宿主 `setStateInformation` 结束整个会话；载入失败时 original 仍有效。
- 字节比较的例外：引擎每应用一次 rig，`ControlFrame` 的 generation、controlRevision、lastSequence 就前进一次（宿主的普通恢复也一样，测试另有断言）。所以：
  - Reset 之后、恢复还在等待时保存的状态逐字节相同；
  - 恢复应用之后只有这三个计数不同，测试把它们置 0 后逐字节比较。

## 五、测试

- `tests/unit/audition_test.cpp`（core 组 `audition`，8 项）：
  - `audition_clips_are_checked`：长度、采样率、声道、非有限值、哈希。
  - `audition_resampling_keeps_a_sine`：44.1→48、48→96、96→44.1 kHz，正弦误差低于 −80 dB。
  - `audition_never_plays_by_itself_and_replaces_the_live_input`。
  - `audition_loop_seams_are_seamless`：整周期 Loop 原样连续；不整周期时回绕处相邻样本跳变不超过稳态的 1.05 倍；Loop 到素材末尾（终点 1.0 s 与 0.995 s）回绕处无跳变。变异检验：把交叉淡化换成等功率、去掉末尾提前结束时，本项都失败。
  - `audition_stereo_di_folds_onto_a_mono_input`：立体声 DI 进单声道输入取平均，进立体声输入各走各的。
  - `audition_measures_whole_passes_k_weighted`：满幅 1 kHz 正弦为 −3.01 dB；只算完整遍数；预热；读数带请求号与重启计数；控制修订号变化时重新开始。
  - `audition_trim_ramps_and_is_limited`：斜坡、±18 dB 限幅、NaN 视为 0；停止后实时输入不被补偿。
  - `audition_audio_thread_does_not_allocate`。
- `tests/desktop/editor_audition_test.cpp`（desktop `desktop_editor_audition`，6 项）：
  - `audition_ab_session_never_reaches_a_saved_state`：Capture／切换／Match 期间与 Reset 之后的 DAW State 与预设库文件不变；宿主 `setStateInformation` 结束会话。
  - `audition_match_moves_only_the_trim_and_adopt_writes_out_level`：两个电平相差 6.02 dB 的 rig，Match 补偿 6.02 ± 0.15 dB，链参数不变；Adopt 后 OUT 电平 ×2、补偿归零；静音 DI 拒绝 Match 且补偿保持有限。
  - `audition_bar_opens_from_tools_and_closing_resets`：Tools 菜单打开，关闭与编辑器析构都会 Reset。
  - `audition_candidate_survives_prepare_and_an_unapplied_switch`：候选在 prepare（48→96 kHz、块大小改变、再回 48 kHz）后仍是候选，保存仍是 original，Reset 恢复；切换后不送音频立即 Reset 也恢复。
  - `audition_hold_ignores_readback_and_stays_let_go`：带 LFO Modifier、收过映射 MIDI CC 的 rig 切换后仍是候选、保存仍是 original、预设保存拒绝；拧旋钮放开后改回原值也不再持有。变异检验：键里保留运行中回读时本项失败。
  - `audition_candidate_edits_failed_states_history_and_prepare`：在候选 A 上拧旋钮后不再是候选、可保存、Reset 保留该改动；宿主状态载入失败后保存的仍是 original；切换和 Reset 后撤销历史仍在；改 Loop 清掉读数；加载途中 prepare 到 96 kHz 后载入的是正在加载的文件；加载失败后无可播 DI。变异检验：去掉键比较时本项失败。
- `tests/desktop/standalone_test.cpp` 新增 2 项：
  - `audition_replaces_the_live_input_only_when_asked`：不自动播放；DI 原样进入；回调无分配；离线渲染仍是实时输入；`setState`／`prepare` 停止；96 kHz 重新转换；坏文件拒绝。
  - `standalone_audition_is_not_trimmed_and_mutes_the_device_input`。
- 离屏图（不是原生窗口验收）：`outputs/2026-12-03-phase6/snapshots/32-di-audition.png`。

## 六、矩阵

两轮审查修正之后的工作树（未提交，基线 `1a2aa12`），`outputs/2026-12-03-phase6/matrix-final.sh`，日志在 `outputs/2026-12-03-phase6/matrix-final/`。代码差异哈希（`git diff` 除 `docs/`、`tests/host/` 外，加上未跟踪的源码和测试）`d332abcb…`（`outputs/2026-12-03-phase6/matrix-final-code-hash.txt`）；矩阵跑完后重算仍一致。之后只改了文档。

| 配置 | 构建 | 测试 |
| --- | --- | --- |
| core-debug／core-asan／core-tsan | 通过 | 36/36 |
| desktop-macos-debug | 通过 | 50/50 |
| desktop-amp-debug／-asan／-tsan | 通过 | 54/54 |
| desktop-amp-release | 通过 | 51/51 |

四个 sanitizer 配置（core-asan、core-tsan、desktop-amp-asan、desktop-amp-tsan）的 `LastTest.log` 中 AddressSanitizer／ThreadSanitizer／UBSan 报告为 0。core-asan、core-tsan 日志里 8 项 `audition` 全部 PASS；desktop-macos-debug、desktop-amp-debug、desktop-amp-asan、desktop-amp-tsan、desktop-amp-release 日志里各 16 项 DI 试听用例（8 项核心、6 项编辑器、2 项独立版）全部 PASS。

所有日志都没有 JUCE 泄漏报告（`Leaked objects`）。四个 debug／sanitizer 桌面配置里各有 26 条 `JUCE Assertion failure in juce_Component.cpp:3079`（在未显示的组件上 `grabKeyboardFocus`），全部出自 `desktop_editor`（3 条）和 `desktop_editor_effects`（23 条），12-01 的日志（`outputs/2026-12-01-tsan-flicker/`）里就有，与 Phase 6 无关；DI 试听用例组没有断言。

第一轮审查之前曾跑过一次矩阵（`outputs/2026-12-03-phase6/matrix/`，同样全绿），它早于两轮修正，只作参考。

## 七、审查与修正

`checker` 审查（含独立的探针程序）证实并已改正，都有测试（`audition_candidate_edits_failed_states_history_and_prepare`、`audition_candidate_survives_prepare_and_an_unapplied_switch`、`audition_loop_seams_are_seamless`、`audition_trim_ramps_and_is_limited`、`audition_measures_whole_passes_k_weighted`）：

1. 在候选音色上拧旋钮（或自动化、Scene、MIDI）不改变 `latest`，以前仍算候选：工程保存丢掉这次改动，Reset 也把它改回。现在按内容判断（键比较），改动后就是用户自己的 rig。
2. 宿主状态载入失败时，以前已先丢掉 original，候选就成了保存内容。现在只在载入成功后放开。
3. 每次切换和 Reset 都清空撤销历史和全部音色匹配采集。现在都保留（只丢掉候选 rig 里没有的模块的采集）。
4. 加载途中 prepare：以前停在 loading 不动，或显示新文件名却播旧 DI。现在重新加载正在加载的文件。
5. 读数会记到错的 rig 上：拧了旋钮后同一遍测量混了前后两种声音。现在控制修订号变化时重新测量，槽也按键失效。
   - 切换还在等待应用（素材准备中、没有音频）时 `saved()` 可能仍给出切换前的 rig，所以等待期间不比较键，直接算候选（advisor 复核时指出）。
6. 整段 Loop（工作台默认）回绕处是硬切（0.25 → 0）。现在提前一个淡化长度结束。
7. Match 开着时的条件不再成立（B 重新测得静音、换了 DI 或 Loop）仍套用补偿，且停止后补偿作用到实时输入。现在都会重新检查，补偿只在 DI 播放时生效。
8. 其他：加载线程的启停改由单独的锁管理，持会话锁时不 join；会通知宿主的读取移到会话锁之外；播放器采样率改为原子量；K 滤波器状态溢出后复位；切换到在别的预设上 Capture 的槽时解除绑定，Reset 恢复原绑定（这一条只读代码核对，没有测试）；失败加载移除旧 DI。

### 第二轮审查（修正之后）

`checker` 用探针程序证实并已改正，有测试 `audition_hold_ignores_readback_and_stays_let_go`：

1. 键里包含引擎运行中的回读（Modifier 改写的实际值、MIDI 绑定接管状态、来源连接标志），恢复会重置、音频线程会改写，所以带 Modifier 或收过映射 CC 的 rig 切换后立刻不算候选：保存写候选，Reset 不恢复，Match 无法测量。现在键里去掉这些回读。
2. 放开后改回原值又会重新持有（旁路关了再开、Scene 切走再切回），工程保存和 Reset 会退回到旧的 original。现在第一次放开即清掉 original。

另外按审查建议改了（只读代码核对，没有专门测试）：切换时按第一次切换前的绑定判断槽能否绑定预设（以前一旦解除就一直不绑）；Reset 恢复绑定后更新预设状态文字；Match 开着时切换立即套用新槽的补偿（以前要等下一次读数）。

## 八、与要求的差异（待本人决定是否接受）

1. Adopt 是普通参数编辑；BESSEL 的参数编辑本来不进撤销历史，所以 Adopt 不能在 BESSEL 里撤销（能否用宿主撤销待在 Logic 中确认）。
2. “逐字节不污染”除了上面说的三个引擎计数。
3. 槽是 Capture 时的快照：在候选上的改动不写回槽；改动后候选即成为用户的 rig。
4. 会话期间（未改动候选时）保存给出的是切换前的 rig，预设保存被拒绝。
5. 宿主自动化正在回放时测量会不断重新开始（rig 在变）。
6. 响度是 K 加权、无门限，不是完整的 LUFS 积分。
7. 只能加载文件，不能现场录 DI；校准一律显示 unknown。
8. 播放时实时输入一律静音，没有混合选项。
9. 离线渲染（例如 Logic 的导出）不包含 DI。
10. 384 kHz × 5 min 立体声的转换约占 0.9 GB 内存，没有另设上限。

## 九、未验证

原生窗口里的工作台布局与手感；Logic／Cubase 中实际播放、宿主延迟与导出；真实声卡下的独立版；用本人 DI 的听音与电平平衡（见打磨清单）。
