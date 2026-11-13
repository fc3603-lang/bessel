# BESSEL

**HANKEL DSP** · *Amp Modeling & Multi-Effects*

面向吉他与贝斯演奏、录音和现场使用的综合效果器。计划交付 AU（Logic Pro）、VST3（Cubase）与 Standalone，后续扩展硬件；采用独立音频核心＋JUCE 桌面适配。

## 当前进展

已完成顶层设计与可点击界面原型：四路 IN/OUT、无交叉走线、模块对调、Tap Tempo、Chromatic Tuner／MIDI Control Map／Global Setup 弹窗、120 个 Preset 位置及浏览器保存、增益和模拟电平、紧凑链条及底部参数区。

已建立 M0／M1 的独立 C++20 离线核心：图验证与执行、Gain／Split／Merge、显式声道转换、人工延迟与补偿、可变块处理，以及 WAV 生成／渲染／比较工具。基础参考测试与实际命令见 [音频入口](docs/validation/audio-entrypoints.md) 和 [本轮验收记录](docs/validation/2026-11-06-m0-m1-results.md)。

M2 新增独立的 RealtimeEngine／RigService：后台准备、块边界提交、取消及旧计划退役，使用有界仓库和按 generation 投递的参数 mailbox。接口和停止顺序见 [并发入口](docs/validation/realtime-entrypoints.md)，实际验证见 [M2 验收记录](docs/validation/2026-11-07-m2-results.md)。

M3 新增参数范围与平滑、Scene／踏板接管／Host Slot 所有权、宏和临时 Stomp，以及 Rig／DAW 两种状态保存。新路由提交迁移最新兼容控制值；状态可跨进程恢复并比较实际音频。接口见 [控制与状态入口](docs/validation/control-state-entrypoints.md)，验证见 [M3 记录](docs/validation/2026-11-08-m3-results.md)。当前用 Utility Gain／Bypass 验证这些契约。

M4 已建立实际 AUv2／VST3／自定义 Standalone 开发产物，使用锁定 JUCE 与现有核心。实际处理器、AU 和 VST3 离线恢复已有验证，独立版默认关闭设备。构建、状态与线程契约见 [桌面入口](docs/validation/desktop-entrypoints.md)，本轮范围与待验项见 [M4 记录](docs/validation/2026-11-08-m4-results.md)。Logic／Cubase 工程验收及物理声卡仍待验证，M4 整阶段尚未放行。

2026-11-09 已补齐 Release 独立版实际界面复查，并按明确授权首次安装开发 AU，严格 auval 通过；实际 VST3 增补总线／可变块／双实例验证。当前安装状态与后续权限见 [宿主前置续记](docs/validation/2026-11-09-m4-host-preflight.md)。

当前 AU 已安装并通过严格 auval。新增初始化前 mono 状态恢复修复；桌面四配置各 26/26，原生 AU 四配置通过。当前包实际 Logic mono 96 kHz 及有限起点 Read 自动化逐样本通过，详见 [AU 布局与 Logic 续验](docs/validation/2026-11-09-m4-au-layout-results.md)。此前 48／96 kHz 工程恢复、脉冲、96 kHz 连续导出及双实例证据见 [Logic 实测续记](docs/validation/2026-11-09-m4-logic-results.md)。48 kHz 连续导出仍有首块静音，系统 Apple AU 也能复现；实际 aux 首次及保存重开已逐样本通过（见 [侧链续验](docs/validation/2026-11-09-m4-logic-aux-results.md)）；非零宿主补偿、Cubase 和物理实时仍待验，M4 未放行。

2026-11-10 开始交付 M7 首个正式编辑器切片：沿用原型的品牌栏、四行网格及底部参数区，AU／VST3／Standalone 共用 JUCE 面板；默认 Input→Utility Gain→Output 的旋钮通过既有宿主参数控制核心，主输入／输出峰值与 RMS 来自真实处理块。设备默认关闭，尚未接入的功能明确标注。具体验证状态见 [首个编辑器记录](docs/validation/2026-11-10-m7-first-editor-results.md)。M4 剩余宿主／设备待验项保持。

2026-11-10 已接入 M5 首个真实 Amp／Cab 离线链：可选锁定 NAM 后端、标准库分区卷积、哈希资产准备及双路保存恢复。用户提供的 Deluxe Reverb NAM 完整档与 Mesa Cab IR 已与独立原版 NAM／直接卷积逐样本对照，结果及可运行命令见 [M5 验收记录](docs/validation/2026-11-10-m5-first-audio-results.md)。普通核心默认不依赖 NAM，真实素材验收须显式开启。

原生120位置预设库已接入显式Library、Save／Save As和载入，保存打开对话框时的声音并拒绝旧token覆盖；使用见[预设库入口](docs/validation/preset-bank-entrypoints.md)。五配置矩阵、真实窗口保存／载入／覆盖／新进程恢复及补跑的AU四配置均通过，见[预设库验收记录](docs/validation/2026-11-10-m7-preset-bank-results.md)。

2026-11-11模块选择已接上原稿交互：点击真实Gain／NAM／Cab按钮切换下方详情，支持Tab／Space／Return，移除后安全回退。四种NAM配置各37/37、默认34/34、AU四配置及真实窗口通过，范围与限制见[模块详情记录](docs/validation/2026-11-11-m7-module-inspector-results.md)。任意图编辑、真实设备／DAW和完整M7仍待后续。

