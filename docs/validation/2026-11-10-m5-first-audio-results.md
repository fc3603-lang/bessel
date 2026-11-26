# M5 首个真实模型与 Cab 离线链

2026-11-10，Asia/Shanghai。本轮承接用户继续开发，并使用用户提供且授权全部用途的实际 NAM／IR。**这是 M5 的核心与离线切片，不是完整 M5/M4/M7 放行。** 未启动扬声器、声卡、DAW或实时监听，未更新系统插件安装，未上传素材／源码。

## 当前实现

- 标准库 Cab：首64 taps直接卷积，后续64/128 FFT分区；零额外算法延迟，最长65536帧，tail=长度−1，mono/stereo独立状态，拒绝空／非有限／错误规格，无归一化或重采样。
- 内存 WAV 解码支持 little-endian RIFF mono/stereo PCM16/24/32与float32；Extensible/RF64/压缩尚不支持。资产实际消费的同一份bytes先做SHA，再解码；每文件16MiB、总64MiB。准备后不依赖路径继续存在。
- 可选 NAM：锁定 Core0.6.0、Eigen及 bundled JSON；默认标准库核心仍不消费这些依赖。配置不联网。LSTM 精确预热快照 reset 采用生成兼容层；原始依赖目录保持不变。实际用户模型的完整档 WaveNet 使用已有预热缓存 reset，无新算法重写。
- `RigService`、桌面processor预检统一调用带资产准备的编译入口；失败不发布。图编译在任何工厂执行前累计 Cab/NAM 私有状态估计，防止长IR多节点绕过缓冲预算。后端没有虚构的 Tone Stack 参数。
- `bessel_model_render` 离线命令通过真实引擎处理，保存输入／模型／IR／输出hash和实际延迟／尾长。WAV和报告在各自同卷私有目录完成及读回后，以不可替换hard-link发布；竞争文件不覆盖。报告发布失败时保留已发布的新WAV并返回错误，不尝试删除可能被并发替换的路径。

## 实际授权素材

| 文件 | SHA256 | 已观察规格 |
|---|---|---|
| Deluxe Reverb.nam | `2d2d744516dc0197737a2c5001010429692d4cb20d72b08264781de626fcf4ca` | NAM0.7.0 SlimmableContainer，48k，固定完整档WaveNet；不实时切换低档 |
| Mesa_OS_4x12_57_m160.wav | `50656f74a3f67aed28ff01912d0eb8bb66f3b8b769f7b56f6fbce04dd2096182` | 48k mono float32，9056帧 |

工作副本位于 `assets/local/2026-11-10/`，原始来源为桌面 `test amp and cab`。用户明确“允许一切用途”的记录、源路径和hash在同目录manifest；没有按文件名推断设备型号或录制链。权重和素材没有发往任何外部服务。

## 独立音频对照

参考进程链接原样完整NAM源，包括Container默认最后完整档选择，不链接BESSEL核心或reset补丁。Cab参考是另一个仅链接WAV工具的直接double卷积程序；不调用分区卷积。共享文件I/O不是独立的WAV格式验收，WAV解码另有手编码格式负例。

20,033帧48k mono确定激励（前4096帧合成扫频混合，后续零输入）结果：

| 场景 | 实际结果 |
|---|---|
| 单Amp vs 原样NAM完整Container | maxAbsError=0 |
| 单Amp→实际Cab，BESSEL31帧／参考128帧 | maxAbsError=0 |
| Split→两套Amp/Cab，第二支输入乘0.5，再合流 | 相对两个独立NAM参考＋直接卷积＋literal float合流，maxAbsError=0 |
| 保存状态、实际写读、恢复后改用非均匀块 | maxAbsError=2.38419e−7，低于WaveNet变块阈值1e−5 |
| 原进程保存并退出，新进程读取真实双路状态，从头渲染非均匀块 | 20,033帧 maxAbsError=2.38419e−7；新进程消费的状态SHA匹配，回调new/delete均0 |
| 稳定链中提交错误asset hash | request拒绝，generation/ticket不变；随后完整输出与同历史control逐位相同 |
| 双路工具每次真实回调 | new/delete计数均0 |

证据：`outputs/validation/m5-2026-11-10/*comparison.json`、`crossprocess-long/result.json` 和 `.superpowers/m5-first-audio/user-chain-result.json`。原始状态及新进程WAV保存在 `crossprocess-long/`。注册的 `user_amp_cab_chain` 另用1025帧每配置回归，不能把它写成重复运行20,033帧用例。状态恢复重建的是图／控制／素材，从头渲染；不保存连续DSP历史。所有输入是确定合成激励，尚非实琴DI／本人听音。

## 测试与审查

已有 RED→GREEN：Cab未实现、资产未实现、LSTM未实现、WaveNet未实现、RigService未使用资产工厂、CLI未实现、大IR预算绕过，以及FIFO确定同步的输出覆盖竞态。原始失败日志保存在 `.superpowers/m5-first-audio/`。

独立审查的预算、防覆盖、素材测试可移植性均已修复；显式要求素材验收而关闭NAM／BUILD_TESTING的两项负例配置均按预期失败。普通NAM构建默认关闭用户素材验收，缺少本机文件的环境可运行通用工程测试；本轮真实素材矩阵显式打开，缺素材会配置失败，不全跳过。

