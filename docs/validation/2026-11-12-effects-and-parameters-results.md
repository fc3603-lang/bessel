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
- 模块参数目前不能被宿主自动化（只有 Gain 占用 Host Slot 001）；把参数映射到 Host Slot 的界面入口还没有。
- 每个音色的参数总数受既有控制上限 64 约束，超出时插入在后台被拒绝并显示错误。
- Delay 没有节拍同步；旁路时延迟线继续运行，没有"保留尾音／截断"选项。没有失真、混响、调制、压缩等其他类别。
- 连线仍是简单直角折线；Release 配置与原生 AU 探针本轮未运行，已安装的 AU 未更新。