2026-11-11 桌面层改为由信号图驱动：处理器和编辑器不再识别固定的 Gain→NAM→Cab 链，而是从 RigDocument 读取模块、顺序、连线和格位；对调、移动、移除、插入是按实例 ID 寻址的通用命令，编辑器支持拖放对调和拖到空格移动。真实 NAM／IR 的两种顺序分别与独立参考逐样本一致。范围、证据和限制见[通用信号图记录](docs/validation/2026-11-11-m7-generic-graph-results.md)；无交叉走线、空格添加菜单、Split／Merge 界面和撤销重做仍待后续。

2026-11-12 新增首批无素材的真实效果：噪声门、三段 EQ、数字延迟，各带旁路；模块参数走通用的手动控制通道，编辑器点击空格可添加模块，选中后自动生成参数旋钮。规格、参考测试与限制见[效果与参数记录](docs/validation/2026-11-12-effects-and-parameters-results.md)；尚未做听音评价。同日第二批加入压缩、过载、合唱和房间混响，共七种效果；模块参数可在编辑器里分配到宿主自动化槽，见[宿主自动化记录](docs/validation/2026-11-12-host-automation-results.md)，尚未在 DAW 中实测。

2026-11-12 首次在 Logic Pro 中由本人试用并按反馈修正（NAM 模型与 IR 的加载、任意工程采样率、AMP／CAB 旁路、拖动即重排、工程保存重开），见[首次 Logic 反馈记录](docs/validation/2026-11-12-first-logic-feedback-results.md)。之后加入：[并联路由](docs/validation/2026-11-12-parallel-routing-results.md)（Split／Merge 分叉点与两路电平）、[链路编辑的撤销／重做](docs/validation/2026-11-12-undo-redo-results.md)、[三个过载单块模型](docs/validation/2026-11-12-drive-models-results.md)[颤音、移相、镶边](docs/validation/2026-11-13-modulation-effects-results.md)（效果类型共十三种）[调音表](docs/validation/2026-11-13-tuner-results.md)，以及[宿主不送音频时也能应用编辑、宿主里显示真实参数名](docs/validation/2026-11-13-idle-apply-and-host-names-results.md)、[延迟跟随宿主速度](docs/validation/2026-11-13-delay-tempo-sync-results.md)、[四个 Scene](docs/validation/2026-11-13-scenes-results.md)（各自记开关和旋钮）。2026-11-14 按第二轮 Logic 反馈，[输入／输出电平移入 IN／OUT 圆圈并改为分贝、Drive 型号在参数栏里选、Replace 菜单改为平铺](docs/validation/2026-11-14-levels-drive-models-replace-results.md)。并联路由之后的这些功能只有离线测试，尚未在 Logic 中试用或听音。

正式编辑器已接入模型／IR选择与移除，显示真实文件名及规范串行链，后台准备失败保留旧音色。真实窗口及独立音频对照已验证，四桌面配置各34/34，见 [模型／IR面板记录](docs/validation/2026-11-10-m7-editor-assets-results.md)。完整图编辑、120位置Preset、Tuner、MIDI和Tap仍待接入。浏览器原型继续独立保留；本轮未替换已安装AU，实琴听音与实时性能未放行。

![BESSEL 界面原型](docs/prototypes/images/bessel-main.png)

## 入口

- [AGENTS.md](AGENTS.md) 与 [开发技能](.agents/skills/bessel-development/SKILL.md)
- [顶层设计](docs/design/2026-11-04-bessel-platform-design.md)
- [核心契约](docs/design/2026-11-04-bessel-core-contracts-design.md)
- [工作流与网格](docs/design/2026-11-04-bessel-workflows-design.md)
- [控制栏与参数区](docs/design/2026-11-06-bessel-performance-shell-design.md)
- [音频核心与产品开发顺序、分阶段验收计划](docs/superpowers/plans/2026-11-06-bessel-audio-development-plan.md)
- [原型及验证说明](docs/prototypes/README.md)
- [验收矩阵](docs/validation/acceptance-matrix.md)
- [离线音频构建与渲染入口](docs/validation/audio-entrypoints.md)
- [并发准备、参数投递与停止顺序](docs/validation/realtime-entrypoints.md)
- [Scene、控制所有权、预设保存与 DAW 恢复](docs/validation/control-state-entrypoints.md)
- [桌面构建、隔离格式与默认关闭设备的独立版](docs/validation/desktop-entrypoints.md)
- [真实 NAM／Cab 的依赖、资产及离线渲染](docs/validation/2026-11-10-m5-first-audio-results.md)

## 运行与检查

在项目根目录构建并验证离线核心：

```sh
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug --no-tests=error --output-on-failure
```

运行 `python3 tools/validation/verify-core.py` 可依次验证 Debug、Release、ASan＋UBSan、TSan，保存环境、日志和源码哈希；不会访问声卡或安装插件。离线 WAV 示例见 [音频入口](docs/validation/audio-entrypoints.md)。

界面原型可直接用浏览器打开 `docs/prototypes/bessel-playground.html`，无需联网或安装依赖。浏览器数据只保存在当前浏览器。

使用 Node.js 运行原型检查：

```sh
node docs/prototypes/verify-routing.cjs
node docs/prototypes/verify-tempo.cjs
```

命名由用户确认；商标、域名和账号可用性未完成核验。当前目录没有 Git 元数据，本轮以源码哈希清单绑定验证证据。
