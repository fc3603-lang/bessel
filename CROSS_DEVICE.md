# BESSEL 跨设备入口

备份日期：2026-11-08（Asia/Shanghai）。**开发保持暂停。** 本次请求只整理、备份和上传，不代表恢复开发。

1. 先读 [工作交接与恢复步骤](docs/handoff/2026-11-08/HANDOFF.md)。
2. 对话见 [可读记录](docs/handoff/2026-11-08/CONVERSATION.md) 和 [逐条 JSONL](docs/handoff/2026-11-08/conversation.jsonl)。
3. 备份范围及完整性见 [备份说明](docs/handoff/2026-11-08/README.md)。
4. 原始验收证据在 `outputs/validation/`，实施／审查／基线快照在 `.superpowers/`。这些目录通常被忽略，本次备份明确纳入版本管理。

目前 M0～M3 的限定核心子集已验收；M4 部分完成，不能宣称插件、真实宿主或 Standalone 已验收。最新默认核心集成日志为 **20/20 CTest**；JUCE 处理器后续实现尚未取得通过结果。

GitHub 私有仓库：<https://github.com/fc3603-lang/bessel>。完整工作区及便携项目快照放在该仓库 `workspace-backup-2026-11-08` Release 附件中；Release 只用于保存私有备份，不是产品发布。
