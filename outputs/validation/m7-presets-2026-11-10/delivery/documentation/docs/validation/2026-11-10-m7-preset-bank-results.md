# M7 原生120位置预设库

本切片承接模型／IR选择，在原生面板接入显式文件夹库、Save、Save As及三页各40位置。最终五配置桌面矩阵、修复后的真实窗口操作及四配置原生AU进程内离线检查已通过。完整M7与实际设备／DAW验收未放行。

使用及API见[预设库入口](preset-bank-entrypoints.md)。首片只支持Input→Gain→可选NAM→可选Cab→Output及固定Host Slot001。库位置／绑定不写HostState，不自动安装插件或启动设备。

## 行为与约束

不可变blob＋原子索引提交，跨进程库锁及每位置revision／内容哈希token。Save As对占用位置要求明确覆盖；不同位置并发更新合并，同位置旧token拒绝，包括同内容重存后的ABA。坏索引／坏blob不能当空库；`bank.readback`表示可能已经提交，必须刷新后判断，不能盲目重试。

OFF保存当前配置和请求Gain；已准备时保存一次一致DAW帧，未应用Gain／图明确busy。Save As保存打开时的声音，确认不重新捕获后来的宿主变化；句柄为不透明不可变对象，验证处理器实例归属。磁盘保存成功不意味着新声音被绑定到旧快照；普通已绑定Save仍推进自身token，避免下一次自己冲突。

载入使用既有受保护状态恢复：早于请求但尚未消费的Gain3由所存Gain2替换，后来的Gain4保持优先。对应ticket及generation实际应用后才切换当前位置。生命周期取消未应用的原生载入，只回退由该载入拥有的缓存；外部宿主恢复语义保持原样。该路径可能暂时静音，不承诺M6无缝切换。

## 实际证据

证据根目录为`outputs/validation/m7-presets-2026-11-10/`；`.superpowers/m7-preset-bank/`保留RED／GREEN、审查、源码预像及失败记录。当前源码无Git元数据；`delivery/source-manifest.json`和`implementation.diff`关联最终变动，不能使用历史备份提交代表本轮版本。

- 存储20例覆盖120边界、名字UTF-8预算、两子进程竞争、stale／ABA、结构损坏、六种提交前失败注入、FIFO不阻塞及revision耗尽。先运行未实现stub的RED，后通过根工程`core_preset_bank`。提交后读回失败的歧义单列，不承诺回滚。
- Save As原先丢弃打开时快照，由独立UI审查发现；回归证明原实现保存了后来的Gain3，修复后保存原Gain2／原图，当前声音保持3且不错误绑定新位置。
- 后续审查发现公开快照字段允许修改有效载荷并重算摘要，且跨实例句柄能写入。两项真实运行RED均失败；改为公开头仅前置声明、私有const载荷及保留的私有authority键。编译期公共构造／复制／字段访问限制与运行期跨实例拒绝共同约束原缺陷，最终独立审查未发现新阻断问题。此为正常C++接口不变量，不是任意内存破坏防护。
- 新增真实素材预设库回归：经原生保存API写041，磁盘载荷／名称／token读回，新处理器从Gain3恢复Gain2，分别覆盖OFF载入后prepare及已准备离线载入。2049帧双声道、首个真实输入块在内，与原样NAM＋直接Cab卷积最大误差均为0，阈值1e-5；显式128帧静音pre-roll。WAV工具共享，不能称为独立格式解析证据。
- 编辑器8例、真实表单6例。无显示环境下直接构造AlertWindow曾空指针崩溃；ASan栈定位JUCE monitor查询后，增加无显示保护，表单行为独立验证。实际原生窗口候选曾写入041后弹窗未隐藏；补隐藏操作后，最终Release实际Save As001／041／120均回到主窗口，复测通过。
- 真实素材回归初次完整构建缺少`unistd.h`中的`mkdtemp`声明，Release／ASan均编译失败；保留`final-matrix/`失败日志。补头文件后专项构建和音频回归exit0，新的`verified-matrix/`为后续验收入口。

最终矩阵：NAM Debug／Release／ASan＋UBSan／TSan各37/37，默认NAM关闭Release为34/34，均无跳过且`sourceDrift=[]`。命令日志哈希全部读回一致；完整LastTest日志未发现sanitizer、runtime error或JUCE断言。最终预设组含真实素材时22例、通用构建20例。日志副本及汇总在`delivery/test-logs/`与`verification-summary.json`。前一轮资产选择器的34/34不计作预设库证据。

2026-11-11解锁后，最终Release真实窗口验证：Gain3载入041恢复原Gain2；Save As001保存并关闭弹窗；Save更新Gain4后改变为3，再载入001恢复4；不勾Replace保护041，实际读回仍为原名称／Gain2；明确勾选覆盖后041变为新名称／Gain5，并重新载入确认；三个40位置菜单均可导航，空120进入Save Here且不清空当前声音，Cancel保持041／Gain5；120保存中文名称“末位 120”及Gain5；退出后新进程先为Gain1／无库绑定，重新选库载入120恢复中文名称和Gain5。全程No audio callback／audio off，最终预览保留供查看。AX／菜单截图在CUA记录，动作及包／库文件哈希在`ui-final/observation.json`。

Cmd-Q在模态窗口打开时没有退出；以Escape取消后关闭主窗口，再启动新实例。未据此宣称“带打开模态窗口强制销毁”已验收；组件层生命周期检查与上述原生正常关闭分别记录。

本轮AU检查命令`python3 .superpowers/m7-preset-bank/run-native-au.py`此前因自动审批额度上限未执行；2026-11-11恢复后经原有沙箱例外流程补跑，四配置均exit0，组件哈希前后不变，日志无sanitizer／runtime error／JUCE断言。证据为`native-au/results.json`及四份日志，已更新`delivery/verification-summary.json`。该结果绑定预设库冻结源码，不代替后来模块选择切片的新版本验收。

素材为用户授权的Deluxe Reverb NAM及Mesa Cab IR；原始文件与项目副本哈希一致。`protected-input-readback.json`显示已安装AU与既有安装回执逐文件一致；此读回不等于新功能已安装。实际启动使用严格签名的系统临时stage，Release为`/private/tmp/bessel-presets-final-release-20261110/BESSEL Development.app`，避免FileProvider归档副本的资源属性／可执行模式问题。

## 未验范围

本轮原生AU四配置离线检查已补齐；实际DAW工程恢复、真实DI／实琴听音、设备实时性能、无缝切换、资源重定位和完整图编辑未由本轮放行。没有启动声卡、扬声器、DAW或传输，没有更新安装目录、发布或上传素材。
