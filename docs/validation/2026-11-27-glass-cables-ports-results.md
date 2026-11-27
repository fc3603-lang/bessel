# 玻璃模块、连线点分叉合流、IN／OUT 行与接口（2026-11-27）

分支 `feature/generic-graph`，基于 `ea67bf2`，未提交。

## 改动

- **玻璃模块**：模块圆盘改为 JUCE 自绘的玻璃效果（家族色、阴影、上沿高光、跟随指针的高光、底部聚光、按下缩小／悬停放大／选中光环生长，弹簧动画只在运动时 60 Hz 重绘）。这是仿 Liquid Glass 的自绘外观，不是 macOS 原生材质。旁通用调色板的 bypassed 色；禁用时向窗口色淡化，文字黑白按对比度取。
- **连线点**：shunt 画成线上的“+”槽；箭头只进模块和 OUT；连线圆角加柔光；分叉、合流处的圆点由连线推出（按端口计数，`forkPoints`）。选中连线点显示 Branch from here／Join a cable here／Put a module here；画线时有跟随指针的虚线预览。检查器把 shunt 称为 Cable point。
- **IN／OUT 行**：`RigDocument::inputRows／outputRows`，预设 schema 8 → 9；`interfaceRow`／`interfacePairAt`／`assignInterfaceRow`（与目标行交换，违反网格规则或已在该行则拒绝）；处理器 Kind `assign`（计入撤销）；编辑器右键任一 IN／OUT 弹出平铺菜单选接口对，选中 IN／OUT 电平时检查器有 Port 下拉框。直通 IN→OUT 的规则不变（只查 IN 所在行）。
- **声卡通道（Standalone）**：同一菜单下半部分列出该接口的声卡通道，经 `setDeviceChannels` 交给设备页对应行并 Apply；音频开着时拒绝并提示。顺带修正：设备页启动时默认通道覆盖已保存通道的旧问题（默认值改在恢复之前设置）。

## 检查

- core-debug 31/31（含新增 `graph_edit_split_and_merge_mid_wire`、`graph_edit_interface_rows_swap_and_persist`：中途分叉／合流、换模块保留连线、只删分支；行交换、拒绝、schema 9 往返、schema 8 读作原行、宿主工程（DAW state）同样、非排列拒绝）。
- desktop-macos-debug 44/44，desktop-amp-debug 48/48，desktop-macos-asan 编辑器 5/5（最后一轮里旧的间歇失败 `editor_presets_layout_follows_only_own_layouts_and_latching_starts_anywhere` 又出现一次，在第 1229 行；随后单独重跑 4/4 通过。该测试只用处理器、不建编辑器，仍需单独诊断）（含新增 `editor_cable_points_branch_and_join`、`editor_interface_ports_follow_their_rows`：撤销／重做、工程保存后恢复且之后不调用 processBlock）。
- checker 审查：证实的问题已修（Standalone 通道被默认值覆盖、禁用模块文字对比度、多端口模块误画分叉点、Port 下拉框回跳、规则文档过时、无变化的交换也进撤销）。
- 离屏截图 `editor_snapshot`（含新增 `15-branch-and-ports`）只作自查，不是原生窗口证据。

## 未验证／已知

- 原生窗口、Logic、Cubase 中的动画观感、右键菜单与 Port 下拉框；宿主行已加入 `tests/host/logic-au.md`、`tests/host/cubase-vst3.md`，待本人验证。
- Standalone 声卡通道菜单只做了编译，没有在真实声卡上操作（未经授权不打开声卡）。
- 已知（早于本轮）：没有格子、OUT 也不在网格后的“直连 IN→OUT”线不受行规则检查，改行后可能画穿模块；收紧会让现有 rig 失效，暂不改。
- 拖拽画线（按住拖到终点）未做，仍是点击起点再点击终点。分叉／合流以格子为单位（在连线点上），旧的长线穿过的空格不是连线点，点那里仍是加模块。
- 按端口计数的分叉圆点、Port 下拉框选择后跟随新接口，这两处修正没有专门的自动测试。
- schema 9：本构建保存的预设和工程，已安装的旧版 AU 打不开。
- 已安装的 AU 未更新；未提交。可查看的 Debug Standalone 复制在 `build/standalone-preview/BESSEL Development.app`（音频默认关闭）。
