# BESSEL host05 便携检查点

本地保存于 2026-11-09；尚未同步 GitHub，M4 未放行。

将源码包和验证记录包解压到同一目录，可组合出 bessel-main。源码包不含 build／锁定 JUCE 原树；按 docs/validation/desktop-entrypoints.md 获取锁定依赖并重建。验证包保留历史日志、审查、合成音频与磁盘上的 Logic 工程；当前 aux 只是未完成准备现场，不能当作已保存最终路由或通过证据。

安装 AU 包是内部开发快照，不会自动安装。当前 installed receipt、回滚和签名证据在上级目录；不要直接重跑旧 installer。

新结果见 docs/validation/2026-11-09-m4-au-layout-results.md，恢复入口见 docs/handoff/2026-11-09/HANDOFF-M4.md。早期完整对话记录是 2026-11-08 的历史导出，后续工作以摘要、验证记录和 .superpowers/m4/progress.md 接续；此包不是本次完整逐字对话导出。

| 文件 | 字节 | SHA256 |
| --- | ---: | --- |
| BESSEL-source-host05.zip | 515131 | `c83cd198991b65313877ea0bb1c7c98e2cc56bfb6c90101273aac27498b01e8d` |
| BESSEL-validation-history-host05.zip | 28970199 | `365f1aa8e7d53365747173d63a1f8519a64eeb5d1ef8fb39ac92c54dfbbd707a` |
| BESSEL-installed-AU-host05.zip | 3843029 | `6e0c16d5ec09abb84811f35634df5baac5c3ccd80a272653e4a54ad82e54c0cb` |

所有 ZIP 已逐成员读取并检查哈希，之后再读回压缩包 SHA256。checkpoint-readback 和 package-checkpoint 实际退出码均 0，详细命令／日志在 commands.jsonl 与 results.json。读回证明证据与包身份一致，不代替新的宿主测试。

当前卡点：Logic 插件侧链菜单工具不可读，等待用户选择 Audio 2；随后仍须确认实际时间线素材、加载 aux 预设、逐样本导出及保存重开。非零延迟补偿、48 kHz 连续导出兼容问题、Cubase 和物理实时验收仍未完成。
