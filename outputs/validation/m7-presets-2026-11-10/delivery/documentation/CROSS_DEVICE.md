# BESSEL 跨设备入口

## 本地最新进展：2026-11-10

当前 bessel-main 已有 M7 首个 Gain 正式面板及随后 M5 首个真实 NAM／Cab 离线链。恢复先读 `docs/validation/2026-11-10-m5-first-audio-results.md` 和 `.superpowers/m5-first-audio/progress.md`；素材来源及授权在 `assets/local/2026-11-10/manifest.json`，该目录不自动提交。NAM 构建依赖锁定目录须另行 stage，普通核心默认不依赖 NAM；私有素材验收必须显式开启，不能拿关闭素材的通用套件替代。

随后M7模型／IR选择已接入，入口为 `docs/validation/2026-11-10-m7-editor-assets-results.md` 与 `.superpowers/m7-asset-picker/progress.md`。该轮含UTF-8保护的四种NAM桌面配置各34/34、默认NAM关闭31/31、AU离线四配置exit0；最终源码及差异在该轮delivery。工作区预览归档受FileProvider属性及复制模式影响，实际启动使用构建缓存中`BESSEL_DESKTOP_STAGE_DIR`对应的已签名临时包。

2026-11-11最新：原生120位置库已集成，四NAM桌面各37/37、默认34/34，sourceDrift=[]；实际窗口001／041／120保存、Save更新、覆盖保护／明确覆盖、中文名称及新进程恢复通过。真实NAM／Cab预设库路径两模式独立参考最大误差0。见`docs/validation/2026-11-10-m7-preset-bank-results.md`及`.superpowers/m7-preset-bank/CONTINUE.md`。本轮AU离线检查因自动审批额度上限未执行，不能沿用前轮AU通过。最终Release预览为`/private/tmp/bessel-presets-final-release-20261110/BESSEL Development.app`，已保持音频关闭并留在120／Gain5供查看；该临时包可能被系统清理，重建即可重新stage。下个模块选择交互仅有计划／未集成测试草稿，不冒称已实现。

M5 最终实际素材四配置各27/27、桌面33/33、AU进程内离线检查exit0；实际双路新进程恢复通过。证据 `outputs/validation/m5-2026-11-10/amp-matrix-complete/`、`desktop-amp-complete/`、`crossprocess-long/`，最终源码身份／局部baseline差异与汇总在 `delivery/`。源码目录无Git，不能把历史备份提交当作当前版本。

M7 面板记录为 `docs/validation/2026-11-10-m7-first-editor-results.md`，其四配置各27/27、原生 AU 四配置通过；预览 `outputs/validation/m7-2026-11-10/preview/BESSEL Development.app` 仍是 Gain 面板且默认设备关闭。新的模型／IR 选择尚未接入该界面；已安装 AU 没有更新，M4 待验、真实DI／实时性能与完整 M7 均保持。新成果尚未同步远端，下面的旧远端提交不能恢复本轮新源码。

以下为 2026-11-09 的 M4 检查点与当时现场（本轮新面板见上节）：host-breadth-07。实际 Logic aux 首次及保存重开两次全样本 maxAbsError=0；新增两项独立 AU 延迟拒绝／待应用状态对照也为误差0，没有改生产代码。当前 Logic 的 Latency96 准备工程等待手动取消未响应的文件弹层，非零补偿仍待验；48 kHz 连续导出阻断保留，M4 未放行。先读 [当前 M4 交接](docs/handoff/2026-11-09/HANDOFF-M4.md)、[侧链结果](docs/validation/2026-11-09-m4-logic-aux-results.md) 与 [延迟诊断](docs/validation/2026-11-09-m4-latency-load-diagnostics.md)。GitHub 已验证基线为 `33392ca2e68d6cfec3691c89bb35aaf400679c21`，早于 host06／07；[同步说明](docs/handoff/2026-11-09/GITHUB-SYNC.md) 记录远端回执。

以下为 2026-11-08 的历史备份入口及当时的暂停状态，不代表当前进度：

1. 先读 [工作交接与恢复步骤](docs/handoff/2026-11-08/HANDOFF.md)。
2. 对话见 [可读记录](docs/handoff/2026-11-08/CONVERSATION.md) 和 [逐条 JSONL](docs/handoff/2026-11-08/conversation.jsonl)。
3. 备份范围及完整性见 [备份说明](docs/handoff/2026-11-08/README.md)。
4. 原始验收证据在 `outputs/validation/`，实施／审查／基线快照在 `.superpowers/`。这些目录通常被忽略，本次备份明确纳入版本管理。

历史备份时 M0～M3 的限定核心子集已验收、M4 部分完成，当时默认核心集成日志为 20/20 CTest。后续本地当前桌面四配置各 26/26、原生 AU 四配置通过；真实 Logic 重复导出仍失败，M4 未放行。详细版本身份以当前交接及哈希清单为准。

GitHub 私有仓库：<https://github.com/fc3603-lang/bessel>。完整工作区及便携项目快照放在该仓库 `workspace-backup-2026-11-08` Release 附件中；Release 只用于保存私有备份，不是产品发布。
