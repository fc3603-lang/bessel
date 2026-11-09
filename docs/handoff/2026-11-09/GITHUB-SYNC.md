# 2026-11-09 GitHub 同步

用户明确要求将当前 BESSEL 工作同步到既有私有仓库 `fc3603-lang/bessel`。同步通过已有独立备份克隆目录完成；开发目录仍不初始化 Git，不改写此前历史。默认分支为 `main`，从历史提交 `6ec48096fcb5e13736680f83af508595d7dd8c72` 追加当前快照，采用普通 fast-forward push。

## 当前内容与恢复

源码、测试、文档、原型、依赖锁与许可证、`.superpowers/` 审查和实施记录、`outputs/validation/` 日志、合成输入／实际导出、磁盘上的自有 Logic 工程及检查点 ZIP 均纳入。保留失败、未完成和旧版本记录。排除可重建的 `build/`／下载依赖树、Git 元数据、node_modules、系统文件与 Python 缓存。私有性保持不变，不创建产品 Release。

另一设备 clone 或 fast-forward 更新 `main` 后，先读 [M4 交接](HANDOFF-M4.md) 和 [AU 布局及 Logic 结果](../../validation/2026-11-09-m4-au-layout-results.md)。原机器构建目录不直接复制用于新机器构建；按 `docs/validation/desktop-entrypoints.md` 获取固定 JUCE 并重新 configure／build。

便携附件也直接保存在 Git 路径 `outputs/validation/m4-2026-11-09/host-breadth-05/checkpoint-05/`：

- `BESSEL-source-host05.zip`：代码与文档打包时的快照；其后本次同步仅改交接／同步文字，以 Git 当前文档为准。
- `BESSEL-validation-history-host05.zip`：验证与审查历史，不递归包含早期 ZIP。
- `BESSEL-installed-AU-host05.zip`：当时严格签名读回的内部 AU，不自动安装。
- `archive-manifest.json`：三个包及所有成员的 SHA256；旧 localOnly／githubSynced=false 字段保留为打包时状态。

## 验证及限制

同步前核对编译输入仍匹配 host-breadth-05 已通过的矩阵；不为文字和备份重复整套开发测试。复制后逐文件核对 SHA256、Git 提交对象与远端分支，推送后再取回远端内容核对。实际远端提交及读回回执保存在本机 `backups/github-sync-2026-11-09/`；Git 提交页是跨设备查看本次提交身份的入口。

M4 仍未完成；aux 是准备工程，侧链来源／实际音频和非零补偿仍待验，48 kHz 连续导出失败保留。Logic 开着时只备份磁盘上已有工程，不宣称内存中未保存的路由已被保存。用户要求同步不触发播放、监听、安装或新的开发操作。Apple-only 复现包随私有备份上传，但未向 Apple 报送问题或对外发布。历史 2026-11-08 对话导出与后续摘要共同保存，此次不声称新增完整逐字聊天导出。
