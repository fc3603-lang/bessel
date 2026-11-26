# Save As：名称框无法输入（2026-11-19）

## 问题与原因

本人反馈：Save Preset As 对话框里的 Name 输入不了内容。

- 原来的对话框是 JUCE 的 AlertWindow，作为插件自己打开的独立无边框窗口出现。
- 宿主（例如 Logic）不一定把按键交给插件自己开的窗口。
- 编辑器本身的输入框（例如旋钮数值框）在宿主的插件视图里，所以不受影响。

## 修正

- Save As 改为编辑器内部的面板（`BesselEditor::SavePanel`），盖在编辑器上，不再开独立窗口。
- 打开时光标在名称框里，并已全选，可以直接输入覆盖。
- Return 保存，Esc 取消，也可以点 Save 或 Cancel。
- 保存逻辑不变：位置、替换确认，以及“预设库已变”的检查都照旧。
- 因为不需要原生显示器，原来无显示器时提示“Open a graphical editor window”的分支已删掉。

## 检查

- 测试 `editor_save_as_headless_session_keeps_a_safe_configured_library` 改写为：
  - 面板是编辑器的子组件，不在桌面上，也没有模态窗口；
  - 按 Esc 取消，什么都不保存；
  - 输入“夜色 Lead”后按 Return，保存到第一个空位，名称一致；
  - 面板开着时关闭编辑器，回调不会在编辑器销毁后执行。
- 测试结果：
  - desktop-macos-debug 43 个全部通过；
  - desktop-amp-asan 47 个全部通过，日志在 `build/matrix-desktop-amp-asan.log`。

## 待本人验证

在 Logic 和 Standalone 的真实窗口中输入名称，包括中文输入法。离线测试不能证明宿主把按键交给了插件视图。
