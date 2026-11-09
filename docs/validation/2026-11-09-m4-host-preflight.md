# M4 宿主前置验证续记

本文件保留首次安装时的历史状态。后续已启动 Logic、发现并修复两个缺陷，并更新本轮安装的 AU；当前包身份与实际进度以 [Logic 实测续记](2026-11-09-m4-logic-results.md) 为准。下文原始二进制哈希不再代表当前安装副本。

2026-11-09；承接 [M4 内部适配记录](2026-11-08-m4-results.md)。本轮补齐最终独立版界面，扩大实际 VST3 格式验证，并按本轮明确授权首次安装 AU、运行 auval。Logic 工程与真实设备验收仍未完成。

## 本轮实际结果

| 项目 | 结果与证据 |
| --- | --- |
| Release 独立版真实界面 | 启动 Audio off，ASCII 标签无乱码；Apply 与切换 Mono to Mono 后均保持关闭；没有点 Enable，退出后 procNotFound。`outputs/validation/m4-2026-11-09/standalone-ui-release.md`，截图在本次 CUA 工具输出中 |
| 实际 VST3 总线与块长 | 1→1／1→2／2→2，各配辅助输入 0／1／2；同实例 48／96 kHz reprepare；0／1／17／64／128 帧；独立输入通道值检查路由，无辅助信号混入默认主输出。非法 stereo→mono 拒绝并保留原布局 |
| 实际 VST3 双实例 | 单独改变首槽不影响另一实例；分别保存两个不同状态、交叉恢复，实际输出与参数相符 |
| 桌面四配置完整回归 | Debug／Release／ASan＋UBSan／TSan，各 26/26 CTest，输入无漂移。格式组现含 3 个实际 VST3 用例；`outputs/validation/m4-2026-11-09/format-final/verification.json` |
| 首次 AU 安装 | 用户明确回复“允许新装 AU 并运行 auval”。只在目标不存在时原子发布，拒绝覆盖；安装前后所有包文件哈希相等，严格签名、arm64、标识读回通过。`host-ready/installation-receipt.json` |
| 系统 AU 发现与严格验证 | `auval -l` 发现目标，`auval -v aufx Bssl Hnkl -strict` 退出 0，输出 AU VALIDATION SUCCEEDED。`host-ready/current-installation-status.json`、`auval-installed-strict.log` |

以上 `host-ready` 均位于 `outputs/validation/m4-2026-11-09/host-ready/`。本轮未修改生产 DSP 或适配器行为，因此保留此前未变核心输入的四配置证据；新增格式测试运行当前完整桌面矩阵。不能把格式通过写成 Cubase 通过。

## 安装后的实际状态

用户插件路径现在存在：`/Users/fc/Library/Audio/Plug-Ins/Components/BESSEL Development.component`，版本 0.1.0，AUv2 类型／子类型／厂商为 aufx／Bssl／Hnkl。二进制 SHA256：`8740cac061384d9897cdebedd0434cde828573e7e420e71b17ab513c5a90276a`。来源是已验证 Release 暂存包；没有安装 VST3，没有覆盖其他 AU。

第一次紧接复制的 auval 退出 2，报告没有找到组件，尚未进入插件测试。保留原失败日志，不称其通过。随后不实例化插件的 `auval -l` 已发现同一路径；有新发现证据后运行严格验证，通过。没有删除缓存、重启注册服务或修改安全设置。期间一个 `-a` 列表探针启动后，根据工具帮助发现它可能实例化其他组件，已中断本轮进程，改用 `-l`；该中断不作为验证结果。

安装脚本拒绝任何已有目标，不能用于原样重跑。恢复时先读回 `installation-receipt.json` 并比较已安装包；后续重新构建不自动覆盖该副本。回滚仅可针对本轮新建且仍完全匹配清单的包，不能删除后来修改或替换的内容。

## Logic 的具体待执行项

本机已知 Logic 11.2／build 6306，尚未启动。单独请求启动 Logic 做全新工程的离线导出／自动化／重开恢复授权，因为 Logic 可能初始化默认音频设备。授权未返回前不启动。已安装 AU 和 auval 的授权不扩大为播放或监听授权。

输入与参考共 12 个 WAV：48／96 kHz，双声道一秒常量 0.25，以及左右错位、不同极性的脉冲；独立 Python struct 编码。对应 unity／half 参考与文件 SHA256 已保存。先关闭归一化、额外效果、自动淡入淡出与尾音追加，以首槽 unity=0.53125／half=0.515625 导出，按预先规定的 1e-6 误差比较；实际宿主导出范围与补偿另行记录。

只有目标宿主中的导出、保存／重开、自动化和对齐证据齐备，才能判断相应宿主验收。Cubase 尚无实际环境；本轮 auval 不代替 Logic、Cubase 或物理声卡结果。
