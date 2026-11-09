# BESSEL M4 本地恢复交接

2026-11-09，Asia/Shanghai。本文件更新到 host-breadth-05：用户已恢复并要求继续，M4 整阶段仍未放行。源目录无 Git 元数据；不得伪造提交或把历史 GitHub 备份当作当前源码。

## 当前代码、包与已通过项

- 本批只改两个编译输入：`cmake/BesselAuCompatibility.cmake` 与 `tests/desktop/au_format_probe.cpp`。修复 Initialize 前已协商 mono 布局未同步到 processor、显式 mono 状态恢复被拒绝的问题；原生真实 RED→GREEN。保留前几轮文字精度、晚恢复与进程内 render epoch 修复。
- 最新全矩阵 `outputs/validation/m4-2026-11-09/host-breadth-05/full-matrix/verification.json`：四配置各 26/26，无构建期输入漂移；同级 `au-format-matrix.json` 四配置原生 AU 全通过。独立审查 `.superpowers/m4/au-layout-05-review.md` 无 Critical／Important，一个同增益负例身份覆盖小项保留。
- 当前 AU 回执：`host-breadth-05/update-installation-receipt.json`。可执行 SHA256 `efa2b10ea1b35094a4e5ed83ffcbaa8bb26f3ced7e4f257e1773b9d535031240`，包代码 UUID `7EDC1F21-7529-36F7-976A-B64559256E53`，全文件读回／严格签名／严格 auval 通过。尚未采样新的 Logic AU 服务加载 UUID。旧 27bfc285 包与 checkpoint-03 均为历史。
- 更新前保存退出 Logic、精确核对旧安装全文件、原子交换并保留回滚。旧 installer 的 before 条件已过时，不能直接重跑或绕过。回滚 ZIP 在同级 `previous-installed-AU.zip`。
- 当前包实际 Logic mono96 unity、gain2、保存重开 gain2，三次全样本 maxAbsError=0。
- 当前包实际 Read 自动化开关、起点 gain0→2／2→0 的既有 64-frame 平滑及保存重开零状态，五次全样本 maxAbsError=0。只证明这些有限起点读取，未证明任意时间点或 sample-accurate／实时自动化。
- 前一包的 48／96 kHz 工程恢复、左右脉冲、96 kHz 常量连续导出及双实例状态证据保留；不能无条件扩大为新包全部宿主回归已重跑。48 kHz 连续导出首1024零仍失败，Apple 系统 AU 同样可复现。

详细新结果、错误参考的保留、输入与实际 WAV 清单见 [AU 布局与 Logic 续验](../../validation/2026-11-09-m4-au-layout-results.md)。原失败、系统对照与独立 Apple-only 复现见 [此前 Logic 实测](../../validation/2026-11-09-m4-logic-results.md)。执行账本 `.superpowers/m4/progress.md`。

## 当前现场与下一步

Logic 正在自有 `BESSEL-Logic-Aux-96k.logicx` 准备工程；不得沿用旧“Logic 已退出”的现场。主轨 .25，辅助源预期 (.0625,-.125)，Audio 2 立体声、No Input／No Output、录音监听关闭。原生 aux 预设算 `2 * main - aux`，期望 (.4375,.625)，独立参考已提前建立。

侧链菜单打开后 CUA 仅返回禁用主窗口、无法读出选项。已请求用户在插件右上角选择 Audio 2，等待读回再继续。当前辅助轨片段仍名 constant-96000-input_1；磁盘虽有正确 aux 文件，但不能据此确认时间线指向它。下一步核对侧链来源与实际片段，加载 `host-breadth-05/BESSEL-Validation-aux.aupreset`，一秒离线导出、1e-6 比对；通过才保存／关闭重开且不开编辑器复验。未取得实际 aux WAV，不得标通过。

非零补偿仍待实际 Logic 双轨验证。原生 latency128 预设及属性已通过；live 改延迟按现策略拒绝，须解决实际加载时机，不能用零延迟 Gain 或原生探针代替宿主补偿。

## 边界与恢复约定

1. 用户已允许自有 AU 安装维护、auval 与隔离 Logic 离线工程；不重复问同一授权。需要锁屏／本人操作时才请求，不能绕过锁屏或用其他技术替代 CUA。
2. 不启动 transport 播放、录音、输入监听、Standalone Enable、实时 bounce 或热插拔；不改设备选择、系统音量及 I/O buffer 偏好。初始 CoreAudio 已开 Onyx Producer 2-2／512，工程率切换／启动可能初始化现有默认设备，不声称硬件时钟不变。
3. 48 kHz 兼容阻断保留，不追加猜测 DSP 补丁、不跳首块或放宽阈值。Apple-only 最小复现包 `logic-fixes/remote-host-04/repro-packet/` 随本次私有仓库备份保存，未向 Apple 提交问题或发送报告。
4. CUA getState 多次超时并重置 kernel，直接 getApp 可用。菜单问题不能靠重复盲点。窗口较小、Quick Help／轨道检查器展开时会遮住真实插件插槽，AX仍可能广告隐藏按钮；先截图确认。插件槽单次点击可打开，双击可能开关两次。所有 helper 绑定与索引需恢复后重读。
5. Cubase 无可用环境；物理实时、真正 Amp／Cab 与正式编辑器未完成。sandboxSafe 仅限当前内存 Utility 能力，不保证宿主进程选择。
6. 不声称历史个人默认工程路径当前仍不存在。本轮 fresh 工程曾显示该默认 URL 后另存为自有 Mono；当前只继续自有测试项目，不删除个人路径。

## 跨设备与同步

新批次证据根 `outputs/validation/m4-2026-11-09/host-breadth-05/`；检查点／便携包完成后在该目录 `checkpoint-05/` 记录。旧 checkpoint-03 不包含新代码及 mono／自动化结果。

GitHub 私有备份历史提交 `6ec48096fcb5e13736680f83af508595d7dd8c72` 不包含本批工作。用户随后明确要求同步 GitHub；本次范围及远端恢复入口见 [GitHub 同步说明](GITHUB-SYNC.md)。旧检查点中 localOnly／githubSynced=false 是打包当时的历史状态，不修改原回执。2026-11-08 完整对话导出保持历史意义，本文件及新验证记录是后续摘要，不是逐字全对话导出。
