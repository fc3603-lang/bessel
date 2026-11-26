# M4 AU 布局恢复与 Logic 单声道／自动化

> 后续 host06 已完成实际辅助输入首次与保存重开，两次全样本 maxAbsError=0。最新现场与仍待验的非零补偿见 [Logic 真实侧链续验](2026-11-09-m4-logic-aux-results.md)。本页 aux pending／当前现场段落保留为 host05 结束时记录。

2026-11-09，Asia/Shanghai。此记录接续 [此前 Logic 实测](2026-11-09-m4-logic-results.md)，以本文件的安装身份为当前身份。**M4 整阶段仍未放行。**

## 修复与可观察结果

原生 AU 准备预设时发现：在 Initialize 前协商为单声道、再导入明确单声道 ClassInfo，API 返回成功，但 BESSEL 保留默认 Rig。JUCE 此时尚未将 AU 已协商的声道同步到 processor，导致正确的显式布局预检在过时的双声道布局上拒绝恢复。

`cmake/BesselAuCompatibility.cmake` 只在生成的 AU 包装源中、未初始化时的状态恢复前调用现有 `syncProcessorWithAudioUnit()`；保留已有模式切换 ResetRenderTime。锁定 JUCE 原始 5194 文件树未改。生产核心和 `BesselProcessor.cpp` 未改，后者 SHA256 仍为 `30b2535cf13679e0934c6e09b5139ccb0486928ad67aef8be01fa7389bc3b6ab`。

`tests/desktop/au_format_probe.cpp` 新回归真实执行：单声道 48 kHz 保存已应用 half，新的单声道 96 kHz 实例在 Initialize 前恢复，第一块每样本应为 .125。旧包失败、修复后通过。另有向已初始化双声道实例导入单声道状态后音频保留检查；同增益条件不足以独立证明 Rig 身份拒绝，审查中的这一小项未冒充已覆盖。

证据根目录：`outputs/validation/m4-2026-11-09/host-breadth-05/`。实际 RED／GREEN 在相邻 `logic-fixes/host-breadth-05-mono-restore-{red,green}.{json,log}`。首次 CMake 配置失败来自 MATCHALL 的终止分号被当作列表分隔符，日志保留；修正唯一锚点计数，不算音频行为 RED。

| 验证 | 实际结果 |
| --- | --- |
| `full-matrix/verification.json` | Debug、Release、ASan＋UBSan、TSan，各 26/26，退出 0，sourceDrift=[] |
| `au-format-matrix.json` | 四配置原生 AU 全部退出 0，含模式、恢复首块及新增 mono 回归 |
| 原生四种自定义预设，Initialize 前恢复 | mono、zero、aux、128-frame latency，Rig 读回及声音均通过；aux 实际拉取输入，latency 属性为 128/96000 秒 |
| 独立审查 `.superpowers/m4/au-layout-05-review.md` | 无 Critical／Important；上述同增益负例覆盖小项保留 |

上述原生检查不替代 Logic、Cubase 或物理设备验收。

## 当前安装身份

先正常保存退出 Logic，旧安装的所有文件匹配 sandbox-safe-03 回执后，原子交换自有开发 AU，保留回滚副本与 `previous-installed-AU.zip`。新包全文件读回、严格签名和严格 auval 均退出 0。回执：`host-breadth-05/update-installation-receipt.json`。

- 目标：`~/Library/Audio/Plug-Ins/Components/BESSEL Development.component`，0.1.0，aufx／Bssl／Hnkl。
- 可执行文件 SHA256：`efa2b10ea1b35094a4e5ed83ffcbaa8bb26f3ced7e4f257e1773b9d535031240`。
- 代码 UUID：`7EDC1F21-7529-36F7-976A-B64559256E53`。这是包身份，尚未以新的 Logic AU 服务采样独立确认加载 UUID。
- 回滚：`/var/folders/5n/pyt44xr55q33mrpqygcscc7c0000gn/T/bessel-au-rollback-33v9szrz/BESSEL Development.component`。

旧更新脚本的 before 条件现已过时，不可直接重跑或绕过守卫。

## 实际 Logic 单声道

Logic Pro 11.2／6306、macOS 26.2 arm64。自有 `BESSEL-Logic-Mono-96k.logicx`，明确工程 96 kHz 后导入原始 96 kHz、32-bit float、单声道 .25 输入。工程 pan law 为 0 dB，No Input，录音／监听关闭，插入真正 Mono BESSEL，Audio 1→Stereo Out，0 dB，无其他效果。所有新 WAV 在 `logic-session-01/`，一秒 96000 帧双声道，离线、32-bit float、无抖动、归一化关闭、不加尾音。

