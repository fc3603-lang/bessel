---
name: bessel-development
description: 开发或验收 BESSEL 综合效果器的新平台功能，选择音频、路由、控制、预设、插件和独立版的证据要求。用于该项目任务，不处理目录内无关项目。
---

# BESSEL 开发与验证

先读取项目 `AGENTS.md`，再读 `docs/development-rules.md` 中与本任务相关的小节（现行规则的单一事实源）。`docs/design/` 下 11-04、11-06、11-17 的文件是历史设计基线，只作背景。

## 当前基线（2026-12-01）

- 独立 C++ 音频核心（`include/`、`src/`）＋JUCE 桌面适配（`adapters/juce/`），产物为 AU（`aufx Bssl Hnkl`）、VST3、Standalone；另有只暂存不安装的 `aumf` 试验版。
- 构建入口是 `CMakePresets.json` 的预设，测试用 `ctest --preset <名称> --no-tests=error --output-on-failure`。常用矩阵（8 个配置）：`core-debug`、`core-asan`、`core-tsan`、`desktop-macos-debug`、`desktop-amp-debug`、`desktop-amp-asan`、`desktop-amp-tsan`、`desktop-amp-release`。`amp`／`desktop-amp` 预设打开可选 NAM。
- 离线渲染与比较：`bessel_render`（见 `docs/validation/audio-entrypoints.md`）、`bessel_model_render`（见 `docs/validation/2026-11-10-m5-first-audio-results.md`）；桌面构建、暂存、签名读回：`tools/validation/verify-desktop.py`、`stage-desktop.py`（见 `docs/validation/desktop-entrypoints.md`）；核心完整验证：`tools/validation/verify-core.py`。
- 测试程序可用 `--list`、`--group <组名>` 或 `--case <用例名>`（`tests/test_main.cpp`），组名和用例名见各测试文件的 `BESSEL_TEST(名称, "组")`。
- 实际宿主与设备清单：`tests/host/logic-au.md`、`cubase-vst3.md`、`standalone.md`。

## 定义一件可验收的事

从仓库确认实现目录、构建／测试命令、测试数据、预期行为与验证环境。使用 [验收矩阵](../../../docs/validation/acceptance-matrix.md) 挑选本任务的风险行。小变更运行相关预设和测试组；信号图、生命周期、资源加载、宿主状态和预设 schema 的变化跑完整 8 配置矩阵。

不能充当验收证据的：浏览器原型（`docs/prototypes/`）、组件测试、`editor_snapshot` 离屏图（都不是原生窗口）；离线渲染（不是实琴听音）；编译通过或模型自报。

## 证据链

- 输入：DI／脉冲／扫频／静音的来源或生成命令、哈希、采样率、块长、声道、预设与模型版本。
- 执行：真实命令、退出码、日志、构建模式、代码提交及未提交差异。为本轮输出命名独立目录（`outputs/` 下，已忽略）；证据写入文件，不把海量日志塞进后续会话。
- 结果：按变更核对音频输出、状态读回、宿主行为或界面操作，阈值来自具体算法规格，不凭测试现状倒推阈值。
- 记录：写到 `docs/validation/日期-主题-results.md`，并在 `docs/development-rules.md` 对应小节加规则和指针。
- 清理：只停止本轮创建的进程、清理本轮临时数据；证据保留。无声卡许可时不启动真实播放；不覆盖插件安装目录。

## 偶发失败

不靠重跑、加长 sleep 或放宽阈值碰运气。先在负载下复现（例如同时跑多份 sanitizer 构建），再比较测试的判定依据和被测代码自己的判定依据是否一致（11-17 的防闪烁测试就是因为用测试自己那次读取、而不是编辑器自己的读取来判定而误判，见 `docs/validation/2026-12-01-phase1-cleanup-tsan-results.md`）。修好后，用“暂时去掉被测行为、测试应失败”确认测试仍然有效。

## 交接与恢复

交接只传目标、接口、修改范围、结果、证据引用和未解决项。恢复时检查 HEAD、差异、输入哈希和外部操作是否已完成；依赖变化后重跑受影响检查。已验证且依赖未变的工作保留，不重做整个任务。

将失败反馈写成“预期／实际／已试方法／允许修改范围”。不要把相同错误换个说法反复重试。需要本人确认音色、声卡、授权或方案时保存检查点并交回。

后台入口按 [自动化边界](../../../docs/validation/automation-boundaries.md) 配置；本技能不自行启用定时开发、自动合并或自我升级。
