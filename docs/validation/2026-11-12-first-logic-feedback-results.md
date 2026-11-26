# 2026-11-12 首次 Logic 试用反馈与修正

## 来源

本人在 Logic Pro 中试用了提交 `5489d3a` 的 Release AU（已安装到用户插件目录，auval 通过）。反馈：

1. 七个效果音色可接受，可调性偏少；希望以后在每类效果下提供具体的模拟单块型号。
2. 单击空位弹出添加菜单好用。要求：双击模块旁路并让图标变暗；右键模块弹出菜单（删除／旁路／替换成其他模块）；拖动模块后连线错乱。
3. 从添加菜单加 AMP、CAB 没有反应，模块不出现。
4. 调参没有听到杂音。

这是唯一一次真实宿主与听音反馈；以下修正之后的版本尚未再次在 Logic 中确认。

## 判断与修正

### AMP／CAB 添加无反应

处理器路径在测试中可用（新增 `editor_add_cab_from_the_grid_prepared_and_unprepared`）。Cab 与 NAM 都要求素材采样率与处理采样率完全相等，不相等时准备失败，只在底部状态行用普通小字显示错误。本机 Logic 偏好设置的采样率为 44100，而常见 NAM 模型与 IR 为 48 kHz。**这是推断的原因，未在 Logic 中复现确认。**

- Cab：`resampleCabImpulse`（`src/modules/cab/cab.cpp`）在准备阶段（非音频线程）把 IR 转换到处理采样率。Kaiser 窗 sinc，每侧 32 个过零点，截止在较低奈奎斯特的 0.97；抽头按源／目标采样率缩放以保持频响；不增加延迟（落在首个样本之前的插值振铃被丢弃）；转换后超过 65536 样本则拒绝。文件与哈希不变。
- NAM：第一轮未解决，第二轮已加实时重采样（见下文“第二轮反馈”）。
- 失败提示：请求失败时状态行改为红色加粗。

### 连线

连线仍然完全来自信号图，位置不决定连接。改动只在画法：同一行且中间没有模块时画直线；否则从模块右侧出发，走格子之间的通道，从目标左侧进入，不穿过任何模块；共用通道的连线错开几个像素；终点加箭头表示方向；模块名称垫一条底色，连线从其后穿过。

行为变化：空位只有在一条**直线**连线上时，添加才插入到该连线；走通道的连线不经过任何格子，其余情况一律加在输出之前。

### 双击旁路、右键菜单、替换

- 双击模块切换其 `bypass` 参数；旁路的模块显示为灰色，提示文字带 “(bypassed)”。
- 右键菜单：Bypass（勾选状态）、Replace with（子菜单，全部模块类型）、Remove。
- 新图编辑命令 `EditorGraphEdit::Kind::replace`：移除原模块，在原来连接其前后模块的连接上、原格子里插入新类型。原模块的参数与自动化槽随之移除。`g` 不可替换。
- 限制：Utility Gain `g`、AMP、CAB 目前没有自己的旁路参数，双击无效果，菜单中 Bypass 为灰。

### 顺带修复：自动化槽被重复释放

模块被删除或替换后，其自动化槽由 `readEditorState` 异步释放。原先只检查尚未发出的队列，已发出但音频线程尚未应用的释放会被再次排队；第二次释放可能落在新映射之后，把刚分配到同一槽号的参数解绑。现在同时检查已发出未应用的命令。由 `editor_module_replace_keeps_cell_and_chain_position` 覆盖。

## 测试

新增或改动：

- `cab_resampling_keeps_response_delay_and_length_limit`：48 kHz 的带延迟衰减谐振响应转换到 44.1／88.2／96／192 kHz，按定义直接计算的频响在 80 Hz–18 kHz 六个频点相差不超过 0.05 dB；起始时刻之前（留出插值核宽度）没有能量；长度上限。
- `editor_add_cab_from_the_grid_prepared_and_unprepared`、`editor_module_replace_keeps_cell_and_chain_position`、`editor_double_click_bypass_dims_module_and_wires_avoid_modules`（连线只有直角段、从左侧进入目标、与无关模块圆心距离大于 28）。
- 原先断言“采样率不同必须失败”的三处测试改为断言转换后可用：`assets_rates_channel_layout_and_file_budget_are_rejected`、`test_model_render.py`、`editor_assets_live_cab_migrates_gain_pending_and_bad_file_keeps_voice`（失败保持原音色改用损坏文件验证）。`editor_assets_picker_owned_layout_adapts_but_host_restored_rig_is_explicit` 的采样率协商失败改用 96 kHz 下过长的 IR 触发。