| 文件 | 独立预期与实际 |
| --- | --- |
| `logic-mono-unity-96k.wav` | 左右均 .25，PASS，maxAbsError=0 |
| `logic-mono-double-first-96k.wav` | 首槽精确 .5625，即 gain 2；左右均 .5，PASS=0 |
| `logic-mono-double-reopened-96k.wav` | 保存、经自有 48 kHz 工程切换、重开且不开编辑器，左右均 .5，PASS=0 |

通用面板约四位显示会量化部分数值。AX setValue 未可靠设置目标；实际双击数字选中文本、输入 .5625 并 Return，读回 .5625，最终声音证明精确结果。未用界面显示代替声音。

## 实际 Logic 自动化读取

自有 `BESSEL-Logic-Automation-96k.logicx` 与 `BESSEL-Logic-Automation-Zero-96k.logicx`，由上述 mono 工程另存。选中 BESSEL／Host Slot 001，通过混音菜单为可见参数在 bar 1 创建一个自动化点，实际观察绿色曲线和值；通道检查器的 Automation 开关启停 Read。没有进入 Touch／Latch／Write，没有 transport 播放。

| 文件 | 独立预期与实际 |
| --- | --- |
| `logic-automation-disabled-zero-96k.wav` | Read 关闭、手工基值 gain 0，全部零，PASS=0 |
| `logic-automation-read-double-96k.wav` | Read 开启、起点 gain 2 覆盖基值 0；按既有 64-frame 平滑，frame n 为 min(n+1,64)/128，之后 .5，PASS=0 |
| `logic-automation-disabled-double-96k.wav` | Read 关闭、手工基值 gain 2，全部 .5，PASS=0 |
| `logic-automation-read-zero-96k.wav` | Read 开启、起点 gain 0 覆盖基值 2；frame n 为 .5-min(n+1,64)/128，之后零，PASS=0 |
| `logic-automation-zero-reopened-96k.wav` | 保存／关闭重开，不开编辑器，Read 开启、起点 .5，输出全零，PASS=0 |

首次把新自动化事件误按“保存状态已稳定”的恒定 .5 参考比较，失败 maxAbsError=.4921875 原样保留。既有 Gain 规格已规定新事件 64-frame 平滑；核对规格后用独立 Python struct／固定公式生成渐变参考，全文件精确吻合。未改 DSP、容差或跳过帧。仅证明这些起点读取与平滑，不声明任意时间点、一般 sample-accurate 自动化或实时回放。

10 个独立输入／参考的每样本与哈希在 `fixture-manifest.json`；最初 8 个清单另存。8 个实际 WAV 身份在 `actual-wave-identity.json`。所有真实比较阈值始终 1e-6，预期退出 0；`commands.jsonl`／`results.json` 保留最初错误参考和配置失败，因此总汇 `allExpected=false` 并非被抹成全绿。

## 当前辅助输入与待验

自有 `BESSEL-Logic-Aux-96k.logicx` 已准备两条立体声轨，Audio 2 无输出、No Input、录音／监听关闭。独立 aux 源为 (.0625,-.125)，预设计算 `2 * main - aux`，main=(.25,.25)，预先固定期望 (.4375,.625)。Logic 复制的 aux 文件增加 LGWV 元数据，需按 data 样本核实，不能只因整文件哈希不同判音频损坏。

辅助轨当前片段名仍与 main 相同，实际侧链菜单选项工具尚未能读到；已请求用户仅选择 Audio 2。**尚无实际 aux 导出通过证据，当前工程是准备现场。** 不把磁盘存在正确 aux 文件等同于时间线使用正确文件。

128-frame latency 的原生预设与属性已通过，但当前 live 改延迟按策略拒绝，实际 Logic 的加载时机与双轨补偿仍未验证。48 kHz 连续导出失败及系统 AU 对照维持旧结论。Cubase 环境、物理开流／监听／实时 bounce／热插拔仍未验；真正 Amp／Cab、正式编辑器未实现。

本轮未改设备选择、系统音量、I/O buffer 偏好，未启动 transport 播放、录音或输入监听。工程采样率切换和启动 Logic 可能初始化现有默认设备，不声称硬件时钟不变。当前 Logic 仍开着上述自有 aux 准备工程，不宣称已退出或个人默认工程路径仍不存在。用户随后要求同步当前内容到 GitHub；范围与恢复入口见 [同步说明](../handoff/2026-11-09/GITHUB-SYNC.md)，旧备份提交仍不代表当前内容。
