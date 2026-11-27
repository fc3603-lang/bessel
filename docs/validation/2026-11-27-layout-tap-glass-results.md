# 新布局、等比缩放、Tap tempo、玻璃外观与模块编辑区（2026-11-27）

分支 `feature/generic-graph`，未提交；此前状态的补丁在 `build/patches/2026-11-27-before-layout.patch`。

## 改动（按本人反馈）

- **等比缩放**：设计 1000×760 按较小比例等比缩放并居中（`View`／`viewOf`），全屏或拉宽时圆形不变形，色带横跨整个窗口。绘制、布局、命中、连线手柄、菜单锚点、拖动预览、调音表层都经过它。
- **行顺序**：菜单栏一行放到最上面（品牌、四个菜单、Undo／Redo、Tap 与 BPM 数值、Library／MIDI／Live、小调音表，Tuner 在最右）；预设与 Scene 一行紧挨在网格上方（另有 NAM／IR 素材库和 IN／OUT 电平表）；提示移到底部状态行。网格行距改为 100（`gridTop` 148）。
- **Tap tempo**：Tap 可用，旁边显示速度。规则同原型（间隔超过 3 秒重来、取最近 5 次、20–300 BPM）；处理器每块把速度交给内部时钟，重新准备后仍保持；宿主有时钟时用宿主的，Tap 禁用。速度不存进预设。
- **网格点击**：单击空格只选中并高亮，右键或双击打开添加菜单，模块编辑区有 Add module...；加入后选中新模块。
- **玻璃配色**：Night 改为冷石墨＋天蓝强调色，Day 改为雾蓝灰＋深蓝；`GlassLook` 画按钮、下拉框、旋钮（玻璃旋钮帽＋发光弧）、勾选框和数值框；按钮保留各自的颜色（脚踏、色样、MIDI Learn）。
- **模块编辑区**（按设计稿的 block editor）：身份卡（玻璃圆盘、名称、MODEL／PORT、文件）、旋钮卡（标题与状态在卡头，名称在上、数值在下）、电平与操作卡（IN／OUT 电平、Channel、分页、Bypass、移动、删除）。修正电平数值框显示 "0.0000000"。

## 检查

- core-debug 31/31，desktop-macos-debug 44/44，desktop-amp-debug 48/48，desktop-macos-asan 编辑器与处理器 6/6。
- 新增 `editor_tap_tempo_drives_a_synced_delay`（Tap 驱动同步延迟的回声位置，含重新准备后、宿主速度时禁用）和 `editor_empty_cell_selects_and_wide_window_stays_round`（1000×760、1600×950、700×1000 下模块中心与格子中心一致、`cellAt` 往返、单击空格选中、选模块后清除）；`editor_test` 在最小窗口的电平旋钮宽度下限改为 64（等比缩放的结果）。
- checker 审查证实的问题已修：按钮丢失自身颜色、空格选中时显示 "Rig controls unavailable"、Looper／Tone Match 状态被截断、宿主有位置无速度时 Tap 显示的速度与实际不符、加入模块后选中丢失、选模块在忙时清掉空格选中。
- 旧的间歇失败 `editor_presets_layout_follows_only_own_layouts_and_latching_starts_anywhere` 在 Debug 里也出现一次（第 1229 行），单独重跑通过；该测试不建编辑器，仍需单独诊断。
- 离屏截图（含 `17-wide-window`、`7-effects-minimum-window`）只作自查，不是原生窗口证据。

## 未验证／已知

- 原生窗口、全屏、Logic、Cubase；宿主行已加入 `tests/host/`。
- 600×600 最小窗口下部分长名称被省略（等比缩放后字号有下限）。
- Day 外观只经对比度测试和代码审查，没有截图自查。
- 预览：`build/standalone-preview-2/BESSEL Development.app`（音频默认关闭）。已安装的 AU 未更新。

## 安装（11-27，本人要求）

- Logic 未运行时安装到 `~/Library/Audio/Plug-Ins/Components/`：`BESSEL Development.component`（aufx Bssl Hnkl）和 `BESSEL Development MIDI.component`（aumf Bsmc Hnkl），替换 11-25 的版本；旧包备份在 `build/installed-backup/2026-11-27-before-layout/`（主包可执行文件 SHA-256 开头 `1a52c3d0`）。
- 来自 `desktop-amp-release`（含 NAM）的已签名暂存包，基于 `ea67bf2` 加本日未提交的改动；严格签名校验通过；安装后的可执行文件 SHA-256 与暂存包一致（主包开头 `789d1509`，MIDI 版 `2641573d`）；`auval -strict` 两个都是 AU VALIDATION SUCCEEDED。
- 新版保存的预设和工程为 schema 9，旧版打不开；需要回退时用上面的备份。
- 没有安装 VST3，没有打开声卡，没有启动 Logic。
