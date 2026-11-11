# BESSEL M4 本地恢复交接

2026-11-09，Asia/Shanghai。本文件更新到 host-breadth-07：用户已恢复并要求继续，M4 整阶段仍未放行。源目录无 Git 元数据；不得伪造提交或把历史 GitHub 备份当作当前源码。

## 当前代码、包与已通过项

- host05 只改两个编译输入，host06 未改编译输入：`cmake/BesselAuCompatibility.cmake` 与 `tests/desktop/au_format_probe.cpp`。修复 Initialize 前已协商 mono 布局未同步到 processor、显式 mono 状态恢复被拒绝的问题；原生真实 RED→GREEN。保留前几轮文字精度、晚恢复与进程内 render epoch 修复。
- 最新全矩阵 `outputs/validation/m4-2026-11-09/host-breadth-05/full-matrix/verification.json`：四配置各 26/26，无构建期输入漂移；同级 `au-format-matrix.json` 四配置原生 AU 全通过。独立审查 `.superpowers/m4/au-layout-05-review.md` 无 Critical／Important，一个同增益负例身份覆盖小项保留。
- 当前 AU 回执：`host-breadth-05/update-installation-receipt.json`。可执行 SHA256 `efa2b10ea1b35094a4e5ed83ffcbaa8bb26f3ced7e4f257e1773b9d535031240`，包代码 UUID `7EDC1F21-7529-36F7-976A-B64559256E53`，全文件读回／严格签名／严格 auval 通过。尚未采样新的 Logic AU 服务加载 UUID。旧 27bfc285 包与 checkpoint-03 均为历史。
- 更新前保存退出 Logic、精确核对旧安装全文件、原子交换并保留回滚。旧 installer 的 before 条件已过时，不能直接重跑或绕过。回滚 ZIP 在同级 `previous-installed-AU.zip`。
- host06 实际 Logic aux：侧链 Audio 2，Rig=2main-aux，首次及保存重开／不开编辑器导出均 maxAbsError=0；两份 WAV、命令及身份已保存。
- 当前包实际 Logic mono96 unity、gain2、保存重开 gain2，三次全样本 maxAbsError=0。
- 当前包实际 Read 自动化开关、起点 gain0→2／2→0 的既有 64-frame 平滑及保存重开零状态，五次全样本 maxAbsError=0。只证明这些有限起点读取，未证明任意时间点或 sample-accurate／实时自动化。
- 前一包的 48／96 kHz 工程恢复、左右脉冲、96 kHz 常量连续导出及双实例状态证据保留；不能无条件扩大为新包全部宿主回归已重跑。48 kHz 连续导出首1024零仍失败，Apple 系统 AU 同样可复现。

详细新结果、错误参考的保留、输入与实际 WAV 清单见 [AU 布局与 Logic 续验](../../validation/2026-11-09-m4-au-layout-results.md)。原失败、系统对照与独立 Apple-only 复现见 [此前 Logic 实测](../../validation/2026-11-09-m4-logic-results.md)。执行账本 `.superpowers/m4/progress.md`。

## 当前现场与下一步

实际 Aux96 首次与保存重开已通过并保存，详见 [真实侧链续验](../../validation/2026-11-09-m4-logic-aux-results.md)。独立参考 (.4375,.625)，全96000帧／双声道 maxAbsError=0；此前片段名字相同没有导致错误辅助样本。用户选择 Audio 2 已完成，不再重复要求此操作。

当前 Logic 在新自有 `BESSEL-Logic-Latency-96k.logicx` 准备副本，来自自有 Impulse96。载入 latency128 后面板标题改变，但首槽仍是旧 half 近似值，尚未证明延迟 Rig 应用。现有运行期不同延迟拒绝策略保持，不改代码绕过。

host06 23:23 尚不存在的诊断 AU 文件随后出现，原回执保留；实际内层是 default Rig／unity .53125／无延迟节点，不能证明候选已应用。host07 两个独立 AU 对照均通过：已稳定 half 后拒绝 latency128 保持状态和全部音频；首块前的待应用 half 保存仍为已应用 unity，渲染后 half 正确、全样本误差0。没有发现需要修改核心的证据。详细命令、限制与文件身份见 [延迟加载诊断](../../validation/2026-11-09-m4-latency-load-diagnostics.md)。不要再运行 host06 verifier 的旧“诊断文件不存在”断言。

清理经观察确认的八个空白插件视图后，当前槽位真实控件重新可见。重新载入 Half 的受控比较尚未执行：当前停在“前往文件夹”弹层，自动化输入与 Esc 无效，已请求用户取消此弹层及后面的“打开”窗口，回复“已返回工程”。不要再要求选择 Audio2。主工程保持停止播放，未正常退出。恢复后先完成 half 稳定基线／拒绝候选后音频比较；确认真正已应用非零算法延迟后才做同源双轨补偿。没有实际补偿 WAV，不把原生属性通过当作 Logic 通过。

## 边界与恢复约定

1. 用户已允许自有 AU 安装维护、auval 与隔离 Logic 离线工程；不重复问同一授权。需要锁屏／本人操作时才请求，不能绕过锁屏或用其他技术替代 CUA。
2. 不启动 transport 播放、录音、输入监听、Standalone Enable、实时 bounce 或热插拔；不改设备选择、系统音量及 I/O buffer 偏好。初始 CoreAudio 已开 Onyx Producer 2-2／512，工程率切换／启动可能初始化现有默认设备，不声称硬件时钟不变。
3. 48 kHz 兼容阻断保留，不追加猜测 DSP 补丁、不跳首块或放宽阈值。Apple-only 最小复现包 `logic-fixes/remote-host-04/repro-packet/` 随本次私有仓库备份保存，未向 Apple 提交问题或发送报告。
4. CUA getState 多次超时并重置 kernel，直接 getApp 可用。菜单问题不能靠重复盲点。窗口较小、Quick Help／轨道检查器展开时会遮住真实插件插槽，AX仍可能广告隐藏按钮；先截图确认。插件槽单次点击可打开，双击可能开关两次。所有 helper 绑定与索引需恢复后重读。
5. Cubase 无可用环境；物理实时、真正 Amp／Cab 与正式编辑器未完成。sandboxSafe 仅限当前内存 Utility 能力，不保证宿主进程选择。
6. 不声称历史个人默认工程路径当前仍不存在。本轮 fresh 工程曾显示该默认 URL 后另存为自有 Mono；当前只继续自有测试项目，不删除个人路径。

## 跨设备与同步

host05 证据和便携检查点在 `outputs/validation/m4-2026-11-09/host-breadth-05/checkpoint-05/`。新增真实 aux 证据在同级 `host-breadth-06/` 和 `logic-session-01/`，不在旧检查点 ZIP 内。新批命令／文件身份与报告为当前恢复依据。

GitHub 私有备份历史提交 `6ec48096fcb5e13736680f83af508595d7dd8c72` 不包含本批工作。随后 GitHub 已同步到 `33392ca2e68d6cfec3691c89bb35aaf400679c21`，全2154对象及9个关键下载哈希读回通过；该提交早于 host06 新结果。同步范围及远端恢复入口见 [GitHub 同步说明](GITHUB-SYNC.md)。旧检查点中 localOnly／githubSynced=false 是打包当时的历史状态，不修改原回执。2026-11-08 完整对话导出保持历史意义，本文件及新验证记录是后续摘要，不是逐字全对话导出。
