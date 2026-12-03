# Phase 5：可视 EQ 曲线与每路 Global EQ（2026-12-03）

基线 `926e791`（`feature/generic-graph`）。状态：已实现，单元、桌面和 8 配置矩阵验证见下；没有在原生窗口、DAW 或真实声卡里验收，也没有听音。

**未达成的要求（待本人决定）**：Global EQ 要求“无咔嗒”，但频段改成高通／低通或改斜率时会清滤波器状态、出现咔嗒（实测相邻样本最大跳变为正弦本身的 12 倍和 7.6 倍，见第四节）。频段开关和 Peak↔搁架切换没有咔嗒。这是参数化 EQ 原有的行为（模块里同样），修正要在参数化 EQ 里给离散切换加交叉淡化，会改变模块在切换瞬间的声音，所以没有在本阶段改。

## 一、范围

- `EqCurveView`（`adapters/juce/EqCurveView.*`）：五段 EQ 的曲线画布，参数化 EQ 模块的卡片和 Global EQ 共用。
- 参数化 EQ（`eq.parametric`）选中时，卡片左边是曲线，右边是所选频段的六个旋钮（Freq、Gain、Q、Type、Slope、On，按 Band 1–5 分页）。
- Global EQ：独立版每个输出对（OUT1–OUT4）各五段，取代原来的三段监听 EQ。设置只放在 `Global Setup.json`。
- 两个入口：Tools → `Global EQ (this machine)...` 打开整窗面板（OUT 1–4 标签、EQ on、Reset、Close）；OUT 标记检查器的 `Preset Output`／`Global EQ (this machine)` 两个标签。
- 处理器可以同时开着多个宿主手势；被自动化的对数参数在编辑器里的读回显示改正（见第六节）。
- 预设 schema 不变（仍为 10）：参数化 EQ 的参数、范围和存储都没变；Global EQ 不进预设。

## 二、曲线与声音是同一套公式

- 滤波器设计提成一个函数 `designPeqBand`（`src/modules/effects/effects.cpp`），DSP 和曲线函数 `peqBandResponseDb`／`peqResponseDb`（`include/bessel/modules/effects.hpp`）都调用它：RBJ 双二阶，Peak／Low Shelf／High Shelf／High Pass／Low Pass；12 dB/oct 一节（Q 0.7071），24 dB/oct 两节 Butterworth（0.5412／1.3066）；频率限在采样率的 0.45 倍；范围与模块参数相同。
- 曲线函数对 |H|² 直接求值，不是近似。
- 重构前后参数化 EQ 的渲染逐样本相同：44.1／48／96 kHz × 12／24 dB 六组校验和，改动前后相同（`outputs/2026-12-03-phase5/peq-baseline-before.txt`／`-after.txt`；临时打印测试已删除）。

## 三、单元测试（`effects` 组新增 3 项，`tests/unit/peq_response_test.cpp`）

- `peq_curve_is_the_measured_response`：五种类型 × 12／24 dB 逐段，以及五段串联同时开，在 48／44.1 kHz 下用正弦稳态测实际渲染的增益（声音高于 −60 dB 处），与曲线函数比较。最大差 0.0000 dB（要求 < 0.05 dB）。关闭的频段和 0 dB 的 Peak 响应为 0。
- `peq_bands_do_what_they_are_designed_to`：按设计意图检查，不复算公式：Peak 在中心频率处等于设定增益；搁架远端等于设定增益、转折处为一半、另一端不变；高低通转折处 −3.01 dB；高通 12／24 dB 每倍频程 12.04／24.08 dB，低通 12.09／24.18 dB（100 Hz 转折，800 对 1600 Hz 处测，远离奈奎斯特）。
- `peq_tap_writes_its_output_and_changes_nothing`：接了频谱 tap 的模块输出与不接时逐样本相同，tap 里是模块输出。

## 四、Global EQ

