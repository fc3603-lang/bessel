# BESSEL M5 首个声音后端实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task.

**Goal:** 在独立音频核心接入真实 Amp 后端与 Cab 卷积，建立可追溯离线渲染。
**Architecture:** 资产非实时准备、带哈希模块工厂、既有图执行与 RigService 安全提交。
**Tech Stack:** C++20／CMake／CTest；Amp 依赖经调查后精确锁定，Cab 使用独立标准库实现。
**Spec:** ../specs/2026-11-10-bessel-m5-first-audio-design.md

## Global Constraints

- 保留用户现有代码；无 Git 时使用 baseline／哈希，不伪造提交。
- 核心不依赖 JUCE；process 无文件、锁等待、分配、重对象销毁。
- 模型／IR 使用权限与推理器许可分开记录；测试网络和解析 IR 不称真实音色。
- 不开声卡、不安装覆盖、不发布／同步远端。

## Review Focus

分区边界不能产生延迟或漏样本；不同调用块输出一致；左右和不同实例历史隔离；资源失败保留原音色；未知采样率、模型、schema不可默默降级。

## Task 1: Cab 卷积

Files: include/bessel/modules/cab.hpp, src/modules/cab/cab.cpp, tests/unit/cab_test.cpp; CMake 由主代理集成。

- [x] RED：直接参考与跨64/128边界、非均匀调用块、reset、mono/stereo实例隔离、资源拒绝及零分配。
- [x] GREEN：完成无额外延迟混合分区卷积及 ModuleDefinition 工厂。
- [x] 运行相关 CTest，独立审查。

## Task 2: Amp 后端与资产接入

- [x] 核对候选主源、精确版本、许可与参考模型，保存选择依据。
- [x] 锁定依赖；先写独立参考和采样规格失败用例，再接入 prepare/process/reset。
- [x] 非实时加载／哈希／资产准备与既有保存、图编译及 RigService 接通。
- [x] 两 Amp/Cab 实例、坏资源保留旧声、版本和跨进程恢复验证。

## Task 3: 交付验证

- [x] 运行匹配改动的核心／桌面与 sanitizer 检查，保存完整命令、输入和源码身份。
- [x] 导出可用离线结果并标注测试资产及音色验收边界；更新进度和后续入口。

2026-11-10 本计划限定的首个离线切片已完成。实际素材四配置各27/27、桌面33/33、原生AU离线检查exit0；新进程恢复含实际NAM/Cab双路。默认核心24/24，NAM私有素材OFF25/25。完整阶段仍保留实琴DI、本人听音、实时deadline、实际DAW和模型／IR编辑器入口，见 `../../validation/2026-11-10-m5-first-audio-results.md`。