结果见交付说明中的矩阵；离屏图（`editor_snapshot`）仅用于目视检查连线画法，不是验收证据。

## 未验证与已知限制

- 修正后的版本未在 Logic 中确认：AMP／CAB 添加、双击、右键菜单、连线观感均待本人再测。
- 双击与右键只经过处理器／编辑器接口级测试，没有真实鼠标事件测试。
- （第一轮时）NAM 在模型采样率以外的工程中失败、AMP／CAB 没有旁路；两项已在第二轮解决。`g` 仍没有旁路。
- IR 转换丢弃首样本之前的插值振铃：对起始即为最大值的 IR，接近截止频率处的响应会有偏差；没有用真实 IR 做听音对比。
- “每类效果下的具体模拟单块型号”尚未开始。

## 第二轮反馈（同日）

本人重装后再试：CAB 可以加载；AMP 报 “unsupported or invalid NAM WaveNet model”；CAB 不能双击旁路；在 CAB 后面加 Drive 再拖到 CAB 前面，连线错乱。

### AMP 加载失败的真正原因

不是采样率。本机 114 个 NAM 0.7.0 SlimmableContainer 模型的完整档网络结构与已验证的 Deluxe Reverb 完全相同，只有 `config.head_scale` 不同；解码时要求整个配置逐字相等，于是除 Deluxe Reverb 外全部被拒。

- NAM Core 的 WaveNet 从权重流的最后一个值读取输出电平，JSON 的 `head_scale` 字段只是描述（`wavenet/model.cpp` 的 `set_weights_`）。因此现在接受任意 (0, 100] 的有限 `head_scale`，其余结构仍必须与已验证配置完全一致。
- 用本机模型元数据核对：114 个同类文件全部满足新条件。只实际运行了 Deluxe Reverb 一个；其余没有逐个加载或听音。
- 仍不支持：标准 A1 WaveNet（16／8 通道，13802 权重）、A2、ConvNet 等其他结构。

### NAM 在其他采样率下运行

`makeRateAdaptedModule`（`src/engine/rate_adapter.cpp`）：宿主采样率 → 模型采样率 → 模型 → 宿主采样率。

- 两个方向都是 Kaiser 窗 sinc（每侧 24 个过零点，β 7.5，256 相位表加线性插值），截止在较低奈奎斯特的 0.91；通带到约 0.8 奈奎斯特（44.1 kHz 下约 17.6 kHz）。
- 位置用整数有理累加，不漂移。延迟固定，与块大小无关，计入模块 `latencyFrames` 并经引擎上报宿主；各采样率下低于 4 ms（测试断言）。
- 所有缓冲在准备时分配；process／reset 不分配。
- 采样率相同时直接返回原模块，不加任何处理。
- 只在 `prepared_assets.cpp` 的 NAM 工厂处使用；模块本身仍只接受自己的采样率。

### AMP／CAB 旁路

`makeBypassable`（`src/engine/bypass.cpp`）给单入单出的模块加一个 `bypass` 参数：64 帧线性交叉淡化，干信号按模块自身延迟对齐。旁路时模块继续运行（不省 CPU），切回时无缝。控制目录为 `cab.ir` 与 `amp.nam.*` 增加 `bypass`；编辑器里双击、右键菜单和底部开关都可用。`g` 仍没有编辑器旁路。

### 拖动后连线错乱：位置现在决定顺序

原设计里拖到空位只改位置、不改信号顺序，于是把后面的模块放到前面的格子时连线会倒着走。按反馈改为：

