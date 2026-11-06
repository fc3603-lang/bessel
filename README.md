# BESSEL

**HANKEL DSP** · *Amp Modeling & Multi-Effects*

面向吉他与贝斯演奏、录音和现场使用的综合效果器。计划交付 VST3 与 Standalone，后续扩展硬件；采用独立音频核心＋JUCE 桌面适配。

## 当前进展

已完成顶层设计与可点击界面原型：四路 IN/OUT、无交叉走线、模块对调、Tap Tempo、Chromatic Tuner／MIDI Control Map／Global Setup 弹窗、120 个 Preset 位置及浏览器保存、增益和模拟电平、紧凑链条及底部参数区。

当前没有音频核心、VST3 或 Standalone 构建产物；调音、电平及模块参数为交互演示。

![BESSEL 界面原型](docs/prototypes/images/bessel-main.png)

## 入口

- [AGENTS.md](AGENTS.md) 与 [开发技能](.agents/skills/bessel-development/SKILL.md)
- [顶层设计](docs/design/2026-11-04-bessel-platform-design.md)
- [核心契约](docs/design/2026-11-04-bessel-core-contracts-design.md)
- [工作流与网格](docs/design/2026-11-04-bessel-workflows-design.md)
- [控制栏与参数区](docs/design/2026-11-06-bessel-performance-shell-design.md)
- [原型及验证说明](docs/prototypes/README.md)
- [验收矩阵](docs/validation/acceptance-matrix.md)

## 运行与检查

直接用浏览器打开 `docs/prototypes/bessel-playground.html`，无需联网或安装依赖。浏览器数据只保存在当前浏览器。

使用 Node.js 运行原型检查：

```sh
node docs/prototypes/verify-routing.cjs
node docs/prototypes/verify-tempo.cjs
```

正式源码目录及音频构建入口将按首个纵向样机计划建立。命名由用户确认；商标、域名和账号可用性未完成核验。
