# IN／OUT 设置：静音、立体声／单声道、电平表（2026-11-27）

分支 `feature/generic-graph`，接在同日“玻璃模块、连线点、IN／OUT 行”之后，未提交。

## 改动

- **OUT 设置**：`utility.output` 新增 channel（Stereo／Mono）和 mute（Off／On），定义在 `effectParameters`／`effectParameterChoices`。新的 `OutputProcessor`：Mono 把两声道的半和送到两个插孔；静音约 5 ms 斜坡，停在正好 0／1；新计划（加载预设、恢复工程、图编辑）第一块之前收到的设置立即生效，被静音的 OUT 不会漏出淡出。默认值逐样本不变，预设 schema 不变（仍为 9）。
- **引擎**：输出端点没有端口，引擎给它一块自己的输出缓冲（计入样本预算），端点处理器写入后再拷到接口。
- **处理器**：OUT 端点参数交给编辑器（单声道 OUT 不列 Stereo／Mono）；宿主自动化时显示宿主的值（与 IN 相同）。每个 IN／OUT 总线的峰值：IN 在处理前测（缓冲是就地处理的），OUT 在处理后测，经 `MeterFrame::inputPairPeaks／outputPairPeaks` 读出。
- **编辑器**：选中 OUT 电平时旁边显示 Stereo／Mono 与 Mute 旋钮；被静音的 OUT 在网格上画红并写 MUTED；每个已用的 IN／OUT 下有一条小电平表。
- **未改**：IN／OUT 电平范围仍为 −60 到 +24 dB；IN 的“配对”就是已有的声道设置（左／右／平均／立体声）。

## 检查

- core-debug 31/31（新增 `output_endpoint_mono_and_mute`：默认逐样本不变、Mono 为半和、加载前静音从第一个样本起为 0、播放中静音淡出至少半个斜坡后正好 0、恢复后正好原样、无分配；样本预算测试改为 11×128，Modifier 测试使用 128 参数上限）。
- desktop-macos-debug 44/44，desktop-amp-debug 48/48，desktop-macos-asan 编辑器与处理器 6/6（新增 `editor_output_mute`：静音无声、编辑器显示、工程保存后无音频恢复、恢复后第一块即无声）。
- checker 审查证实的三个问题已修：新计划下静音 OUT 漏出约 5 ms、IN 电平表测到的是输出、宿主自动化的 OUT 设置在编辑器里显示存储值。
- 离屏截图 `16-out-muted` 只作自查。

## 未验证／已知

- 原生窗口、Logic、Cubase；宿主行已加入 `tests/host/`。
- 每个端口的电平表没有自动测试，只有截图自查。
- Scene 会记住 mute／channel（和其他参数一样），切换 Scene 可能改变静音状态，这是现有 Scene 规则的结果，未另做限制。
- 硬件项（阻抗、幻象电源、话放、表情踏板校准、SEND／RETURN、耳机、USB 路由）等硬件阶段；MIDI THRU 与“收到的 MIDI 永远不转发”冲突，等本人决定。