- 新的纯值命令 `orderByLayout`（`graph_edit.hpp`）：把一个模块移到其格子所对应的链路位置——排在第一个“列更靠后（同列则行更靠下）”的其他模块之前，否则排最后。其他模块的相对顺序不变。只改连线；身份、参数、素材、控制归属不变。图不是单一串联链时原样返回。
- `place`（拖到空位）与指定了格子的 `insert`（点空位添加）之后都执行它。未指定格子的 `insert`（slot −1）仍按调用方给出的连接插入。
- 图仍是唯一事实来源：重排是一次显式的图编辑，不是从位置隐式推导连接；已有预设加载时不会被重排。
- 信号方向约定：从左到右；同一列从上到下。

### 新增测试

- `rate_adapter`（核心新组，6 例）：以直通模块验证“纯延迟”——0.8 奈奎斯特以内的正弦与按上报延迟平移的理想正弦逐样本相差不超过 0.1 %（44.1／88.2／96／192／32 kHz）；冲激峰值恰在上报延迟处；96 kHz 下 30 kHz 输入与模型侧 23 kHz 输出被抑制 55–60 dB 以上；模型内 480 帧延迟在 44.1 kHz 宿主表现为 441 帧；无记忆削波器的 1／3／5 次谐波与理想波形相差不超过 0.2 %；块大小、reset、立体声、原位处理不改变结果；无分配。
- `bypass`（核心新组，2 例）：斜坡信号验证交叉淡化的逐样本数值、延迟对齐、切回对齐、reset、参数转发、无分配。
- `graph_edit_order_by_layout_moves_one_module_and_keeps_everything_else`：用非交换模块（乘 2、平方、乘 3）的渲染结果证明顺序。
- `editor_move_to_a_cell_reorders_the_chain_and_cab_bypass_passes_dry`：复现反馈场景；所有连线向右；CAB 旁路前后冲激为 0.5／1.0；工程重载后保持。
- 用户素材组（需要 `BESSEL_TEST_USER_ASSETS=ON`）：`nam_wavenet_accepts_any_trained_output_level_but_not_another_shape`、`nam_wavenet_sounds_the_same_at_other_processing_rates`（Deluxe Reverb，220 Hz，44.1／88.2／96 kHz 与 48 kHz 原生相比，高于 −60 dB 的前六次谐波相差不超过 0.1 dB）、`nam_wavenet_converted_process_and_reset_do_not_allocate`。

### 本轮仍未验证

- 以上全部未在 Logic 中确认，没有听音评价；重采样只有测量，没有与原生 48 kHz 的听感对比。
- 没有测 CPU 占用：重采样和“旁路时仍运行模型”都增加开销，未量化。
- 只运行了 Deluxe Reverb 一个真实模型。
- `core_stress` 在一次整套运行中失败过一次，单独重跑三次通过；原因未查明，见交付说明中的矩阵结果。

## 第三轮反馈（同日）

本人再试：AMP 仍不能加载，CAB 也不能加载了。用真实模型与 IR 在 44.1 kHz 下复现并定位到两个原因，都是第二轮改动引入或暴露的：

1. **运行中延迟变化被拒。** NAM 在 44.1 kHz 下经采样率适配后有 57 帧延迟，而处理器的预检一直拒绝在活跃处理期间改变计划延迟（“Latency change requires host reprepare”，M4 的明确约定）。第二轮的测试只在 48 kHz 或离线渲染下跑过真实模型，没有覆盖“宿主运行在 44.1 kHz、现场添加 AMP”。现在取消该拒绝，并在 `readEditorState` 放开主锁后把已应用的延迟告知宿主。
2. **旧工程状态无法恢复。** 第二轮给 Cab／NAM 加了 `bypass` 参数，控制恢复要求保存的参数个数与目录完全相等，于是上一版保存的含 Cab 的工程状态被整体拒绝，回落到默认 Rig（Cab 消失并报错）。现在允许保存的参数少于目录：缺的参数取控制文档的值（即默认）；未知或重复的参数仍拒绝。

我没有在本机复现出“全新实例里 CAB 加不上”；能复现的是上面第 2 条（旧状态里的 CAB 丢失）。如果在新建的轨道上 CAB 仍加不上，说明还有未找到的原因。

### 回归测试

