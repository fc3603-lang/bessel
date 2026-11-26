# 首批效果模块、通用参数与添加菜单

日期：2026-11-12。分支 `feature/generic-graph`，基于提交 `6acc721`（通用信号图）。

## 变更

**三个无外部素材的真实效果**（`include/bessel/modules/effects.hpp`，核心层，无 JUCE）。全部零算法延迟、单／双声道、带 64 帧无咔哒声的 `bypass`，状态在创建时一次分配。

| 类型 | 参数 | 行为 |
| --- | --- | --- |
| `dynamics.gate` Noise Gate | threshold −90…0 dB、attack 0.1…50 ms、hold 0…500 ms、release 5…1000 ms | 声道联动的峰值检测（10 ms 包络衰减）→ hold → 单极点 attack／release |
| `eq.three_band` 3-Band EQ | low／mid／high ±15 dB、mid_freq 200…5000 Hz | RBJ 低搁架 150 Hz、峰值中频 Q 0.8、高搁架 4 kHz 串联；参数按引擎给定的平滑帧数线性过渡 |
| `delay.digital` Digital Delay | time 1…2000 ms、feedback 0…0.95、mix 0…1 | `out = in + mix·delayed`，延迟线写入 `in + feedback·delayed`；运行中改 time 在新旧抽头间交叉淡化 1024 帧，不滑音高 |

以上数值是声音版本 1 的工程提案，不是逐项确认的产品规格。`effectParameters(typeId)` 是模块描述、预设校验、内置参数目录和编辑器共用的唯一定义。

**通用参数通道**。`requestEditorParameter(instanceId, parameterId, value)`：已 prepare 时投递既有的 manual 控制命令（修改基础值，在下一个音频块生效，不重建图、不占用 Host Slot）；未 prepare 时写入配置文档的基础值。有界控制队列忙时，每个目标只保留最新值，随后的读回自动补投。Utility Gain `g` 仍由 Host Slot 001 驱动，不走这条通道。

**插入任意模块类型**。`requestEditorGraphEdit` 的 `insert` 接受 `editorModuleTypes()` 中的任一类型，可指定要拆分的连接；实例 ID 取可读名（`gate`、`eq`、`delay`、`gain`，重复时加序号）。

**编辑器**。点击空格弹出添加菜单：若该格位于已画出的连线上则插入该连线，否则接在输出之前。选中模块后按其参数定义自动生成旋钮（带单位）、Bypass 开关和 Remove 按钮。

## 验证

本机 macOS 26.2 arm64，Apple Clang 17，锁定 JUCE 9.0.5／NAM 0.6.0；真实素材为本机获授权的 Deluxe Reverb NAM 与 Mesa IR。未打开声卡、DAW，未安装或覆盖插件。

| 检查 | 结果 |
| --- | --- |
| 核心 Debug／ASan＋UBSan／TSan（无 JUCE／NAM） | 各 28/28 CTest，新增 `core_effects` 6 例；无 sanitizer 报告 |
| 桌面 Debug＋NAM＋真实素材（`desktop-amp-debug`） | 43/43 CTest，新增 `desktop_editor_effects` 5 例 |
| 桌面 ASan＋UBSan＋NAM＋真实素材 | 43/43 CTest，无 sanitizer 报告 |
| 桌面 TSan＋NAM＋真实素材 | 43/43 CTest，无 sanitizer 报告 |
| 桌面 Debug 默认 NAM 关闭（`desktop-macos-debug`） | 39/39 CTest |

关键证据：

- `core_effects`（6 例）。Delay：单位脉冲只在 0／480／960／1440／1920 帧出现 1、0.25、0.125、0.0625、0.03125，其余为 0，另一声道全 0；运行中改 time 时已稳定的直流保持不变；越界值被拒绝而不是钳位。EQ 在 44.1／48／96 kHz 下：全平为恒等（误差 ≤2e-6）；峰值段在中心频率的稳态增益等于设定值（±0.02 dB）；搁架在转折频率为一半增益（±0.1 dB）、远端达到设定值；带外影响 <0.1 dB。这些按设计意图检验，不是把系数公式再算一遍。Gate：开启、保持、释放、彻底关闭、无抖动、声道联动、低于阈值的信号输出恒为 0。三个模块在处理、改参数、旁路、reset、超大块和原地缓冲下分配与释放计数均为 0。
- `desktop_editor_effects`（5 例）。未 prepare 时插入并设参数，prepare 后延迟抽头逐样本符合；已 prepare 时改参数不改变 generation；连续 300 次请求（远超队列容量 64）最后一个值生效；与宿主 Gain 互不干扰；结构编辑后参数保持；工程状态在新实例恢复同样的声音，恢复后未 prepare 再改一个参数不影响其余；预设库存取保持模块和参数；编辑器的添加、旋钮、旁路、移除控件到达同一请求，显示值来自处理器读回。

## 未验证与限制

- 没有听音评价，也没有用真实吉他 DI 测过；以上只证明算法按规格工作，不代表音色令人满意。Gate 阈值的默认值和 EQ 频点尤其需要实际演奏后再定。
- 没有在真实窗口用鼠标点过添加菜单（弹出菜单和文件选择器只在原生窗口出现），也没进 DAW；菜单背后的请求路径有组件级测试。
- 模块参数的宿主自动化在本文件写成时还没有，随后已加入，见 `2026-11-12-host-automation-results.md`。
- 每个音色的参数总数受既有控制上限 64 约束，超出时插入在后台被拒绝并显示错误。
- Delay 没有节拍同步；旁路时延迟线继续运行，没有"保留尾音／截断"选项。没有失真、混响、调制、压缩等其他类别。
- 连线仍是简单直角折线；Release 配置与原生 AU 探针本轮未运行，已安装的 AU 未更新。

