# BESSEL 编辑器模型／IR 入口实施计划

> **For agentic workers:** Use superpowers:subagent-driven-development or executing-plans; execute the existing authorized slice without an extra approval handoff.

**Goal:** 正式面板可选择／移除真实 NAM、Cab IR，并读回实际准备和生效状态。
**Architecture:** Processor 所有后台加载，规范串行图、现有 RigService；编辑器只选路径和读状态。
**Tech Stack:** 现有 C++20／JUCE／CMake／CTest。
**Spec:** ../specs/2026-11-10-bessel-editor-assets-design.md

## Global Constraints

原布局与 Gain Host Slot 保留；不打开设备、DAW，不安装、同步或发布。无Git，用baseline/hash/diff绑定证据。真实素材验收显式启用，不拿默认无NAM构建冒充通过。

## Review Focus

非规范图不得被改写；旧后台任务不得覆盖宿主新恢复；加载失败后旧链继续；编辑器提前关闭安全；设备关闭只能显示配置准备，不能伪报已处理。

## Task 1: Processor 资产请求与状态

Files: adapters/juce/BesselProcessor.{hpp,cpp}, tests/desktop/editor_assets_test.cpp；新增辅助文件由该任务声明，CMake由root集成。

- [x] 为选择／移除、停止设备配置、准备态声音、坏资源、保存恢复、并发任务与生命周期写行为测试并验证RED。
- [x] 增加 requestEditorAssets(ampPath,cabPath)；空路径移除，返回是否接收。EditorState 增加 assetEditingAvailable、assetLoading、namAvailable、ampPath、cabPath、requestedAmpPath、requestedCabPath。保留既有字段语义。
- [x] 单后台任务，预检和提交、状态读回与旧结果失效；规范链识别与 Gain 控制不退化。验证GREEN并静态复核。

## Task 2: 正式面板

Files: adapters/juce/BesselEditor.{hpp,cpp}, tests/desktop/editor_test.cpp；root拥有。

- [x] 为真实按钮请求及显示、禁止错误图／加载态编辑、关闭重开写RED。
- [x] 原生异步文件选择器，按钮与实际路径、状态；保留原布局与真实Gain、电平。
- [x] 相关组件测试GREEN，实际窗口选择／移除和错误反馈。

## Task 3: 交付验证

- [x] 构建启用NAM的桌面 Debug／Release／ASan／TSan，完整相关CTest；默认NAM关闭桌面回归、原生AU离线检查。
- [x] 独立代码审查、实际UI及音频对照；记录命令、源码身份、截图与未验项，更新当前入口。
