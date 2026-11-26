# 模块参数的宿主自动化

日期：2026-11-12。分支 `feature/generic-graph`，基于提交 `28c0883` 之上未提交的第二批效果改动。

## 变更

插件一直向宿主公开 128 个 Host Slot 参数，但此前只有 001（Utility Gain）有目标。现在任意模块参数都可以占用一个槽，用的是核心层已有的 `bindHost`／`releaseHost` 控制命令，没有新增机制。

- `requestEditorAutomation(instanceId, parameterId, assign)`：分配时取编号最小的空槽（001 固定留给 Gain），以参数当前值绑定，声音不变；释放时把当前值写回基础值，声音同样不变。已 prepare 时走控制命令，未 prepare 时写入配置文档。
- 参数被自动化后，`requestEditorParameter` 改为写宿主参数（`setValueNotifyingHost`），宿主因此能录到编辑器里的操作；`editorParameterGesture` 为旋钮拖动提供 begin／end 手势。
- `EditorParameter::hostSlot` 报告映射；自动化参数的显示值来自宿主参数。
- 移除模块时它的槽随之释放（核心会把失去目标的槽保留为无效占用，处理器在读回时发出释放）。
- 映射随工程状态和库预设保存、恢复。
- 编辑器：每个旋钮右上角有一个自动化按钮，未分配显示 `A`，已分配显示 `A` 加槽号并高亮。

映射变更已交给引擎、但还没有音频块执行它的这段时间里（通常一个块），对该参数的编辑请求返回 false 而不是落在变更的错误一侧。

## 验证

本机 macOS 26.2 arm64，Apple Clang 17，锁定 JUCE 9.0.5／NAM 0.6.0；真实素材为本机获授权的 Deluxe Reverb NAM 与 Mesa IR。未打开声卡、DAW，未安装或覆盖插件。

| 检查 | 结果 |
| --- | --- |
| 核心 Debug／ASan＋UBSan／TSan | 各 28/28 CTest（本批未改核心源码） |
| 桌面 Debug／ASan＋UBSan／TSan＋NAM＋真实素材 | 各 43/43 CTest，`desktop_editor_effects` 共 8 例；无 sanitizer 报告 |
| 桌面 Debug 默认 NAM 关闭 | 39/39 CTest |

第一次跑矩阵时两个既有用例失败（`editor_assets_keep_extra_modules_and_reject_other_host_slot`、`editor_presets_reject_scene_macro_stomp_and_other_host_maps`）：放开 001 以外的槽之后，映射到编辑器无法显示的目标（例如 `g.bypass`）的文档也被当成了可编辑。已改为：每个有效映射都必须落在编辑器显示的参数上，否则仍判为不支持。修正后重跑上表。无 NAM 配置重跑时曾因测试二进制未重新链接而复现同样的失败，强制重编后通过。

`desktop_editor_effects` 新增 2 例并扩展 1 例：

- 分配前后脉冲响应相同；宿主参数读到的是参数当前值；宿主写入后音频和显示值跟随；编辑器编辑落到宿主参数上；重复分配不占第二个槽；Gain 和不存在的参数被拒绝。
- 释放后声音不变、槽不再响应宿主写入、可被重新分配；之后的手动编辑恢复生效。
- 工程状态在新实例恢复映射和值，恢复后宿主写入仍然驱动音频。
- 未 prepare 时分配／释放，prepare 后音频符合；移除带映射的模块后其槽可再次分配，其余映射不受影响；库预设存取保持映射和值。
- 编辑器按钮分配、显示槽号、旋钮写宿主参数、宿主改动反映到旋钮、再次点击释放。

## 未验证与限制

- 没有在任何 DAW 里验证：宿主的自动化读写、touch／latch 录制、参数列表显示都只有这里的进程内测试，不能代替 Logic／Cubase 实测。
- 宿主里的参数名仍是固定的 `Host Slot 002` 等，不显示所映射的模块和参数；数值显示为 0…1 的归一化值，不带单位。
- Bypass 可以通过处理器接口自动化，但编辑器上还没有它的自动化按钮。
- 没有 MIDI 学习，也没有把一个槽映射到多个参数（那是核心里的 macro，界面未接）。
