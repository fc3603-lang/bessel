# M0／M1 离线音频入口

此入口对应独立核心的基础图与参考信号验证。没有 JUCE、AU／VST3、Standalone、声卡、真实 Amp 或 Cab；原 HTML 仍是独立的无音频交互原型。

## 构建与检查

在项目根目录执行，需要 C++20 编译器、CMake ≥3.25、make、Python ≥3.9。核心与渲染器无第三方运行库；Node 只用于保留原型检查。依赖说明见 [manifest](../../third_party/manifest.json)。

```sh
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug --no-tests=error --output-on-failure
build/core-debug/bin/bessel_core_tests --list
```

同样的 configure／build／test 入口可选择 core-release、core-asan（ASan＋UBSan）、core-tsan。Sanitizer 配置互相独立，不能用其中一个替代另一个；本阶段没有 M2 的并发提交／退役压力覆盖。

保留命令、输出、退出码、环境与源码哈希的完整本地验证：

```sh
python3 tools/validation/verify-core.py
```

默认依次执行 Debug／Release／ASan＋UBSan／TSan 和两项原型检查。指定 `--presets core-debug core-release` 可缩小配置集合；报告必须保留未运行配置。每轮写入独立的 outputs/validation/core-日期时间/；测试选择为空会失败，构建输入在验证途中改变也会失败。

## 固定输入与实际渲染

以下不访问任何音频设备。输出目录需先创建。

```sh
mkdir -p outputs/example
build/core-debug/bin/bessel_render help
build/core-debug/bin/bessel_render generate --signal impulse --sample-rate 48000 --channels 1 --frames 512 --output outputs/example/impulse.wav
build/core-debug/bin/bessel_render render --rig tests/fixtures/rigs/identity.rig --input outputs/example/impulse.wav --output outputs/example/identity.wav --report outputs/example/identity.json
build/core-debug/bin/bessel_render compare --actual outputs/example/identity.wav --reference outputs/example/impulse.wav --max-error 0.000001
```

工具将 WAV 解码、文件访问、报告格式化放在音频核心外；每次调用均为离线批处理，失败返回非零。输入／输出／报告路径不能冲突，非法 Rig 或文件不会被当成成功音频。

生成器支持 impulse、sine、sweep、silence、noise；规格、种子和生成命令与文件哈希一起记录。输入支持 little-endian RIFF/WAVE 的 PCM16 和 IEEE float32，输出为 float32；1–8 声道，整数采样率 8,000–384,000 Hz，最多 16,777,216 个交错样本，输入文件不超过 512 MiB。RF64、压缩 WAV、PCM24 等尚不支持并明确拒绝。工具整文件加载，是离线验证入口，不能据其内存模式设计实时回调。

noise 使用 uint32 LCG：state=1664525×state+1013904223（mod 2³²），每个交错样本推进一次，样本值为 ((state>>8)/8388608−1)×0.25，默认 seed=1。sine 默认 440 Hz、振幅 0.25；sweep 为 20 Hz 到 min(20000, sampleRate×0.45) 的线性扫频。生成与比较的输入规格、种子均需记录。

`--tail-frames` 显式追加静音输入供渲染尾部，不自动截断／补足。WAV 和 JSON 发布前保存旧字节备份；普通提交失败回滚已发布文件，已覆盖锁定报告、锁定音频和原音频不存在的情况。回滚本身若失败则保留备份并报告恢复路径，该分支尚未故障注入。恢复保证不包含原文件元数据；两文件仍不具备跨文件 crash 原子性、fsync／断电持久性或并发写入安全。该工具行为不替代 M3 的预设安全保存设计。

Rig、CLI 参数／路径及 JSON 字符串必须为合法 UTF-8；损坏编码在发布前拒绝，合法中文、重音字母、emoji 和 JSON 转义可读回。

## 基础图交换格式

`.rig` 是 M1 离线工具的版本化文本格式，**不是 M3 的正式 Preset／DAW state schema**。参数 ID、模块与连接来自核心对象；原型 localStorage 不导入。

```text
bessel-rig 1
rig simple-gain
io 1 1
node input utility.input interface=0
node gain utility.gain gain=0.5
node output utility.output interface=0
connect input:out gain:in
connect gain:out output:in
```

node 支持 channels、interface、gain、mix_a、mix_b、delay、latency、slot；未知／重复字段和版本、非法数值或连接报错。channels 只支持 mono／stereo，转换须显式加入节点。slot 仅为布局元数据；图执行顺序由连接依赖决定。

内置模块：utility.input／output／gain／split／merge／mono_to_stereo／stereo_to_mono／delay／latency。普通单口使用 in／out；Split 输出 a／b，Merge 输入 a／b。Merge 的 mix_a／mix_b 是显式支路线性增益，可为负值；stereo→mono v1 为 (L+R)/2，mono→stereo 为等幅复制，不做自动归一化。

utility.latency 是验证算法补偿的人工延迟；utility.delay 是有意效果时间。它们是机制验证工具，不能据此声称真实 Delay 产品算法、Amp 或 Cab 已完成。

平方算子 test.square 仅为顺序验证扩展；渲染工具必须显式传 `--enable-test-modules`。核心内置注册表不含该算子，后续产品菜单不得列为可用音色模块。

## 处理边界

- prepare／compileRig／loadRig、模块工厂及内存回收仅在非实时侧执行。M1 的 loadRig 是同步、停止处理期间调用的入口；禁止和 process 并发。M2 再实现请求排序、异步准备、块边界提交及非实时退役。
- process 使用预分配缓冲和延迟线；超过 maxBlockFrames 的输入按容量分段，参数事件位置仍相对整个调用。零帧不推进 DSP 时间、不消费事件。
- 输入／输出是调用者持有的 planar float 视图。支持准确原地处理和通道置换；不支持部分偏移重叠。缺少／null 输入为静音，输出指针必须有效；未映射输出清零。
- 输入 NaN／Inf 置零并累计 sanitizedInputSamples；内部非有限输出置零并累计 nonFiniteOutputSamples。CLI 对后者判失败，不把静默替换后的文件当正确结果。
- M1 参数事件即时写入 gain，尚无 M3 的平滑、Scene、所有权和版本机制。事件必须按 sampleOffset 升序且在当前帧范围内；非法事件丢弃并计数，零帧不消费。
- 无效图／资源预算返回含 code、nodeId、portId、message 的诊断；同步 load 失败保留旧计划及历史。无音频路径的输出静音，四组逻辑通道不代表实际宿主／声卡均有四路可用。
- 分配探针仅覆盖测试可截获的 C++ new/delete 路径；源码分层检查和 sanitizer 提供补充证据，不能代替 M2 压力或真实设备 deadline/dropout 测量。

## 结果与未验证范围

本轮实际命令、用例、配置、参考输出及限制见 [M0／M1 验收记录](2026-11-06-m0-m1-results.md)。对应 V01／V02／V03／V08 的基础子集；其余验收行保持待实现，不能把离线核心结果扩展为宿主兼容或音质认可。
