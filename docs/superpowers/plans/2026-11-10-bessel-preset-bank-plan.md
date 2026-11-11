# BESSEL 原生预设库实施计划

> **For agentic workers:** Use the existing authorized execution workflow; no extra approval handoff. Current preceding asset-picker matrix must finish before touching its compiled inputs.

**Goal:** 原生串行链可在120个位置保存／另存／载入，结果与音频、状态一致。
**Architecture:** 应用层不可变payload＋单索引提交；processor所有单后台任务及一致声音快照；UI只请求和轮询。
**Tech Stack:** C++20／现有文件codec／JUCE原生控件／CTest。
**Spec:** ../specs/2026-11-10-bessel-preset-bank-design.md

## Global Constraints

保留固定参数身份和原布局；不打开设备、DAW，不安装、发布或上传。120仅应用层，测试写本轮目录。先完成上一切片UTF8回归与最终验证，不污染冻结证据。

## Review Focus

占位覆盖的stale token；多实例写不同位置丢更新；音频关闭的Gain丢值；加载未applied就跳位置；异步保存完成错误绑定新宿主声音。

## Task 1: 事务存储

Create include/bessel/application/preset_bank.hpp, src/application/preset_bank.cpp, tests/integration/preset_bank_test.cpp；root集成CMake。

接口：PresetBank(path)；refresh()->CodecResult<PresetBankSnapshot>；readSlot(uint32 slot, optional<PresetSlotToken> expected)->CodecResult<LoadedBankPreset>；saveSlot(SaveSlotRequest)->SaveSlotResult。snapshot固定120项；token含每位置修改revision与hash；request含位置／名称／RigPreset／expected／replaceOccupied。失败诊断使用现有Diagnostic；所有API非RT。

- [x] 先写边界／损坏／并发／失败注入的行为测试并验证RED。
- [x] 按库锁、重新读取、token比较、blob发布、索引提交及读回；GREEN。

存储20例、根工程`core_preset_bank`、独立审查已有证据，见`.superpowers/m7-preset-bank/storage-report.md`及`processor-review.md`。下方最终桌面矩阵尚未完成，不能沿用前一轮资产选择器的通过结果。

## Task 2: 一致声音快照与载入

Modify adapters/juce/BesselProcessor.{hpp,cpp}; new tests/desktop/editor_presets_test.cpp。

- [x] 定义保存快照、声音token、库／当前位置及pending操作读回；先验证OFF Gain2和重复加载的RED。
- [x] 复用单后台任务实现选择库、保存、载入，固定同一映射下恢复预设值；保存完成绑定检查声音token。GREEN覆盖宿主／生命周期竞争。

## Task 3: 原生120位置面板与验证

Modify adapters/juce/BesselEditor.{hpp,cpp} and tests；root拥有UI和CMake。

- [x] 真正Preset按钮、三页40位置、Save／Save As名称及占位覆盖；异步读回对应位置。
- [x] 原生设备OFF操作、独立音频／状态对照、sanitizer与默认构建、独立审查；记录最终源码／命令／失败和未验项。

2026-11-11：最终五配置矩阵通过（四NAM各37/37、默认34/34），Save As使用打开时不透明、绑定实例的不可变快照，22例及独立审查通过。解锁后真实窗口三页、001／041／120、Save／载入、覆盖／保护、中文名称、Cancel及正常退出新进程恢复已通过。本轮原生AU检查因自动审批额度上限未执行，Task3最终验收保持未勾选；详见`docs/validation/2026-11-10-m7-preset-bank-results.md`。

2026-11-11续验：经原审批路径补跑AU四配置，全部exit0且artifactDrift=false，日志无诊断。该切片限定验收完成，完整M7／DAW／设备仍未放行。
