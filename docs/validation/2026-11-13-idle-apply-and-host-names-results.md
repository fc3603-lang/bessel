# 2026-11-13 宿主不送音频时应用编辑；宿主参数显示真实名称

基于提交 `26b32fc` 之后的工作树。

## 一、宿主不送音频时应用编辑

### 用户反馈

Logic 中“添加模块就会卡死”，底部显示 “Applying rig - Gain editing paused”“Waiting for audio from the host to apply this chain (start playback or select the track)”。

### 原因

链路编辑、参数与自动化映射都在下一次音频块里生效。Logic 在走带停止且该轨未被选中时不向插件送音频块，于是编辑一直处于等待状态，编辑器既不给新的编辑令牌，也不显示新链路。此前（`fcbfdfc`）只处理了“工程恢复后一直等待”时的显示与保存，没有处理编辑。

这是按界面文字与代码路径推断的原因；没有在 Logic 里抓到当时是否确实没有音频块。若有音频时也会卡住，本修改不会起作用（此时不会触发空闲应用），需另行诊断。

### 做法

- `BesselProcessor::readEditorState()`（编辑器轮询）发现有东西在等音频块（图未应用、有已投递未应用或积压的控制命令），且自上次轮询以来宿主没有送过音频块，持续超过 `idleApplyMilliseconds`（默认 250 ms）后，自己用静音块运行引擎，直到不再等待（最多 16 块）。
- 仍然只有一个音频消费者：`consumer` 原子量在“宿主音频回调”和“空闲应用”之间互斥。音频回调抢不到时**不等待**，该块输出静音后返回；这只会发生在宿主恰好在空闲应用的那一瞬间恢复送音频时。
- 空闲应用走与 `processBlock` 相同的 `render` 路径（恢复门控、宿主参数事件、回写都一致），但不发布电平表、不喂调音表、不读宿主走带。
- 离线渲染（`isNonRealtime()`）时不做空闲应用。
- 静音缓冲在 `prepareToPlay` 里分配。空闲应用在消息线程上、持有处理器主锁时运行；prepare／release／销毁同样取主锁，不会与之并发。

### 测试

`editor_edits_apply_while_the_host_sends_no_audio`（`editor_effects`）：关闭空闲应用时编辑保持等待（复现用户看到的状态）；打开后不调用 `processBlock`，连续完成“添加模块 → 再添加 → 改参数 → 分配自动化 → 再改被自动化的参数 → 撤销”，每一步之后都拿得到编辑令牌；保存重开链路一致；音频恢复后冲激响应是期间搭好的链路（2 ms 延迟、混合 0.5 → 第 96 帧为 0.5）。

其余桌面测试自己逐块推进音频并断言“等待音频”的状态，所以在两个测试程序里把 `idleApplyMilliseconds` 设为 −1。通过已构建插件包加载的格式测试与 AU 探针使用默认值 250 ms。

### 未验证与限制

- **没有在 Logic 中确认卡住的现象消失**，也没有确认当时确实是无音频。
- 没有测试“空闲应用进行中宿主恢复音频”这一瞬间（靠原子量互斥保证，TSan 配置下的新测试只覆盖单线程顺序）。那一块输出静音，理论上可听到一次短促的中断。
- 编辑器关闭时不会触发空闲应用（没有轮询）；此时没有编辑入口，工程恢复的保存此前已处理。
- 空闲应用在消息线程上运行引擎：链路里有 NAM 时每次最多 16 个块的计算会占用界面线程，没有测量耗时。

## 二、宿主参数显示真实名称

此前宿主（自动化菜单、控制器分配）里 128 个参数都叫 “Host Slot NNN”，数值显示 0…1。

- `HostParameter::describe`：已映射的槽报告“模块名 + 参数名”（与编辑器里相同的称呼，如 “3-Band EQ Mid”“Digital Delay (delay2) Mix”），数值按参数的物理单位显示（“7.5 dB”“2600 Hz”，开关量显示 On／Off），并能从这些文字解析回数值。未映射的槽与固定给 Gain 的 001 保持原名与 0…1。
- 名称由 `readEditorState()` 根据所显示的链路得出，在放开主锁之后设置；有变化时 `updateHostDisplay(parameterInfoChanged)`。工程恢复后通过消息线程上的一次延后调用刷新，不要求编辑器打开。
- 模块与参数的称呼移到处理器的 `editorModuleTitle`／`editorParameterCaption`，编辑器与宿主名称共用。
- 参数 ID、数量、归一化取值都没有变，已保存的自动化数据不受影响。

### 测试

`editor_automation_names_host_parameters_after_their_targets`：分配四个映射（含同类型的第二个模块与开关量）后的名称、截断、按量程手算的文字（EQ mid −15…15 dB：0.75 → “7.5 dB”；mid_freq 200…5000 Hz：0.5 → “2600 Hz”）、文字解析、只在变化时通知宿主一次、已准备与未准备两种状态下恢复工程后的名称、释放映射与移除模块后槽名复原。

### 未验证

- **Logic／Cubase 是否刷新显示没有验证**：JUCE 的 AU 封装会发出参数列表与参数信息变更通知，但宿主是否即时更新自动化菜单里的名称因宿主而异，可能要重开菜单或重载插件。
- 工程恢复后的延后刷新依赖消息循环；测试里没有消息循环，只测了它调用的同一函数。
- 开关量仍以连续参数报告给宿主（未声明步数），宿主里显示为滑块而非开关。

## 矩阵结果

core-debug／asan／tsan 各 31/31；desktop-amp-debug／asan／tsan 各 46/46；desktop-macos-debug 42/42。desktop-amp-release 42/43：`core_stress` 的 `control_lifecycle_test.cpp:191` 偶发失败一次，单独重跑两次为一败一过——这是此前已定位、修复尚在未合并分支 `claude/focused-feistel-31790f` 上的既有竞争，与本次改动无关。AU 探针 PASS，`auval -v aufx Bssl Hnkl` SUCCEEDED，已覆盖安装到用户授权的组件目录。

第一轮矩阵里 `juce_processor_meter_snapshot_coherent_during_audio` 在四个桌面配置失败：重构 `render` 时电平表发布对象被临时构造并立即析构，在处理前就发布了数值。已修正后重跑为上述结果。
