# BESSEL

**HANKEL DSP** · *Amp Modeling & Multi-Effects*

面向吉他与贝斯演奏、录音和现场使用的综合效果器。计划交付 AU（Logic Pro）、VST3（Cubase）与 Standalone，后续扩展硬件；采用独立音频核心＋JUCE 桌面适配。

## 当前进展

最终目标与分步计划见 [产品目标路线图](docs/design/2026-11-19-product-target-roadmap.md)，每步的范围、验收状态和证据见 [分区域开发细则](docs/development-rules.md) 与 [验收矩阵](docs/validation/acceptance-matrix.md)，逐轮记录在 `docs/validation/`。需要实机（Logic、Cubase、声卡、实琴听音）的项目在各记录里单独标为待本人验证。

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

命名由用户确认；商标、域名和账号可用性未完成核验。
