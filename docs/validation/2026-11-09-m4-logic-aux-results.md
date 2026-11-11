# M4 Logic 真实侧链与恢复

2026-11-09，Asia/Shanghai。接续 [AU 布局／mono／自动化结果](2026-11-09-m4-au-layout-results.md)。本批不改生产代码、不重建或重装 AU。GitHub 基线为 `33392ca2e68d6cfec3691c89bb35aaf400679c21`；该提交早于本批新结果。

后续状态与两个新增原生对照见 [host07 延迟加载诊断](2026-11-09-m4-latency-load-diagnostics.md)。下文“文件不存在／窗口受阻”是 host06 23:23 的历史观察：文件随后出现，已按原字节读回；不能重跑旧脚本的“不存在”断言作为当前检查。

## 实际辅助输入通过

用户手动选择来源后，CUA 实际读回主轨 BESSEL 的侧链为 `Audio 2`，再通过可读的预设载入菜单载入先前已校验的 `BESSEL-Validation-aux.aupreset`，读回预设名和侧链不变。侧链来源菜单此前不能被工具读取；预设菜单可以读取，二者不可混同。

自有工程 `BESSEL-Logic-Aux-96k.logicx`：主轨立体声 (.25,.25)，辅助轨源 (.0625,-.125)，辅助轨 No Output，录音／输入监听关闭；Rig 固定计算 `2 * main - aux`。独立参考提前固定为 (.4375,.625)，不是从实际输出生成。辅助轨片段虽然沿用 constant 名字，磁盘 aux 的 data 样本及实际公式结果证明该有限测试收到正确的不同左右辅助信号；没有为了通过而改名字或参考。

两次均为一秒、96 kHz、32-bit float、交错立体声、离线、无抖动、归一化关闭、不加尾音。范围 120 BPM 的 `1 1 1 1 → 1 3 1 1`。原阈值 1e-6，检查全部 96000 帧两个声道。

| 实际文件 | 结果 |
| --- | --- |
| `logic-aux-mix-first-96k.wav` | PASS，maxAbsError=0，rmsError=0 |
| `logic-aux-mix-reopened-96k.wav` | 保存／关闭、经自有 Mono96 工程切换、重开且不开插件窗口后导出，PASS，maxAbsError=0，rmsError=0 |

File Save 后关闭时仍出现本自有 Aux 的保存提示，已选择保存；中间 Mono 工程未作有意修改，出现其保存提示时选择不保存，保留原 Mono 存档。第二次导出后再关闭 Aux 亦完成本工程保存提示。辅助输入项目现已保存；不把仅点击 Save 当作落盘完成。

证据根 `outputs/validation/m4-2026-11-09/host-breadth-06/`：`commands.jsonl`／`results.json` 包含两条真实 compare 命令、退出码和日志 SHA；`actual-aux-wave-identity.json` 为两份 WAV 的 SHA256；`aux-ui-observations.json` 为首次导出前的实测 UI／固定预期。该 UI 文件的 pending 字段是导出前的历史观察，最终判定以命令／本报告为准。实际工程和 WAV 在同级 `logic-session-01/`。

## 版本适用性

`resume-readback.json` 核对当前已安装 AU 全文件仍匹配 host05 回执，可执行 SHA256 `efa2b10ea1b35094a4e5ed83ffcbaa8bb26f3ced7e4f257e1773b9d535031240`；102 项编译输入匹配此前四配置各 26/26 的矩阵，10 个独立参考字节未变。本批不把记录读回说成新跑整套测试。当前源码目录仍无 Git 元数据，使用已同步基线和哈希识别新结果。

## 非零延迟仍待验

从已验证的自有 Impulse96 另存新 `BESSEL-Logic-Latency-96k.logicx`，另存前保存原工程磁盘文件身份。仅在新副本载入现有 latency128 预设。通用面板标题变为 `BESSEL-Validation-latency`，首槽却仍为旧 half 的近似 .515600026；这不能证明延迟 Rig 已应用。

现有 processor 的 preflight 在已准备引擎中遇到不同算法延迟会拒绝，并保留当前声音；因此这组 UI 现象与拒绝策略一致，但尚未取得该次实际状态或声音读回，不能把推断当作已证实的宿主行为。原生预设 128/96000 秒属性的通过记录，不能代替这项 Logic 补偿。

曾尝试“将副本存储为”到本批 `Logic-latency-load-applied.aupreset` 以读取实际状态。工具报告用户窗口变化后，保存面板消失，目标文件读回不存在；没有重复点击旧索引或声称保存成功。截图窗口尺寸变化，当前插件插槽无法打开、Logic 菜单含禁用项。取消菜单、重绑窗口及标题栏激活未解决，已停止重复尝试并请求把 Logic 放回前台。

当前 Logic 仍打开自有 Latency96 准备工程、停止播放；该工程不代表已配置 128 帧延迟。未增加直接参考轨，未做实际双轨补偿导出。未正常退出 Logic，不编造退出结果。下一步应先实际读回 latency Rig；只有确认非零算法延迟确已加载，才建立双轨同源脉冲并观察宿主补偿设置，按独立双轨参考验收。

## 保持的边界

没有 transport 播放、录音、输入监听、设备选择、系统音量、I/O buffer 偏好或 AU 安装操作。原 48 kHz 连续导出失败／Apple 系统 AU 对照保留；Cubase、物理实时、非零宿主补偿仍待验，M4 整阶段未放行。
