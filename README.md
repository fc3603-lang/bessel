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

当前 AU 已安装并通过严格 auval。新增初始化前 mono 状态恢复修复；桌面四配置各 26/26，原生 AU 四配置通过。当前包实际 Logic mono 96 kHz 及有限起点 Read 自动化逐样本通过，详见 [AU 布局与 Logic 续验](docs/validation/2026-11-09-m4-au-layout-results.md)。此前 48／96 kHz 工程恢复、脉冲、96 kHz 连续导出及双实例证据见 [Logic 实测续记](docs/validation/2026-11-09-m4-logic-results.md)。48 kHz 连续导出仍有首块静音，系统 Apple AU 也能复现；aux、非零宿主补偿、Cubase 和物理实时仍待验，M4 未放行。

当前没有真实 Amp／Cab 或正式插件编辑器；浏览器中的调音、电平及模块参数仍为交互演示，尚未连接 C++ 核心。离线检查不代表无缝切换或设备实时性能通过。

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
