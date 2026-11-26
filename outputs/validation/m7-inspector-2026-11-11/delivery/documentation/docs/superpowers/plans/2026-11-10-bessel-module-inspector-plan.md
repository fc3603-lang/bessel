# M7 模块选择实施计划

> 沿用户已授权的连续开发方式执行；先冻结并完成预设库当前矩阵，无需新增审批轮。

**Goal:** 点击真实Gain／NAM／Cab模块，在原稿底部区域查看并操作对应详情。
**Architecture:** 编辑器本地选择状态＋原生按钮；消费既有EditorState及资产／参数API，不改processor或DSP。
**Tech Stack:** C++20、JUCE、现有CTest editor组。
**Spec:** ../specs/2026-11-10-bessel-module-inspector-design.md

## 约束与审查重点

不启动设备／DAW，不安装／发布；不改图、Host Slot和预设格式。不存在的模块、外部不支持图、移除所选模块、后台busy、最小窗口均需安全反馈。选择不能写参数或改变样本。

## 单任务：真实选择与详情

文件：`adapters/juce/BesselEditor.{hpp,cpp}`、`tests/desktop/editor_test.cpp`。复用`readEditorState()`、`requestEditorAssets()`、Gain参数及原生文件选择器；组件ID为`moduleGain`／`moduleAmp`／`moduleCab`和`moduleInspectorTitle`，编辑器本地选择不对外暴露DSP对象。

- [x] 添加行为测试：默认Gain；选择不发宿主参数通知、输出不变；实际Cab加入可选，移除后回Gain；unsupported／busy限制；600×600可见组件不越界；重开音色保持。构建运行`desktop_editor`，确认旧版缺真实模块按钮的RED。
- [x] 增加圆形可聚焦按钮及所选模块详情，保留缺失模块的添加入口，按每次真实快照解析模块存在性。调整既有resize／paint，避免旧圆点与新按钮重复、隐藏控件抢焦点。
- [x] 运行editor／assets／presets／form及processor相关检查；源变化仅限UI但应重建对应格式。独立审查，修复后检查。
- [x] 解锁后用严格验签临时包真实点选／键盘、添加及移除、最小窗口；若仍锁屏，保留具体未验，不标功能完成。记录源码hash、命令／退出码及证据。

2026-11-11：四NAM各37/37、默认34/34，AU4 exit0，无输入漂移／诊断；编辑器14例（默认13）。审查发现Space缺口，真实RED后修复并原生复测。必需UI操作通过；可选恢复展示时系统Go To输入控制异常，已退出候选并单列限制。结果见`docs/validation/2026-11-11-m7-module-inspector-results.md`，完整M7未放行。
