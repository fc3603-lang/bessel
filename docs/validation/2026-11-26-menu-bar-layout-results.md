# 菜单栏与布局结果（2026-11-26）

基于提交 56c9588 的未提交工作树（分支 feature/generic-graph），叠在同日外观改动之上。

## 变更

- 工具栏新增 Preset、Block、Tools、Settings 四个平铺菜单（分组标题＋分隔线，无嵌套子菜单），每项只调用已有命令：
  - Preset：Presets…、Save、Save As…、Choose library…
  - Block：Undo／Redo（Cmd+Z 已接线），选中模块的右键菜单项（旁通、替换、移除并联路径、Channels A–D、Ignore Scenes、移除），Move left／right
  - Tools：Tuner、Control Map（MIDI、宏、Modifier、Scene MIDI）、Live（脚踏、Setlist、Song、备份）
  - Settings：Global Setup…、外观（Night、Day、跟随系统、自定义…）、窗口大小（100／125／150%）
- 未放入的样稿菜单项（没有现成入口）：Help、Tap、NAM／IR 素材库、清峰值、调音参考 440／442、Restore defaults、Scene Revert。
- 右键模块菜单拆成 `moduleMenuEntries`／`runModuleCommand`，Block 菜单复用。菜单项执行前按当时状态再校验一次；被拒时显示“Processor busy or rig changed”，不再无声。
- 自定义…总是打开编辑器自己的 Global Setup 面板（Standalone 的 Global Setup 回调打开的是设备页）。
- 布局（设计坐标仍是 1000×760，窗口尺寸不变）：
  - 页头 0–64：品牌、预设、Save／Save As、Scene、IN／OUT 电平
  - 工具栏 64–96
  - 网格标题 100–122
  - 网格行距 72→92，gridTop 252→186
  - 检视区不变
  - 状态行显示预设状态与外观
- 调音表面板随网格带上移（y 154–474）；页头保留品牌描述 AMP MODELING & MULTI-EFFECTS（小字第二行）。
- 移除 Global Setup 按钮，改由 Settings 菜单进入；宿主验收行（`tests/host/logic-au.md`、`cubase-vst3.md`）改为从菜单进入，并新增菜单栏一行（待本人验证）。网格几何改为 `BesselEditor` 的公开常量，测试从这里取。

## 实际检查

| 检查 | 配置 | 结果 |
|---|---|---|
| `desktop_editor*`、`desktop_preset_save_form`、`desktop_processor`、`desktop_standalone*`、`desktop_legacy*` | desktop-macos-debug | 10/10 通过 |
| `desktop_editor*`、`desktop_preset_save_form` | desktop-amp-asan | 修复前 7/7 通过；修复后一次 6/7：`editor_presets_layout_follows_only_own_layouts_and_latching_starts_anywhere` 在 `editor_presets_test.cpp:1248` 等待脚踏页超时。该用例与菜单无关，随后单独连跑 3 次都通过，该用例只用处理器、不构造编辑器，与本改动无关；属于此前就有的偶发失败，需另行诊断 |
| AU、VST3、Standalone 目标编译 | desktop-macos-debug（仅构建目录，未安装） | 通过 |
| 新用例 `editor_menu_bar` | — | 四个菜单可见；外观和窗口大小打勾并写入 Global Setup；自定义打开编辑器面板，不走外部回调；Tuner、Control Map 打勾切换；Block 旁通往返；模块已删除后执行其菜单项被拒并提示；页头和工具栏控件互不重叠 |
| checker 审查 | — | 已修：Standalone 中自定义…打开错页；被拒菜单项无声。直接运行测试程序时，Global Setup 由测试启动时设置的 `BESSEL_ASSET_LIBRARY` 指向临时目录，本机真实文件未被改动（修改时间仍为 11-25） |

`editor_snapshot` 离屏图（默认、600×600 最小窗口、满板）仅作布局自查，不是原生窗口验收证据。

## 未验证

- 原生窗口、Logic／Cubase 中弹出菜单的显示与选择回传（平铺菜单在 Logic 中的回传依据此前加菜单的经验，未对新菜单复核）。
- 已安装的 AU 未重建、未重装。
- 已知未处理：选中旧式并联路径的分叉点时，Block 菜单显示“No module selected”（右键菜单不受影响）；Standalone 的 Global Setup… 仍是开关式（第二次选择关闭设备页）。
- 此前就有：检视区的 “Requested … | Applied …” 状态文字压在旋钮数值框上（本次未改这些位置）。
- 未移植：方块式模块外观、动画、IN／OUT 端口弹窗、Help 菜单。