### 存储（`GlobalSetup`）

- `outputEq`：4 个输出对 × 5 段（On、Type 0–4、Slope 0／1、Freq 20–20000 Hz、Gain ±12 dB、Q 0.2–16）＋每路 On。读入时逐项限幅。
- 旧文件只有 `monitorEq`（三段）时：读成 OUT1 的 1–3 段（Q 低于 0.2 的抬到 0.2），4–5 段关闭，OUT2–4 关闭。两者都有时用 `outputEq`。写出只写 `outputEq`。
- 不进预设、DAW State 或撤销历史。

### 处理（`StandaloneBridge`）

- 四个内置 `eq.parametric` 处理器（与模块同一套滤波和平滑，参数改动滑行 30 ms）。`prepare` 时立即套用当前设置并清状态。
- 音频回调只 try_lock 取新设置，取不到下一块再取；按路由逐路处理（单声道路用静音的第二声道缓冲），在求和与电平表之前；遇到非有限样本复位并把该路置零；不分配。
- 输出写入每路的 `SignalTap`，面板在消息线程上读来画频谱。
- 插件不处理 Global EQ，也没有频谱；面板照样可看可改（改的是本机文件），说明写 “Standalone only”。

### 写文件

- 面板拖动中只把新值推给音频（`onLive`，只送正在编辑的那一路），手势结束才写文件；写时先重读文件，只换正在编辑的那一路，其余保持文件里的样子。写失败时说明改成 “Could not save Global Setup…”，下次改动再试。
- 独立版持有正在播放的四路（`liveEq_`）：面板送来的一路替换其中一路；文件被别处改了时按文件更新，但编辑器里正在拖动的那一路保留拖动中的值。
- 曲线与频谱按设备实际采样率画（桥接器 `preparedRate()`，即设备真正打开的采样率；独立版每次刷新时传给编辑器；没有设备时 48 kHz）。
- 独立版自己的 Global Setup 保存（输入校准等）也先重读文件，只写自己的字段，不覆盖 Global EQ。
- 面板每 0.25 s 看一次文件时间，变了就重读（有手势开着时不读）。

### 测试

- `global_setup_file_round_trips_clamps_and_keeps_a_bad_file`（更新）：`outputEq` 往返、越界限幅、旧 `monitorEq` 映射、两者都在时 `outputEq` 优先。
- `standalone_input_trim_and_global_eq`（更新）：关闭时逐位直通；+12 dB Peak；要求 +40 dB 时限在 +12 dB；回调无分配。
- `standalone_global_eq_is_per_output_pair`：路由到 OUT1 和 OUT3，只给 OUT3 开低搁架，OUT1 不变，`readOutput` 读到 OUT3 的输出。
- `standalone_global_eq_changes_glide_and_silence_settles`：开、改、关时相邻样本最大跳变 0.0058／0.0229／0.0234／0.0058（同一输入不处理时的跳变量级），提升后静音不出非规格化数。频段切换（220 Hz 正弦，+6 dB 频段；稳态跳变 0.0058，提升后 0.0115）：开启 0.0095、Peak→低搁架 0.0115（测试断言不超过稳态）；→高通 0.1380、12→24 dB 0.0876（咔嗒，只记录，见开头）。
- `standalone_global_eq_is_per_output_pair` 另查 `preparedRate()`（未准备为 0，准备后为设备采样率）。

## 五、编辑器