## 第二批：过载、压缩、合唱、混响

同日追加，基于提交 `28c0883`。沿用同一个旁路基类、`effectParameters()` 定义和通用参数通道，编辑器和处理器没有为任何一种模块写特例。目录项新增 `caption` 字段：格子上的短标签，其小写形式用作新实例的 ID（`comp`、`drive`、`chorus`、`reverb`）。

| 类型 | 参数 | 行为 |
| --- | --- | --- |
| `dynamics.compressor` Compressor | threshold −60…0 dB、ratio 1…20、attack 0.1…100 ms、release 10…1000 ms、makeup 0…24 dB（2026-11-19 起按参数索引改为 −80…0、1…20、0.1…200、5…2000、−24…+24，见 `2026-11-19-parameter-migration-compressor-results.md`） | 声道联动前馈压缩，硬拐点；增益衰减在 dB 域由瞬时峰值计算，先经 release 保持再经 attack 平滑 |
| `drive.overdrive` Overdrive | drive 0…36 dB、tone 500…12000 Hz、level −30…+6 dB | 120 Hz 一阶低切 → drive → 4 倍过采样下的 tanh → tone 一阶低通 → level；升降采样用 8 阶 Butterworth 低通（最小相位，不报告延迟） |
| `modulation.chorus` Chorus | rate 0.05…10 Hz、depth 0…5 ms、mix 0…1 | 每声道一个围绕 7 ms 摆动的调制延迟抽头，Catmull-Rom 插值，右声道 LFO 超前四分之一周期；`out = (1−mix)·in + mix·delayed` |
| `reverb.room` Room Reverb | decay 0.2…10 s、damping 1000…16000 Hz、predelay 0…200 ms、mix 0…1 | 预延迟 → 每声道两级全通 → 8 线反馈延迟网络（Householder 矩阵）；每条线的损耗按 60 dB 衰减时间精确设定，线内一阶低通让高频衰减更快；`out = in + mix·wet` |

这些数值同样是声音版本 1 的工程提案。

### 验证

环境与素材同上；未打开声卡、DAW，未安装或覆盖插件。

| 检查 | 结果 |
| --- | --- |
| 核心 Debug／ASan＋UBSan／TSan | 各 28/28 CTest，`core_effects` 共 10 例；无 sanitizer 报告 |
| 桌面 Debug／ASan＋UBSan／TSan＋NAM＋真实素材 | 各 43/43 CTest，`desktop_editor_effects` 共 6 例；无 sanitizer 报告 |
| 桌面 Debug 默认 NAM 关闭 | 39/39 CTest |

`core_effects` 新增 4 例，全部按设计意图检验：

- **Overdrive**（44.1／48／96 kHz）：小信号增益等于 drive＋level（±0.25 dB）；大信号峰值被 level 限定；二次谐波低于基波 80 dB、无直流（对称削波只产生奇次谐波）；5 kHz 重度过载时，折叠到 3 kHz 的 9 次谐波低于基波 60 dB（不过采样时约为 −25 dB）；30 Hz 被低切按一阶斜率衰减。
- **Compressor**：稳态电平落在 `threshold + (输入 − threshold)／ratio`（±0.01 dB）；5 ms attack 后衰减量达到 63 %，100 ms release 后剩约 37 %；恢复后回到精确的单位增益；阈值以下和 ratio 1 时逐位不变；响的声道决定两个声道的衰减量。
- **Chorus**：depth 0、mix 1 时输出恰为延迟 336 帧的输入（逐位）；mix 0 逐位不变；1 kHz 经 2 Hz／2 ms 调制后，瞬时频率在 1000 ± 25.13 Hz 之间摆动（±1 Hz，即延迟的导数），整数个 LFO 周期内平均音高不变；左右声道不同。
- **Reverb**：decay 设为 1 s 和 3 s 时，相隔半个衰减时间的两段湿信号电平相差 30 dB（±2.5 dB）；damping 低时高频成分随时间减少；predelay 50 ms 之前湿信号恒为 0；mix 0 时逐位不变；最长衰减下输入 10 s 噪声输出有界。
- 原有的无分配检查按目录遍历，自动覆盖四个新模块。

`desktop_editor_effects` 新增 1 例：七种效果依次插入同一条链，ID 按 caption 命名；参数设为中性时脉冲原样通过；运行中改参数后保存工程，在新实例恢复并重新 prepare，40 个块的输出与原实例逐样本相同。

### 未验证与限制

- 同样没有听音评价。过载的音色（削波曲线、低切和 tone 的频点）、混响的密度和金属感、合唱的宽度都只能靠实际演奏判断，现有测试不回答这些问题。
- 过载的升降采样滤波器是最小相位 IIR，在 16 kHz 以上有少量衰减和相位偏移；并联路径中与干声混合时可能产生梳状效应，尚未评估。
- 混响的 predelay 和 decay 运行中改变时直接切换，可能有轻微咔哒声；Chorus 只有单抽头。
- 七个效果全开共 33 个参数，加上 Amp／Cab 后仍在上限 64 以内，但同类模块多开会触顶。
- 本批没有新增真实窗口、DAW、Release 或 AU 探针验证。
