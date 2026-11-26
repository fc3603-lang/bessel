# 独立版验收清单

无真实设备的检查可直接运行暂存开发包 `--verify-closed` 及 CTest。物理声卡检查仍待具体授权；本轮没有点击 Enable audio。

| 操作 | 可观察结果／证据 |
| --- | --- |
| 新启动真实暂存 App | Audio off；Enable／Disable 初始禁用，无设备工厂创建／打开；记录画面及包哈希 |
| 修改设备名、采样率／块长／声道后 Apply settings | 仍 Audio off，状态 Settings ready，Enable 可用；不会因 Apply 自动发声 |
| 实际 bridge 离线测试 | mono→mono、mono→stereo、stereo→stereo、原位指针置换、缺失输入、超大分段、零帧输出符合参考；受检分配／释放为零 |
| 授权并确认声卡、监听音量后 Enable | 仅此动作枚举／创建设备并开流，状态反馈明确；记录实际选中设备／规格／通道与权限结果 |
| Disable 后更换声道／采样率，再 Apply／Enable | 回调先停止，再释放处理器与关闭设备；同一实例可切换内建默认路由 |
| 无效设备、权限拒绝、设备忙、拔插与再次启用 | 清晰错误，不把失败当运行中；只清理本次打开的资源；实际驱动结果须独立记录 |
| 48 kHz／128 帧固定负载长时运行 | 记录真实回调分布、最大值、dropout、资源与监听意见；当前模拟或离线测试不能替代 |
| Global Setup 把 IN1–IN4／OUT1–OUT4 分别设到不同声卡通道，Apply 后 Enable | 只打开用到的通道；在对应声卡输入拨弦，只有对应 IN 的读数变化；每个 OUT 只从设定的声卡输出出声；两个 OUT 设到同一输出时显示“summed”并且两路叠加。待本人验证 |
| 主对为 Stereo to Stereo；IN 标记选中后调“Channel”为 Left／Right，只向声卡右路送信号 | Left 无声、Right 有声、Stereo 只有右边；门限从最低（关闭）调高，最轻的拨弦能否开门。待本人验证 |
| Global Setup 填 MIDI input 设备名，Apply、Enable；在旋钮旁点 M，再拧控制器 | 详情行显示 MIDI 设备；M 变成 “M<CC 号>”；旋钮到达当前值后随控制器变化；Control Map 列出这条映射。待本人验证 |
| MIDI > Control Map：在一行的 Min 输入 100，按 Tab 到 Max 输入 0，再点行外 | Tab 时不提交；离开该行后范围变为 100→0（控制器反向）；Esc 恢复已应用的值；输入中拧控制器，输入不丢；编辑器忙时按 Return，记录输入是否保留。待本人验证 |
| 宏和 Modifier 的设置框（速率、步进、起音／释音等）：输入后按 Tab、Esc、Return，再点框外 | Return 和点框外提交；非法数字恢复为已应用的值；Esc 恢复已应用的值。待本人验证 |
| Global Setup 填 MIDI output 设备名（与 MIDI input 不同），Apply、Enable；开 Scene，给 Scene 2 加 PC 和 CC，切换 Scene，用 MIDI 监视器看该输出口 | 进入 Scene 2 时依次收到这两条，通道、数据、顺序正确；控制器发来的 MIDI 不出现在输出口；输出与输入同名时可以 Apply，详情行提示“设备若回送输入，场景 PC 会回来变成换预设”。待本人验证 |
| 锁定式脚踏：Live 里给它的开关打开 Latch（若该开关有长按，先改成 Nothing）；踩、再踩 | 每踩一次都执行短按动作，没有长按。替身开关：在第 2 页给一个开关选 “Same as page 1 switch 1”，踩它与踩第 1 页的开关效果相同。预设专用布局：载入一个预设后在 Live 选 “This preset: …”，换到别的预设再回来，布局随之切换；没有设专用布局的预设不改变当前布局。待本人验证 |
| 设备页：改采样率／缓冲后看详情行，Apply、Enable 后再看；打开 Mute output；点 Clear peaks；点 Tuner and display...，把窗口大小设为 125%，关闭 App 再打开 | Apply 前显示 “Now … After Apply …”，Enable 后显示 “Actual: ” 设备读回的值；Mute 时所有输出静音、输出读数标 “muted”，重开 App 不静音；Clear peaks 清掉 max 读数；窗口按 125% 打开，改 A4 等其他设置不改变手动调过的窗口大小。待本人验证 |
| 控制器发送 Program Change 0 和 1 | 分别调出预设库的 001 和 002；发送超过 119 的 PC 时不动作。待本人验证 |
| 演出（第 12 步）：选好预设库，点 Live；新建 Song，载入两个预设各点一次“Add section”；新建 Setlist 并加入该 Song；右键第一个开关设为 Next section、长按设为 Song start，在第一个开关的 CC 框填脚踏的 CC 号；踩、长踩、在屏幕上点 | 每踩一次进入下一段（同一预设内只换 Scene，换预设时直接在该段的 Scene 中打开）；长踩回到本曲开头；页面开关换页；调音开关打开／关闭调音表；该 CC 原有的 Control Map 条目标为“不生效”。待本人验证 |
| Global Setup：IN1 输入校准 +6、打开监听 EQ（第二段 1000 Hz +6 dB），关闭 App 再打开 | 输入表读数与声音随之变化；重开后设备选择、校准、EQ 和调音表 A4 都还在，且音频仍是关着的，需要点 Enable。Restore defaults 把校准、EQ 和调音表恢复默认，设备选择不变。待本人验证 |
| Live 的备份：Back up... 存到桌面，换一个空库后 Import... 这个备份；再把第 5 个位置存成别的声音后重新导入 | 第一次全部导入；第二次预览里第 5 个位置标为“replaces …”且默认不勾，勾上后才替换；缺失的 IR／NAM 文件在预览里列出；完成后列明成功／跳过／失败。待本人验证 |
| 关闭 App | 本轮设备／回调停止，无残留本轮进程；保留日志和设置 |

设备名仍是手填文本；声卡通道名只在 Enable 之后显示（Enable 之前不枚举设备）。