补齐真实素材跨进程恢复后的最终冻结矩阵已经完成：

| 配置／范围 | 实际结果 | 证据目录（均在 outputs/validation/m5-2026-11-10/） |
|---|---|---|
| 实际素材 Amp Debug／Release／ASan＋UBSan／TSan | 各27/27，无跳过，sourceDrift=[] | amp-matrix-complete |
| 默认标准库 core-debug | 24/24，原型 routing／tempo 通过，sourceDrift=[] | default-core-final |
| NAM Release、私有素材验收 OFF，路径故意指向不存在文件 | 25/25 | portable-nam-off |
| 新 NAM 桌面 Release | 33/33，sourceDrift=[] | desktop-amp-complete |
| 新暂存 AU 进程内 smoke／recovery | exit0，产物hash前后不变，无设备／DAW | desktop-amp-complete/native-au-result.json |
| 显式素材验收 ON，但 NAM OFF／BUILD_TESTING OFF | 两项均按预期配置失败 | config-guards |

完整 LastTest 和 AU 日志未发现 sanitizer、runtime error、JUCE assertion 或竞态诊断；命令日志hash读回匹配。`user_amp_cab_chain` 在全部四配置与桌面构建中实际执行新进程恢复；初轮结果仍保留在 `amp-matrix-final/` 与 `desktop-amp-release/`。增量仅为两份实际素材测试，默认核心与素材OFF构建不消费它们，其较早通过结果继续有效。汇总与完整测试日志副本在 `delivery/`。

独立静态复审未发现限定切片的剩余已确认阻断项；测试增量另经只读复审，记录在 `.superpowers/m5-first-audio/review-core.md`、`crossprocess-review.md`。这些审查不代替执行结果。桌面及 AU 适配回归仍以原有 Utility 图为主，不代表真实 NAM 已在 DAW 加载验收。原始素材和已安装AU的hash均与此前记录一致，见 `unchanged-inputs.json`。

代码身份以当前源码hash和baseline差异为准，此目录无Git元数据，不借用历史备份提交。初始只保存了部分文件的baseline原文，未保存的旧文件仅能做历史hash差异及当前源码归档，不伪造完整Git diff。

## 资源观察与试听

本机 Apple M1 Max／32GiB、arm64 Darwin25.2.0，Release 单声道48k／128帧，真实完整档 NAM＋实际 Cab，对同一2秒合成拨弦顺序运行三次：端到端墙钟0.1634／0.1667／0.1631秒，user CPU各0.15秒，峰值RSS 12,189,696／12,009,472／11,042,816 bytes，三个输出hash完全一致。包含准备、预热和文件I/O；这是固定负载离线观察，不是回调deadline／dropout、双路重叠峰值或硬件预算验收。命令、退出码、环境及原始 time -l 日志在 `resource-observation-measured/`。首次沙箱测量中渲染完成，但计时包装器因系统计时读取受限返回1，单列保留，不算通过。

试听文件 `listen/Deluxe-Mesa-synthetic-preview.wav` 仅在完整模型链之后乘0.256884，使峰值0.5；原始float输出峰值1.9464，完整保存在 `listen/Deluxe-Mesa-synthetic-raw.wav`。此补偿不改变模型、IR或数值对照结果。输入为合成激励，状态为“未听”；没有自动播放。输入生成公式、hash与试听补偿记录分别在 `inputs/manifest.json`、`listen/preview-manifest.json`。

## 入口

NAM依赖须预先stage，精确目录／hash见 `third_party/nam.lock.json`。配置不会自动下载：

```sh
python3 tools/dependencies/stage-nam.py --nam-archive NAM.tar.gz --eigen-archive Eigen.tar.gz --destination build/dependencies
python3 tools/validation/verify-core.py --output outputs/validation/NEW-RUN --presets amp-debug amp-release amp-asan amp-tsan --user-assets
build/amp-release/bin/bessel_model_render --amp 'assets/local/2026-11-10/Deluxe Reverb.nam' --ir 'assets/local/2026-11-10/Mesa_OS_4x12_57_m160.wav' --input INPUT.wav --output NEW-OUTPUT.wav --report NEW-REPORT.json --block-size 128
```

上游精确来源：[NAM Core](https://github.com/sdatkinson/NeuralAmpModelerCore/tree/0b3d3c97b0859a3a8c92a8628c4dd89a25eb5842)、[Eigen](https://gitlab.com/libeigen/eigen/-/tree/bc3b39870ecb690a623a3f49149a358b95c5781d)。NAM MIT、JSON MIT及Eigen notices保留在 `third_party/notices/`。JUCE现有许可／分发决定不因M5改变。

## 未验项

真实DI、本人音质评价、声卡实时deadline／dropout、目标硬件预算、完整效果器切换与尾音、DAW对新资产的实际恢复均未放行。实际模型仅48k，本轮不做重采样；不把此固定WaveNet配置支持说成全部NAM文件支持。正式编辑器目前仍是M7第一项Gain面板，模型／IR选择、完整图编辑与Amp/Cab参数面板尚待接入。M4原有48k连续导出、非零宿主补偿及Cubase缺口保留。
