# BESSEL 首个正式编辑器实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task.

**Goal:** 原草稿布局与真实 Gain／音频电平在共用正式编辑器中贯通。
**Architecture:** BesselProcessor 发布真实块电平与 NRT 编辑状态；BesselEditor 消费快照并通过原宿主参数控制；Standalone 共用同一面板。
**Tech Stack:** 已锁定 JUCE 9.0.5、C++20、CMake／CTest。
**Spec:** ../specs/2026-11-10-bessel-first-editor-design.md

## Global Constraints

- 保留原型布局与稳定 Host Slot 身份，所有真实 DSP 仍在既有核心。
- processBlock 不分配、不锁、不访问文件；音频设备默认关闭。
- 不安装覆盖 AU、不改 Logic 工程，不把此切片称 M4 或 M7 全完成。
- 源目录无 Git；以修改前副本、SHA256 和统一 diff 记录本次改动。

## Review Focus

辅助输入不能污染主输入电平；静音／停止不能留下假电平；任意恢复 Rig 不能错误绑定 Gain；宿主自动化不能被 UI 刷新回写；关闭编辑器不得停止或更改 DSP。

## Task 1: 实际处理器状态与块电平

Files: adapters/juce/BesselProcessor.hpp/.cpp, tests/desktop/juce_processor_test.cpp。

- [x] RED：增益控制及输入／输出真实峰值 RMS、静音／零帧／释放、辅助输入隔离和并发读回。
- [x] GREEN：提供 MeterFrame、EditorState 和读回 API，processBlock 发布无锁一致快照；正式编辑器由 createEditor 创建。
- [x] 验证现有 processor 与实时零分配检查。

## Task 2: 共用编辑器与独立版

Files: adapters/juce/BesselEditor.hpp/.cpp, adapters/juce/StandaloneMain.cpp, tests/desktop/editor_test.cpp, adapters/juce/CMakeLists.txt。

- [x] RED：实际组件操作改变真实输出、宿主写入显示一致、关闭重开输出不变、未知映射禁用。
- [x] GREEN：实现草稿布局、真实 Gain、真实电平和明确状态，独立版共用编辑器且设备设置留在 Global Setup。
- [x] 注册 editor CTest，编译 Debug／Release 产物；真实 UI 操作验证，设备关闭。

## Task 3: 审查与交付

- [x] 与修改前副本比较，独立审查接口、生命周期及真实状态。
- [x] 运行本轮桌面相关矩阵并记录命令、退出码、源码身份及未验项。
- [x] 更新 README／验证入口和执行账本，交付真实可见产物。
