# Logic Pro AU 验收清单

状态：已在授权范围内安装 AU、严格 auval、扫描及操作 Logic Pro 11.2／build 6306。工程恢复、48／96 kHz 左右脉冲、96 kHz 常量连续导出、双实例状态，以及真实 mono 96 kHz 和起点 Read 自动化已有逐样本证据。自动化只覆盖有限起点及 64-frame 平滑，不含任意时间点或实时回放。48 kHz 连续导出仍失败，系统 Apple AU 也能复现。实际 aux=2main-aux 的首次与保存重开亦全样本通过，见 [侧链续验](../../docs/validation/2026-11-09-m4-logic-aux-results.md)。非零延迟补偿、Cubase 和物理实时项仍待验，M4 未放行。当前身份见 [AU 布局与 Logic 续验](../../docs/validation/2026-11-09-m4-au-layout-results.md)，原失败及对照见 [此前 Logic 实测记录](../../docs/validation/2026-11-09-m4-logic-results.md)；下表继续作为完整待验标准，不能因部分通过整体勾选。

| 操作 | 可观察结果／证据 |
| --- | --- |
| 授权后安装隔离开发 AU，并触发目标扫描 | 记录复制源／目标、原有文件处理、实际扫描日志、AU 标识 Hnkl/Bssl；无静默覆盖 |
| 新建空工程，导入自生成 0.25 浮点 WAV，插入开发 AU | 无编辑器也能处理；统一采样率、声道、无额外效果；记录工程和导出设置 |
| 默认首槽 0.53125，导出；改 0.515625，平滑结束后导出 | 实际样本分别为 0.25、0.125，误差 ≤1e-6；检查静音、有限值与声道；导出文件哈希 |
| 写入首槽自动化并回放，加入第二实例 | 控制正确实例；第二实例不串值；宿主显示与声音一致；记录回放／导出 |
| 保存工程、关闭实例／工程、重开且不打开编辑器 | 恢复参数与音频；首个有效输出为保存音色，不能先泄漏默认音色；记录工程和新导出 |
| 48／96 kHz，主单／双声道、可用辅助输入，不同宿主块长 | 可支持的布局输出正确；不支持布局明确拒绝；宿主可选块长和实际处理块分开记录 |
| 离线 bounce 与实时 bounce，关闭工程／重复销毁 | 样本与状态符合预期，无崩溃或挂起；实时 bounce 需要另行音频授权 |
| MIDI 试验版：把暂存的 `BESSEL Development MIDI.component`（aumf）放进 Logic 后，看它能否插在音频轨的音频效果槽上，以及插件窗口顶部能否选择 MIDI 来源（某条软件乐器轨或外部输入） | 记录能放在哪种轨道的哪个槽位，能否同时用侧链进 IN2，在 M 学习、拧控制器、发 PC 时是否生效。据此决定继续 aumf，还是改用宿主参数（路线图取舍 4）。原来的 `BESSEL Development`（aufx）不受影响。待本人验证 |
| 演奏控制（第 11 步）：aufx 版中使用 Channel A–D、Scene Ignore、Modifier（LFO、包络跟随、序列器）和宏旋钮；切换 Scene、保存工程、关闭再重开 | Channel 随 Scene 切换、Ignore 的模块在各 Scene 中不变；Modifier 的节奏在 Logic 的不同缓冲区大小下相同；包络跟随只跟主输入，侧链 IN2 不影响它；重开后都在。aufx 不收发 MIDI，场景 MIDI 需在 aumf 试验版中试。待本人验证 |
| 演出（第 12 步）：在 aufx 版中打开 Live，用屏幕上的开关走 Setlist（aufx 不收 MIDI，外接脚踏只能在 aumf 试验版或独立版用）；给一个预设的 Performance 页加两个参数并设上下限，保存预设再载入 | 段落切换正确；Performance 页的滑杆只在上下限内动，随预设保存与载入；关闭工程再打开，Song 和布局仍在库里。待本人验证 |
| 菜单栏：依次打开 Preset、Block、Tools、Settings，各选一项（如 Settings → Day、Block → Bypass、Tools → Tuner） | 菜单平铺、无子菜单；所选项生效（宿主把选择回传给插件）；打勾与当前状态一致 | 待本人验证 |
| Settings 菜单 → Global Setup…：打开编辑器里的 Global Setup 页，改 A4、Mute／Thru、窗口大小 125%、打开小调音表；关闭编辑器再打开另一个工程的 BESSEL | 设置在所有窗口里一致；新窗口按 125% 打开；顶栏显示小调音表读数；Restore defaults 恢复。宿主自动化的旁通参数用脚踏切换时（Cubase／aumf），宿主的自动化读数随之改变。待本人验证 |
| 玻璃模块：悬停、按下、选中模块 | 动画流畅、静止后不再耗 CPU | 待本人验证 |
| 四条轨道（12-01）：在 A 轨道两个模块之间的间隙单击，选 Split to track B；把一个模块拖到 B 轨道；拖动 M 菱形到更右的间隙；选中 S，Mode 切到 Crossover，拧 Crossover；右键 S 选 Remove Split, keep track B modules；再撤销 | 菜单平铺且所选生效；B 轨道出现 “from A”／“to A”；加 Split 时音量不突跳（新 Merge 两路各 0.5），双击 Merge 电平旋钮回到 0.5；M 拖不到 S 左边；Crossover 切换无爆音；移除后模块回到 A 轨道、声音连续；撤销恢复；保存工程重开后保持 | 待本人验证 |
| 轨道输入／输出：右键 B 轨道的 IN 标记选 IN 2（侧链），再右键它的 OUT 标记选 OUT 2 或 Merge into track above；右键 A 轨道 OUT 选 To track below；再撤销 | IN 2 画在 B 轨道旁，主输入照常出声；串联时 A 的末端接 B 开头、OUT 移到 B；撤销恢复；保存工程重开后保持 | 待本人验证 |
| 辅助输入：插一个 Vocoder，在卡片里把 Mod 选 IN 2（侧链） | 模块上方出现 “SC: IN 2”，网格上不画线；侧链说话时出声 | 待本人验证 |
| 旧工程：打开 12-01 之前保存、用过画线／Split／Merge 的 Logic 工程；选中整理出来的 Split／Merge，点 Convert，再撤销 | 声音与以前相同、工程不算修改；能整理的显示为轨道，整理出来的 Split／Merge 旋钮变灰、显示 “Older routing format …” 和 Convert，Convert 后旋钮可用、声音不变，撤销一步回去；整理不了的显示 “Routing locked …” 并照原样播放，仍可换模块文件 | 待本人验证 |
| OUT 静音与单声道：选中 OUT1，把 Mute 拧到 On，再拧回；Stereo／Mono 切到 Mono（立体声轨） | 静音时无声、OUT1 变红并写 MUTED，恢复时无爆音；Mono 时左右相同；保存工程重开后保持 | 待本人验证 |
| 新布局：全屏或拉宽窗口；单击空格再右键；点 Tap 四下 | 圆形不变形、色带铺满；单击只高亮空格，右键（及双击、Add module...）出添加菜单且所选生效；宿主播放时 Tap 不可用并显示宿主速度 | 待本人验证 |
| 可视 EQ 与 Global EQ（Phase 5）：插一个 Parametric EQ，拖动曲线上的点、Option 拖动、滚轮、双击空白、右键点选类型；把一个频段的 Freq 设为宿主自动化，写一段自动化再回放；选中 OUT1，切到 Global EQ (this machine) 标签并改动，再打开 Tools → Global EQ... | 曲线与旋钮一致、改动可听且平滑（Parametric EQ 模块的频段开关／类型／斜率切换未测是否咔嗒；独立版 Global EQ 实测开关与 Peak↔搁架切换无咔嗒，高通／低通与斜率切换有咔嗒，待决定）；一次拖动在 Logic 里是一次撤销／一段自动化；回放时旋钮和点随自动化走、频率读数正确；Global EQ 在插件里不改变声音（说明写 Standalone only），保存工程重开后预设与工程里没有它，独立版里同一台机器的设置仍在 | 待本人验证 |
| DI 试听（Phase 6）：Tools → DI Audition，Load DI 选一段自己录的干 DI，Play，拖 Loop 两端；Capture A，换个箱头 Capture B，Hear A／B，开 Match，最后 Adopt 或 Reset；之后保存工程并重开 | 打开工程不会自己播放；播放时轨道输入被静音、Loop 回绕无咔嗒；A／B 切换与 Match 后音量接近；Reset 回到原音色；保存的工程与预设里没有 DI、补偿和 A／B；Adopt 后 OUT 电平变了（记下能否用 Logic 撤销）；导出（离线）不含 DI | 待本人验证 |
| 有延迟测试 Rig，双轨同源比较 | 宿主补偿对齐；主动处理期间延迟变化按当前拒绝策略报告，不把 Gain 的零延迟代替此项 |

关闭本轮创建的工程及进程，保留日志、输入／输出、工程、版本和包身份。实际播放前先确认声卡、监听环境与允许音量。
