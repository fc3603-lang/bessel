# M4 macOS 薄适配实施设计

依据：已选定的独立 C++ 核心＋JUCE 路线、Logic AU／Cubase VST3 宿主顺序及既有 M4 路线图。用户连续要求推进直至额度，不重复开启方案审批；以下为实现者的可逆工程选择，不冒称已获发布标识／商业许可／设备测试授权。M3 已独立复审及四配置验证，基线85文件另存 .superpowers/m4/baseline-source。

## 意图与范围

首轮 macOS arm64 同核 AUv2、VST3 和默认设备关闭的 Standalone。先建立独立核心与宿主之间的总线、参数、时钟、状态和生命周期适配；实际支持 Utility Gain／Bypass，使用测试延迟做离线验证但不加入产品模块菜单。不等待 M7 编辑器；首轮插件无自定义编辑器，宿主可以显示固定 Host Slot 参数。

本轮在 build 隔离目录构建、离线调用处理器及格式接口。Logic 11.2 已通过 plist 确认，本机未找到 Cubase；插件安装／扫描、真实 DAW 操作及设备测试另需具体授权和环境，缺少这些证据不能标 M4 整体放行。依赖获取为公开源码下载，不购买／注册账号／签商业协议／发布产品。

## 方案与工程决定

沿用 JUCE 薄适配；不将 Rig、DSP 或持久化改写为 JUCE 专属模型。自行实现 AU/VST3 wrappers 会重复成熟格式代码，不采用；JUCE 默认 Standalone wrapper 会自动初始化设备，与默认设备关闭要求不符，改用自定义 JUCE application。独立核心的宿主值入口与总线／时钟契约不依赖 JUCE，可在既有四配置验证。

依赖固定 JUCE 9.0.5、提交 d60b7a78030661574a615b586d9325ba7a7fa7dd，官方 tar SHA256 8237b2976871982eb9107fd67b576d95bf02355d99540a0127c4e7c001ecd9f5。下载源与实测版本、LICENSE.md、JUCE.spdx.json 及所含 VST3 SDK3.8.0 MIT 许可留存。JUCE 模块为 AGPLv3／商业双许可，当前仅私有开发验证；外部分发许可选择尚未确认，不自动改 BESSEL 许可。CMake 默认不取网络，桌面构建显式给出已验证源码目录，核心构建保留标准库路径。

开发标识：company HANKEL DSP、product BESSEL Development、AU manufacturer Hnkl／plugin Bssl、Bundle ID com.hankeldsp.bessel.development，版本0.1.0。这些用于隔离开发，发布前独立锁定；不声称商标或 AU code 已注册。macOS部署目标先14.0，仅验证当前26.2 arm64；无Windows兼容声明。

## 宿主实时值与核心接口

保留所有非实时命令／回执。另增 POD HostValueEvent{slot,normalizedValue}，只表示现有Host Slot的宿主自动化值，在当前块边界、图提交之后应用；不在实时回调绑定／释放目标。PreparedControl::applyHostValue 返回 applied/unbound/rejected：未占用槽无声音作用，有效或粘性无效已占槽更新记忆值，越界／非有限／revision耗尽拒绝。既有 Host 优先及 Stomp 规则沿用。此音频入口不产生非实时ticket，也不修改lastSequence；以实际generation/controlRevision观察。

RealtimeEngine::process 增加尾随可选HostValueEvent span，默认不影响现有调用。RealtimeOptions追加maxHostEvents=256，每块仅处理上限内事件，超额计invalidEvents。新增audioApplied()仅供同一音频线程在process后读取POD requestId/generation/controlRevision/latencyFrames/tailFrames，不加锁不复制字符串；非实时继续用readApplied/readDawState。这使适配器可在恢复请求尚未成为活动计划时输出静音，首个实际输出块只属于恢复后的请求。

插件固定128个Host Slot参数，ID bessel.host.000…127、versionHint1，normalized[0,1]。setValue只更新预分配原子值／版本，不分配、不持锁。音频块扫描有限数组、发送变更槽；JUCE实际参数粒度先按块边界，不宣称宿主样本精确。manual/Scene UI控制仍使用非实时事务。首轮默认Input→Gain→Output，slot0绑定Gain；不把128当永久产品上限。

## 总线与时钟

支持main mono→mono、mono→stereo、stereo→stereo；stereo→mono及超过2声道拒绝。可选mono/stereo辅助输入与main分开，明确映射main到逻辑0/1、aux到2/3，缺失输入为静音；多余逻辑端点不可自动猜连。mono→stereo在Rig中使用显式转换节点。总线映射只借用指针，process期间不分配；原地处理不能在读取输入前清输出。

宿主tempo/transport优先，缺失或非法tempo保持最近有效值／120默认，样本位置跳转使用宿主给定位置；没有宿主时使用内部时钟，外部同步时Tap不覆盖。零帧不推进时间，位置溢出饱和。时钟可观察的context测试不冒充时间类DSP或宿主采样精度。

## 状态与生命周期

JUCE处理器在prepareToPlay以实际sampleRate/blockSize构造固定spec engine。setStateInformation在非实时侧严格解码并保留请求数据，prepare时同步准备首次计划；运行期间restore使用同一engine/service请求并用audioApplied的requestId静音门保护首块。无编辑器也能恢复。无效状态保留当前有效图／原始错误，不能先应用默认音色再恢复。

getStateInformation使用完整readDawState；Preparing时保存已提交状态，草稿单独附带。适配chunk带版本、checksum、配置/已应用状态的显式种类及128槽值；没有音频发布时保存配置种类，不伪造已应用generation。已占用槽值来自同一core frame，无占用参数值仅为宿主参数记忆。恢复后显式更新宿主参数原子值，防止旧缓存覆盖保存值；之后新宿主自动化优先。

releaseResources/重prepare由宿主先停止并join该processor回调；serviceclose、engineStop、finishShutdown均非实时。process中不创建/销毁engine、计划或chunk，不能以shared_ptr在音频线程最后释放大型对象。无效块安全静音；Prepare/Restore异常留下可诊断状态，不穿过宿主C边界。

延迟首轮默认Rig为0。测试延迟计划在非实时准备后报告JUCE latency，生命周期变化只在宿主允许重配置时采用；固定延迟/尾音/无缝资格留后续。不得静默激活超出已声明宿主延迟的候选。

## Standalone 与验证

自定义application启动时设备关闭，界面只呈现实际状态和显式启用设备的操作；默认启动不调用设备initialise/open/start。关闭先停/移除回调再释放processor。离线测试可调用同一processor而无需设备。设备状态机的模拟后端仅验证状态转换，不代表实际声卡通过。

验证顺序：核心Host值与RT探针→总线/时钟契约→实际JUCE处理器的无编辑器恢复/自动化/首块/变规格/失败保持→独立AU/VST3/Standalone构建及身份核验→可在隔离目录完成的格式离线调用/状态往返→真实宿主和设备另列未验证。保存命令/退出码/源码及依赖哈希/输入输出，不以编译或mock成功代替实际音频。
