# 2026-11-08 跨设备备份说明

本文件夹整理本次 BESSEL 聊天及工作区的交接信息。用户于 2026-11-08 要求暂停，随后明确要求将截至目前的工作、对话保存为文件并备份到 GitHub；开发仍保持暂停。

## 文件入口

| 文件 | 用途 |
| --- | --- |
| [HANDOFF.md](HANDOFF.md) | 已完成内容、当前停点、接口边界、恢复顺序与验证命令 |
| [CONVERSATION.md](CONVERSATION.md) | 从本聊天本地记录导出的用户消息和可见助手消息，按时间排列 |
| [conversation.jsonl](conversation.jsonl) | 同一批消息的机器可读版本；保留时间、消息 ID、阶段和正文 |
| [conversation-thread-export.json](conversation-thread-export.json) | App `read_thread` 的用户／助手消息交叉存档；API 截止较早，不能替代主记录 |
| [WORKING_AGREEMENTS.md](WORKING_AGREEMENTS.md) | 用户提供的跨设备工作约定及项目边界摘要 |
| [snapshot-status.json](snapshot-status.json) | 暂停状态、阶段状态、主要证据定位 |
| [project-files.sha256.json](project-files.sha256.json) | 非构建项目文件的 SHA-256 清单，不包含清单自身 |

## 保存范围

Git 提交包含源码、头文件、测试、构建入口、原型及截图、依赖锁和许可证、计划和验收文档、本交接文件、`.superpowers/` 和 `outputs/` 中的实施／审查／验证记录。未通过或中断的检查同样保留，不能当作成功。

两个归档附件位于私有仓库的 `workspace-backup-2026-11-08` Release：

- `bessel-portable-2026-11-08.tar.gz`：上述项目内容，排除 `build/`、Git 元数据、`.DS_Store` 和 Python 缓存，适合换设备后重新构建。
- `bessel-full-workspace-2026-11-08.tar.gz`：原 `bessel-main/` 的全部工作区文件，包括约 1.6 GB 的构建输出、下载的固定 JUCE 源码和缓存。旧构建目录含原机器的绝对路径，只用于保留现场；另一设备应重新 configure/build。
- `workspace-files.sha256.json` 和 `SHA256SUMS`：归档内容清单和附件校验值。归档外的上传回读记录保存于本机备份目录。

完整归档不包含其他项目、账户凭据、全局 Codex 配置、原始内部会话日志或隐藏推理；对话通过可见消息白名单导出。本次聊天开始之前的其他聊天未纳入。该聊天没有可复用附件的消息保持正文及原有引用，不伪造附件。

本次是在现有远端历史上新增快照，不补造 M0～M3 的历史提交。原工作目录此前没有 `.git`；上传在独立克隆目录完成，不改写原开发现场。

## 另一设备使用

```sh
git clone https://github.com/fc3603-lang/bessel.git
cd bessel
cat CROSS_DEVICE.md
```

需要完整现场时，从 Release 下载相应归档及 `SHA256SUMS`，用 `shasum -a 256 -c SHA256SUMS` 核对下载到本地的附件，然后解压至新目录。检查文件的相对路径，避免覆盖已有工程。完整包解压后目录为 `bessel-main/`。

本次仅做文件／归档／远端回读验证，不重跑或扩大开发测试。历史通过结果各自绑定当时的源码快照；M4 后续改动不继承 M3 的通过结论。
