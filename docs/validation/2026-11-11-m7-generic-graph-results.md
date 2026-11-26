# M7 通用信号图：桌面层由 RigDocument 驱动

日期：2026-11-11。分支 `feature/generic-graph`，基于检查点 `42c89d4`。本记录取代“限定 AMP／CAB 串行对调”切片：对调不再是固定链上的特例，而是通用图命令的一个用例。

## 变更

此前核心引擎支持任意无环图，但桌面处理器只识别 `in → g → amp → cab → out` 一条固定链，并在六处按固定顺序重建图；编辑器是三个写死位置的按钮。现在：

- **核心（无 JUCE）** `include/bessel/application/graph_edit.hpp`：按实例 ID 寻址的纯值命令 `swapNodes`、`placeNode`、`removeNodeBridging`、`insertNodeOnEdge`、`adaptMainBus`，以及 `resolveLayout`／`signalOrder`。失败返回诊断且不修改输入；不做文件或 DSP 操作。
- **处理器** 用 `inspectRig` 读取文档中的模块、顺序、连线和格位，不再假设形状。`requestEditorGraphEdit(edit, token)` 是统一入口；`requestEditorSwapAssets` 现为它的一个调用。总线重新协商、素材替换、预设库保存／载入、宿主状态恢复均改为在原图上调整，不再重建默认链。
- **编辑器** 模块按钮按图快照动态生成，摆在 4×8 网格的格位上，连线按实际连接绘制。拖到另一模块＝对调信号位置和格位；拖到空格＝只移动布局；`< Move`／`Move >` 提供同一命令的键盘可达入口。成功与否以处理器读回为准。
- `EditorState` 新增 `nodes`、`connections`、`inputId`／`outputId`、`editToken`。令牌在拖动开始时捕获；宿主恢复、预设载入、其他编辑或生命周期变化之后的旧令牌一律拒绝。

行为约定：

- 位置只是展示。旧预设的 `layoutSlot` 全为 0，读取时按信号顺序解析到 A 行第 2／4／6／8 格；首次编辑时写入。
- 对调保留各自 instanceId、参数、素材和 Host Slot 归属，其他模块不顺延。Split／Merge 与单通路模块不能互占角色，声道宽度不同也拒绝。
- 结构命令在请求时同步判定，不可行立即拒绝；只有编译和提交在后台进行。运行中提交沿用既有 `sameRigEdit`，在音频块边界生效，延迟改变仍按原规则拒绝。
- “可编辑”的条件：一个主输入、一个主输出，其余模块与主输入同宽；Host Slot 001 → `g.gain` 是唯一宿主映射（参数映射泛化属于后续工作）。Utility Gain 因承载该映射不可移除。
- `amp`／`cab` 两个由文件选择器管理的模块：重新选文件保持其在链中的位置；被移除后再添加时，amp 接在 Gain 后，cab 接在 amp 后（无 amp 则接在 Gain 后）。

顺带修复：未 prepare 的实例保存工程状态时，预设里的 Host Slot 值没有同步最新宿主参数，新实例恢复后会回到旧 Gain。现在保存时同步（`Impl::saved`），由新测试覆盖。

## 验证

本机 macOS 26.2 arm64，Apple Clang 17，锁定 JUCE 9.0.5／NAM 0.6.0。真实素材为本机获授权的 Deluxe Reverb NAM 与 Mesa 4x12 IR（未入库）。全程未打开声卡、DAW，未安装或覆盖插件。

| 检查 | 结果 |
| --- | --- |
| 核心 Debug（`core-debug`，无 JUCE／NAM） | 27/27 CTest，新增 `core_graph_edit` 7 例 |
| 桌面 Debug＋NAM＋真实素材（`desktop-amp-debug`） | 41/41 CTest |
| 桌面 ASan＋UBSan＋NAM＋真实素材（`desktop-amp-asan`） | 41/41 CTest，无 sanitizer 报告 |
| 桌面 TSan＋NAM＋真实素材（`desktop-amp-tsan`） | 41/41 CTest，无 sanitizer 报告 |
| 桌面 Debug 默认 NAM 关闭（`desktop-macos-debug`） | 37/37 CTest |
| 改动前同一机器的基线（`desktop-amp-debug`，不带真实素材） | 37/37；带真实素材时路由测试不能编译（原中断状态） |

ASan／TSan 两轮在最后一处界面提示文字调整之前运行，其后只改了一个字符串及其绘制宽度，并重跑了核心与桌面 Debug。

关键证据：

- `core_graph_edit`（7 例）：用非线性测试算子证明对调改变实际样本（3·(2x)² 与 3·2·x² 不同），并覆盖身份／控制／素材保持、非法角色拒绝、插入、桥接移除、布局移动、总线适配保持顺序。
- `desktop_editor_routing_reference`（真实素材）：AMP→CAB 与 CAB→AMP 两份独立参考（原版 NAM＋直接卷积，各自按顺序串接）最大差 0.38；编辑器对调后的输出与 CAB→AMP 参考 maxAbsError=0，换回后与 AMP→CAB 参考 maxAbsError=0（阈值 1e-5）。对调后的顺序经工程状态恢复、重选同一文件、单声道／立体声重新协商、预设库保存再载入后保持，并再次与参考逐样本一致。
- `desktop_editor_routing`：未准备与已准备两种状态下的对调／移动／移除；已准备时“已受理”不等于“已生效”，旧顺序持续显示到音频块提交；提交等待期间写入的宿主 Gain 在新图生效后保留；过期、他实例、空令牌拒绝；真实 JUCE 鼠标事件路径的拖放对调、拖到空格、原地点击仅选择。

## 未验证与限制

- 没有在真实原生窗口里用鼠标操作，也没有在 Logic／Cubase 中验证；拖放只经过组件级鼠标事件测试和离屏渲染图检查（`editor_snapshot` 组，手动运行，仅供目视）。
- 运行中换图没有交叉淡化；live 对调后的首块没有与参考逐样本比较（新计划的预热契约与全新 prepare 不同），只验证了顺序读回和稳定后的输出。
- 连线是简单的直角折线，尚未移植原型的无交叉走线器；跨行连线可能穿过无关模块。空格添加菜单、任意端口连线、Split／Merge 的界面入口、撤销重做都还没有。
- `insert` 命令在处理器中只支持带文件的 amp／cab；其他类型模块要等参数映射泛化后才有意义。
- 已安装的 AU 未更新；Release 配置与原生 AU 探针本轮未运行。
- `serial_asset_order` 核心保留（枚举仍在用），其 `swapSerialAssets` 不再被产品代码调用。
