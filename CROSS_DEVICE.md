# BESSEL 跨设备入口

当前本地检查点：2026-11-09（Asia/Shanghai），host-breadth-05。已修复 AU 初始化前单声道恢复，四种桌面配置各 26/26、原生 AU 四配置通过；当前包实际 Logic 单声道 3 项、起点 Read 自动化 5 项逐样本一致。侧链准备工程仍打开，实际 aux 与非零补偿待验；48 kHz 连续导出兼容阻断保留，M4 未放行。先读 [当前 M4 交接](docs/handoff/2026-11-09/HANDOFF-M4.md)、[AU 布局与 Logic 续验](docs/validation/2026-11-09-m4-au-layout-results.md) 和 [此前 Logic 实测](docs/validation/2026-11-09-m4-logic-results.md)。本次同步入口见 [2026-11-09 GitHub 同步说明](docs/handoff/2026-11-09/GITHUB-SYNC.md)；下述 2026-11-08 提交和 Release 仍是历史快照。

以下为 2026-11-08 的历史备份入口及当时的暂停状态，不代表当前进度：

1. 先读 [工作交接与恢复步骤](docs/handoff/2026-11-08/HANDOFF.md)。
2. 对话见 [可读记录](docs/handoff/2026-11-08/CONVERSATION.md) 和 [逐条 JSONL](docs/handoff/2026-11-08/conversation.jsonl)。
3. 备份范围及完整性见 [备份说明](docs/handoff/2026-11-08/README.md)。
4. 原始验收证据在 `outputs/validation/`，实施／审查／基线快照在 `.superpowers/`。这些目录通常被忽略，本次备份明确纳入版本管理。

历史备份时 M0～M3 的限定核心子集已验收、M4 部分完成，当时默认核心集成日志为 20/20 CTest。后续本地当前桌面四配置各 26/26、原生 AU 四配置通过；真实 Logic 重复导出仍失败，M4 未放行。详细版本身份以当前交接及哈希清单为准。

GitHub 私有仓库：<https://github.com/fc3603-lang/bessel>。完整工作区及便携项目快照放在该仓库 `workspace-backup-2026-11-08` Release 附件中；Release 只用于保存私有备份，不是产品发布。