- `editor_assets_actual_user_model_loads_live_at_another_rate_and_reports_latency`（用户素材组）：Deluxe Reverb 在 44.1／96 kHz 的运行中处理器上加载成功、有输出、上报延迟大于 0 且小于 4 ms；加 IR 不再改变延迟；移除模型后回到 0。
- `editor_project_saved_before_asset_bypass_existed_still_restores`：按旧版写法去掉 Cab 的参数条目后恢复，Cab 仍在、旁路为默认、冲激为 0.5；含未知参数的状态仍被拒绝。
- `juce_processor_latency_follows_a_rig_changed_while_running`（原 `..._runtime_change_rejection`）：17 帧 ↔ 0 帧的运行中切换被接受，应用并读取后宿主延迟随之变化。

### 教训

状态格式相关的改动（给已有模块类型加参数）必须带一条“旧状态仍可恢复”的测试；涉及采样率的功能必须在“已准备、非模型采样率”的处理器上测一次现场加载，而不只是离线渲染。

### `core_stress` 偶发失败

第二、三轮的整套运行中各出现一次 `core_stress` 失败（一次 desktop-amp-debug，一次 desktop-amp-asan，ctest 四路并行）。失败输出当时没有保存。之后单独运行 15 次、ASan 整套再运行 2 次均通过。原因未查明，不能排除与本轮改动有关；下次出现时须保存输出。

## 本人确认（同日，第三轮安装之后）

本人在 Logic 中确认：“声音都跑通了，拖动模块也 ok 了”。这是对 AMP／CAB 加载出声与拖动重排的总体确认；没有逐项记录所用模型、IR、工程采样率，也不包含音质评价、自动化、工程保存重开、CPU 占用或延迟补偿的确认。

## 第四轮反馈（同日）：保存重开后链路消失

本人报告：保存、退出、重新打开后链路都没有了，界面显示 “The loaded rig cannot be edited here yet”。

### 原因（已在测试中复现）

宿主恢复工程状态后，新 Rig 已准备好并排队，要等音频线程的下一个块才生效。Logic 对停止状态下未选中／无输入的轨道不送音频块，于是这个“等待”可以无限期持续。此时：

1. `readEditorState` 报告的是仍在运行的旧 Rig（默认链）且 `supportedGain=false`，编辑器于是不画链路并显示“不可编辑”。链路并没有丢，开始播放或选中该轨后会出现。
2. **更严重**：此时保存工程，`saved()` 按设计写入“已应用的 Rig＋recoveryDraft”，即旧的默认链加一份草稿；草稿重开时不会自动应用，界面也没有恢复草稿的入口。也就是“打开工程 → 没播放 → 保存”会真的丢失链路。

不能确定本人这次遇到的是 1 还是已经发生了 2。

### 修正

- 处理器记住最近一次发布给引擎的 Rig（`awaited`）。当等待中的请求是宿主恢复的状态时，`readEditorState` 报告这份 Rig（只读，不发编辑令牌）；编辑器自己发起的修改在生效前仍显示已应用的 Rig（原有约定，`editor_routing_prepared_swap_applies_at_audio_boundary_and_follows_buses` 覆盖）；编辑器把它半透明画出来，并提示 “Waiting for audio from the host: start playback or select this track to finish loading”。
- `saved()`：若等待中的请求正是宿主恢复的那一份，且已完整准备（ready／commitQueued），保存时原样写回这份状态（宿主参数取当前值）。
- 范围限定：只针对宿主恢复。编辑器在无音频时发起的编辑仍按原设计保存为“已应用＋草稿”；草稿的恢复入口仍未实现。这偏离了平台设计文档 “pending 的文档只作为 recoveryDraft 保存” 的字面表述，理由是宿主恢复的状态本来就是工程已保存的内容，且已通过完整准备。

### 回归测试

`editor_restored_project_is_shown_while_the_host_runs_no_audio`：已准备的处理器恢复含 Cab 与 Delay 的状态且不送任何音频块——链路、格子、参数值可见，模块按钮可见但禁用，添加与调参被拒；此时保存并在第三个实例恢复，链路仍在；送一个音频块后转为可编辑。

### 未验证

未在 Logic 中确认。若本人之前已经在“等待”状态下保存过工程，那份工程里的链路已被默认链覆盖（草稿仍在状态里，但目前没有界面可以取回）。
