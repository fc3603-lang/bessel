# M4 Logic 实测续记

> 以下为 sandbox-safe-03 批次的历史现场及结果；其中“当前安装／已退出／待验 mono 与自动化”均指该批结束时。后续 host-breadth-05 已修复 Initialize 前 mono 恢复、更新 AU，并取得实际 mono／自动化证据。最新身份、当前现场与边界见 [AU 布局与 Logic 续验](2026-11-09-m4-au-layout-results.md)。本页原失败与对照保持有效，不被后续通过覆盖。

2026-11-09 本轮更新。**M4 整阶段未放行。** 已完成当前 AU 的可回滚更新及严格 auval；真实 Logic 的工程恢复、48／96 kHz 左右脉冲、96 kHz 常量连续导出及双实例独立状态已有逐样本通过证据。48 kHz 连续导出仍失败，系统 Apple AU 也能复现同类现象；保留为宿主兼容阻断，不以其他通过覆盖。

## 环境、范围与安装身份

Logic Pro 11.2／build 6306，macOS 26.2 arm64。用户已授权 AU 安装、auval，随后“继续”覆盖已具体描述的隔离 Logic 工程、离线导出、保存重开及自有 AU 可回滚维护。未启动 transport 播放、录音、输入监听；未改系统音量、设备选择或 I/O 缓冲偏好。初始 CoreAudio 启用、Onyx Producer 2-2／512 帧；本轮按测试切换了工程采样率 48／96 kHz，启动／加载工程可能初始化已有设备。这不是物理实时验收。

当前安装 `/Users/fc/Library/Audio/Plug-Ins/Components/BESSEL Development.component`，0.1.0。回执 `outputs/validation/m4-2026-11-09/logic-fixes/sandbox-safe-03/update-installation-receipt.json`：先保存退出 Logic，核对旧包全部文件与 cache-fix-02 回执一致，原子交换并保存回滚副本／ZIP，新包全部文件、严格签名读回一致，严格 auval 退出 0。当前可执行文件 SHA256：

`27bfc285dadd33a0ebaca34972780e2294f311fb31b48dc8effe5490484d1bd4`

当前包装声明 sandboxSafe=true；系统登记却仍返回 componentFlags=0。Logic 启动更新及仅针对 BESSEL 的重扫后读回未变，原始非零结果保留。实际 AU 服务采样确认代码 UUID `970A9B1A-AF12-3C8A-9868-E150E0587859`；它与前一元数据版本 UUID 相同，不能单独证明元数据重新登记。包身份另以全文件签名／哈希回执核对。**没有证明此声明让 Logic 改为进程内加载。** 没有清除全局缓存、重启系统服务、更改安全保护或升级宿主。

## 真实工程与音频结果

根目录 `outputs/validation/m4-2026-11-09/`；所有工程与 WAV 在 `logic-session-01/`，输入／独立参考在 `host-ready/`。WAVE、32 位浮点、交错、无抖动、归一化关闭、无尾音追加，120 BPM，范围 1 1 1 1→1 3 1 1，即一秒。全样本最大绝对误差阈值预先固定为 **1e-6**，未跳过首块、放宽容差或用宿主暖机掩盖结果。

| 文件／检查 | 实际结果 |
| --- | --- |
| `logic-unity-48k.wav` | 原安装 unity，PASS，maxAbsError=0 |
| 原始 half、文字输入、诊断及 cache-fix-02 的重复导出 | 历史 FAIL 保留；包含首 1024 静音、渐入及控件量化，见命令／日志 |
| `logic-sandbox-safe-first-48k.wav` | 当前包 half，PASS，maxAbsError=0 |
| `logic-sandbox-safe-repeat-48k.wav` | 同工程重复，FAIL，首 1024 帧零，随后精确 .125，maxAbsError=.125 |
| `logic-sandbox-safe-reopened-48k.wav` | 保存、关闭重开，不开插件窗口，PASS，maxAbsError=0 |
| `logic-apple-au-first-48k.wav`／`logic-apple-au-repeat-48k.wav` | 系统 AUSampleDelay 立体声、零延迟，首次 PASS=0；重复 FAIL，首 1024 帧零、随后 .25，maxAbsError=.25 |
| `logic-no-plugin-control-48k.wav`／`logic-no-plugin-repeat-control-48k.wav` | 无插件副本，连续两次 PASS=0 |
| `logic-impulse-half-48k.wav` | 素材替换后首导 FAIL，脉冲缺失；保留，不当作已验证声道 |
| `logic-impulse-half-reopened-48k.wav` | 脉冲工程保存重开、不开编辑器，PASS=0，左右位置、极性及幅度逐样本吻合 |
| `logic-half-96k.wav` | 先导入素材再切工程率的准备尝试，FAIL；只有前 48000 帧非零且有边缘变化，保留 |
| `logic-half-native-import-reopened-96k.wav` | 先明确工程 96 kHz，再导入原始 96 kHz 输入并保存重开，PASS=0 |
| `logic-half-native-repeat-96k.wav` | 上述工程连续导出，PASS=0；仅证明此工程的这两次，不清除 48 kHz 阻断 |
| `logic-impulse-half-reopened-96k.wav` | 96 kHz 工程内导入原始脉冲，经 48→96 工程切换及重开，不开编辑器，PASS=0 |