- 曲线：对数频率 20 Hz–20 kHz（50／100／200／500／1k／2k／5k／10k 竖线），增益 ±18 dB（Global EQ 的点限 ±12）；各段虚线、总响应实线；所选频段的点加圈。频谱约 15 Hz 刷新，4096 点平均，只在画布和所有父组件可见、窗口未最小化时运行。
- 指针：拖点同时改频率和增益（各一对宿主手势，一次拖动只开一次）；Option 拖动或滚轮改 Q（只对 Peak）；双击空白处打开离点击频率最近（按倍频程）的关着的频段，全开时把最近的频段移过去；右键点出平铺菜单（五种类型、12／24 dB、On、Reset）。拖动方式在按下时决定。
- 所有编辑经 `requestEditorParameter`；旋钮与曲线互相跟随。目标改变、行重建、窗口关闭前先结束拖动和手势；编辑器析构时关闭所有仍开着的手势。
- 测试：
  - `editor_parametric_eq_curve_edits_by_pointer`：拖动（频率、增益各一对手势，开始与结束数相等）、旋钮移动点、滚轮 Q、Option 拖动只改 Q、双击开启最近的关着频段（2、4 都关时选 4，2 不动）／全开时移动最近的、右键菜单平铺且各项生效、旋钮拖动中 Performance 滑杆的拖动结束不关旋钮的手势、旋钮拖动中换选别的模块后松手仍关上开始时的手势（两项都用变异检验确认能抓到旧行为）、曲线等于模块响应、图编辑的撤销／重做后频段不变、Night／Day 主题、600×600 窗口里控件可达、拖动中选别的模块或关窗口时两对手势都收尾并停止频谱、有音频时 tap 有数据。
  - `editor_output_inspector_tabs_and_global_eq`：OUT1 检查器的两个标签；Global EQ 卡片 7 个控件可达（Peak 时 Slope 不可用）；开启和拖动立即推给音频、松手才写文件；换预设后 Global EQ 不变、声音与预设状态不含它；OUT 标签切换；Tools 面板 OUT 1–4 切换；插件模式下说明含 “Standalone only”。
  - 原有的参数化 EQ 布局断言改为 Band 1–5 标签和曲线。
- 离屏图（不是原生窗口验收）：`outputs/2026-12-03-phase5/snapshots/29-peq-curve.png`、`30-output-global-eq-card.png`、`31-global-eq-panel.png`。卡片宽度有限，卡片里的说明改用短句。

## 六、顺带修复

- **多个宿主手势**：以前处理器只记一个手势槽，曲线拖动同时改频率和增益时第二个会被丢。现在按（实例、参数、槽）记录，可同时开多个；重复的开始忽略，结束按匹配关闭，空 ID 的结束关闭全部。
- **对数参数的读回显示**：被自动化的对数参数（例如 `b2_freq`），编辑器显示的值以前按线性从宿主值换算（1000 Hz 显示成 11335 Hz）。现在按对数映射。只影响显示，引擎一直按对数应用。

## 七、审查与修正

`checker` 审查后改正（1、2、3、5 有测试；4、6 只做了读代码核对，没有专门测试）：

1. Global EQ 的曲线一直按 48 kHz 画，设备在 44.1／96 kHz 时曲线和频谱横轴与声音不符。改为按设备采样率画（`setOutputSampleRate`）；测试设 96 kHz 并检查两处曲线都用它。
2. Global EQ 面板和卡片里的频谱从不启动：JUCE 只通知自己可见性改变的组件，曲线在面板隐藏时加入、打开面板时收不到通知；窗口最小化后恢复也不再启动。改为：曲线本身可见且在窗口里时计时器一直走，父组件或窗口把它挡住时降到 4 Hz、不读数据，重新显示时回到 15 Hz 读取。测试检查面板和卡片打开时在读、关闭后不读。
3. 旋钮拖动的手势结束用的是松手时的目标和参数；拖动中目标变了（换程序、Scene、撤销）结束就对不上，宿主手势一直开着（多手势之后才出现的问题）。改为记住开始时的目标和参数。同理 Performance 页滑杆的结束原来用“关闭全部”，会把编辑器自己开着的手势一起关掉，改为只关自己的（`LivePanel.*`）。
4. 面板推给音频的是四路全部，别的路可能是旧值。改为只送正在编辑的一路，独立版合并（见第四节）。
5. Option 拖动对搁架和高低通也改 Q（听不出，但会存值、开宿主手势）。改为只对 Peak 起作用；测试检查搁架上 Option 拖动不改任何值。
6. 写文件失败时面板原来当作已保存、不提示。改为提示并保留未保存状态。

