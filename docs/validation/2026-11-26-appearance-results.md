# 外观设置结果（2026-11-26）

基于提交 56c9588 的未提交工作树（分支 feature/generic-graph）。

## 变更

- 新增 `adapters/juce/Appearance.hpp/.cpp`：Night（深石墨）、Day（浅色）、跟随系统、自定义（深／浅底、强调色、背景色调与强度）。
- `GlobalSettings` 增加 `appearance`、`customLight`、`customAccent`、`customTintHue`、`customTint`；读入时越界值夹紧、无效值取默认。
- 编辑器、Global Setup、Live、Control Map、Save As、调音表、频谱视图改用调色板角色；Global Setup 的 Display 增加外观选择与自定义控件；恢复默认回到 Night。

## 实际检查

| 检查 | 配置 | 结果 |
|---|---|---|
| `ctest -R "desktop_editor\|desktop_preset_save_form"` | desktop-macos-debug | 6/6 通过（连续 4 次；另有 1 次在并行 ASan 构建时失败，未能复现，未定位到具体用例） |
| 同上 | desktop-amp-asan | 7/7 通过，无 ASan 报告 |
| `desktop_processor`、`desktop_legacy_state`、`desktop_standalone*` | desktop-macos-debug | 4/4 通过 |
| AU、VST3、Standalone 目标编译 | desktop-macos-debug（仅构建目录，未安装） | 通过 |
| 新用例 | — | 设置往返与夹紧；Night／Day／自定义 432 组对比度；编辑器切换与下一窗口；切换后已输入文字可读（去掉改色时该用例失败）；取色器在编辑器关闭后不再触及面板 |

`editor_snapshot` 离屏图（Night、Day、两种自定义）仅作自查，不是原生窗口验收证据。

## 未验证

- 原生窗口、Logic／Cubase 宿主中的显示与取色器；macOS 实时切换深浅色时的跟随。
- 已安装的 AU 未重建、未重装。
- 已知未处理：主题切换（含跟随系统）时正在输入的数值框内容会丢失；色调强度拖动中途关闭窗口时预览留在进程内存中；Standalone 外壳仍是深色；导入备份后打开的窗口不立即换主题。