两声道脉冲的独立输入为左 frame0=.5、右 frame1=-.25，其余为零，half 参考相应为 .25、-.125。原 12 个输入／参考字节哈希在导入后仍全部匹配。96 kHz 的早期准备问题不以修改 DSP 或参考解决；改为先确认工程率再导入并复查结果，具体内部转换链未审计。

原工程后来观察到“总和 1”堆栈／Bus 1。原文件保留，Clean 副本展平并明确 Audio 1→Stereo Out、0 dB；该直接路由仍复现 48 kHz 重复失败，所以不把堆栈认作唯一根因。Save As 曾把 bounce 结束重置为 129 小节，错误 4:16 WAV 被比较工具按原容量上限拒绝，保留为范围错误。后续逐次核对一秒范围。

## 双实例独立参数与恢复

`BESSEL-Logic-Dual-96k.logicx` 的两个串联实例均启用。新插入实例实际位于顶部；通过预设名和首槽读回确认，不能依界面位置猜旧／新实例。通用控件显示会约四位量化，精确音频状态经已校验的原生 AU 预设加载；UI 的近似值不替代实际样本。

| 顺序／文件 | 预期／实际 |
| --- | --- |
| A：顶部新实例 unity，底部原实例 half；`logic-dual-A-half-unity-96k.wav` | .25×1×.5=.125，PASS=0 |
| 最初 B 误选底部、再次加载本已有的 half；`logic-dual-B-half-half-96k.wav` | 对 quarter 参考 FAIL，实际仍 .125；是已定位的测试目标错误，文件和失败保留 |
| B：顶部改 half、底部仍 half；`logic-dual-B-top-half-bottom-half-96k.wav` | .25×.5×.5=.0625，PASS=0 |
| C：只把底部改 unity、顶部保持 half；`logic-dual-C-top-half-bottom-unity-96k.wav` | .25×.5×1=.125，PASS=0，未互相覆盖 |
| C 保存、关闭，经过 48 kHz 工程再重开；`logic-dual-C-reopened-96k.wav` | 不开插件窗口，PASS=0，两个不同状态恢复正确 |

quarter 参考由独立 Python IEEE float32 RIFF 编码生成，非实际输出或 DSP 派生，SHA／预期见 `host-ready/dual-instance-reference-manifest.json`；实际顺序及失败定位见 `logic-fixes/remote-host-04/dual-instance-observations.json`。

## 远程边界的独立对照

`logic-fixes/remote-host-04/apple-only-reset-repro.mm` 只使用 Apple 框架和系统 SampleDelay，不链接或实例化 BESSEL／JUCE，不开设备。每例读取实际 LoadedOutOfProcess；48 kHz／128 帧／立体声 Float32、零 delay，先在 sampleTime=0 渲染零，调用 Reset 或完整 Uninitialize/Initialize，再同位置渲染新输入 .25。幅度及输入拉取计数为原子，检查所有样本。

| 实际模式／生命周期 | 结果 |
| --- | --- |
| 进程内 Reset | PASS，输出 .25，输入拉取 1→2 |
| 独立进程 Reset | FAIL，输出旧 0，输入拉取仍 1 |
| 独立进程完整反初始化／初始化 | PASS，输出 .25，输入拉取 1→2 |
| 独立进程 Reset，加不同且有效的 hostTime | 仍 FAIL，输入拉取仍 1 |