之后自查补改：双击原来打开“第一个”关着的频段，本人规格写的是“最近一个未启用频段”，改为最近的（有测试）；曲线采样率原来取设备会话里请求的采样率，改为桥接器实际准备的采样率（有测试）。

## 八、逐样本不变

- 参数化 EQ：见第二节，六组校验和相同。
- 458 个型号渲染（`outputs/2026-12-02-phase3a/hash_models.py`）：改动前的 `bessel_render`（`outputs/2026-12-03-phase5/bessel_render.before`）与现在的逐个哈希相同，无失败（`outputs/2026-12-03-phase5/hash-before|hash-after`）。
- 冻结的测试素材没有重新生成。

## 九、验证矩阵

基于提交 926e791 加本阶段未提交改动（第二轮审查修复全部完成之后；代码差异与新文件内容的 SHA-256 前 16 位 `6c49279e995c465b`，计算时排除 `docs/` 与 `tests/host/`，矩阵跑完后重算一致），`outputs/2026-12-03-phase5/matrix2.sh` 依次配置、构建、测试：

| 配置 | 构建 | 测试 |
| --- | --- | --- |
| core-debug | 0 | 35/35 通过 |
| core-asan | 0 | 35/35 通过 |
| core-tsan | 0 | 35/35 通过 |
| desktop-macos-debug | 0 | 48/48 通过 |
| desktop-amp-debug | 0 | 52/52 通过 |
| desktop-amp-asan | 0 | 52/52 通过 |
| desktop-amp-tsan | 0 | 52/52 通过 |
| desktop-amp-release | 0 | 49/49 通过 |

测试数与 Phase 4 相同（新测试加在已有的组里）。四个 sanitizer 配置的 `Testing/Temporary/LastTest.log` 都是本次运行写的，AddressSanitizer／ThreadSanitizer／UBSan／LeakSanitizer 报告均为 0。没有跳过或未运行的测试（用户素材验收默认关闭，与以前相同）。日志在 `outputs/2026-12-03-phase5/matrix2/`。第一轮审查修复后曾跑过一次完整矩阵（`62fd1c75902e8121`，日志在 `outputs/2026-12-03-phase5/matrix/`），结果相同；之后的第二轮修复以本表为准。

## 十、已知限制与未验证

- 没有在原生窗口、Logic、Cubase 或真实声卡里验收；没有听音。离屏图和组件测试不是原生窗口验收。
- 频段改成高通／低通或改斜率会咔嗒（见开头，待决定）；开关和 Peak↔搁架切换实测无咔嗒；数值改动（频率、增益、Q）平滑。
- 独立版合并正在播放的四路（审查第 4 项）和写文件失败提示（第 6 项）没有自动测试。
- 曲线背景频谱取自模块旁通淡变之前的输出：旁通时显示的是模块本来的输出。
- 参数编辑不是撤销步骤（与旋钮相同）；撤销／重做图编辑不改动频段。
- 插件里 Global EQ 没有频谱，也不处理。
- 旧 `monitorEq` 里 Q 低于 0.2 的会被抬到 0.2。
- **向前兼容**：Phase 5 之前的构建（包括 12-03 安装的预览版 AU／独立版）写 Global Setup 时会整个重写文件，只写 `monitorEq`，丢掉 `outputEq`。新旧版本混用时 Global EQ 设置可能被旧版清掉；装上新版后就不会。
- 审查未覆盖：快照场景代码、tap 版参数化 EQ 在引擎里的旁通与注册包装（由单元测试 `peq_tap_writes_its_output_and_changes_nothing` 和全部现有渲染测试间接覆盖）。