前一通用控制尝试在 SampleDelay 设置 OfflineRender 返回 -10879，属于不支持属性，不能作为音频证据；最后 Apple-only 复现不用该属性。BESSEL 的同类远程 Reset 对照也失败、完整生命周期重建通过。全部探针有 20 秒边界，记录自身进程已结束。

这些证据指向宿主／远程边界，但不定义 Apple 私有实现根因、不保证所有宿主都复现，也不把“重建可恢复”当作普通连续 bounce 已修复。本地复现包 `logic-fixes/remote-host-04/repro-packet/` 包含独立源码、真实日志、环境、合成 WAV 和哈希，尚未发送或上传。

Apple 的[独立进程 AU 说明](https://developer.apple.com/documentation/audiotoolbox/debugging-out-of-process-audio-units-on-apple-silicon)指出加载方式受架构及宿主选择影响；[sandbox 技术说明](https://developer.apple.com/library/archive/technotes/tn2247/_index.html)将 sandboxSafe 定义为受限环境中的能力声明。没有据此修改 SIP，也没有把声明解释为强制本地加载。

## 已有代码修复及检查适用性

参数空文字、文字往返精度和晚恢复离线门控均有真实行为 RED→GREEN；目前 processor／bridge 共 25 个用例通过。非实时固定 128 帧零预滚动仅针对现有 Utility 状态恢复，不推进宿主时间，实时门控保留。后续发现进程内 AU 重复 sampleTime 缓存，`cmake/BesselAuCompatibility.cmake` 仅在已有模式变化分支的生成包装源插入 ResetRenderTime；锁定 JUCE 原树不变。它修复进程内用例，不声称修复远程宿主缓存。

临时固定原子 trace 已从生产移除，BesselProcessor SHA256 保持 `30b2535cf13679e0934c6e09b5139ccb0486928ad67aef8be01fa7389bc3b6ab`。原 trace 证明首 callback 第一输入 .25、第一输出 .125，而失败文件第一样本为零；不扩张为整块采样证明。当前内存 Utility 的 sandboxSafe 经过资源路径审查；未来外部文件、Amp／Cab、授权或编辑器须重新审视。运行中资产加载拒绝保留旧声音，后续 prepare 失败则安全静音。

- `logic-fixes/sandbox-safe-03/full-matrix/verification.json`：Debug／Release／ASan＋UBSan／TSan 各 26/26，退出 0、构建期间无输入漂移。
- 同级 `au-format-matrix.json`：四配置实际 AU API 均退出 0，含音频、文字往返、48→96 状态、晚恢复首块、双向模式切换。
- 独立审查：`.superpowers/m4/logic-host-diagnostic-02/review-report.md` 与 `.superpowers/m4/sandbox-safe-03/review-report.md`，无支持的阻断代码发现；不替代实际宿主验收。
- 本轮后续未改生产／编译输入，保留上述通过结果；文档更新不重建整个矩阵。核心相关输入未变，保留 `m4-2026-11-08/core-final-02` 原四配置证据。
- `logic-session-01/commands.jsonl`／`results.json` 保留所有非零比较，没有把它们改为期望成功。`wave-analysis-20261109.json` 仅提供结构／首末非零样本诊断，不是额外音频验收通过。

## 清理、恢复与待验

所有本轮工程已保存，Logic 已正常退出，CUA inventory 确认 isRunning=false。此前记录的原个人工程路径 `/Users/fc/Music/Logic/未命名.logicx` 当前不存在，未创建替代工程或改个人文件。测试副本与失败 WAV 全部保留。

后续先读当前 [M4 交接](../handoff/2026-11-09/HANDOFF-M4.md)。当前安装回执已改变，旧安装／更新脚本通常会按 before 哈希拒绝重跑；不要修改守卫来绕过。48 kHz 连续导出兼容阻断保持未解决。自动化、宿主非零延迟补偿、实际 mono／aux、更多布局和块长仍待验；Cubase 当前无可用环境；Standalone 实际开流／监听／实时 bounce／热插拔需要具体授权，不能由离线通过代替。

旧 checkpoint-02、delivery-01 和 GitHub 备份 `6ec48096fcb5e13736680f83af508595d7dd8c72` 是历史身份，不含本次新证据。M4、真正 Amp／Cab 及产品发布均未完成。
