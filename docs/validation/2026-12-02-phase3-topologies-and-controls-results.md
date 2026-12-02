# 2026-12-02 第 3 阶段：电路拓扑分核与型号专属旋钮（切片 3A：箱头）

基于提交 `b9d3fdf`。本记录先写设计（本人可否决），实现与验证结果在后面各节补上。所有型号只描述电路拓扑与声音设计目标，不是对任何实物的仿真，也没有与实物对比。

## 一、设计：十套拓扑核

原有三款通用箱头（`head.clean`／`head.edge`／`head.high_gain`）仍由原来的结构处理，参数与声音逐样本不变。57 款精选箱头改由新的拓扑核处理（`src/modules/amp/amp_topologies.cpp`）。各核的差别在电路结构上，不只是均衡偏置：

| 核 | 音调网络 | 前级 | 后级与负反馈 | 特色 |
| --- | --- | --- | --- | --- |
| A 美式黑面／棕面 | 耦合式三旋钮无源网络（宽中频凹陷），接在第一级之后 | 两级、偏置居中、余量大 | 推挽、中等负反馈、硅整流小下垂 | 亮音电容随音量减弱 |
| B 粗花呢 | 单旋钮高切网络（或没有；10、11 用三旋钮网络，粗花呢取值） | 两级、早破 | 阴极偏置推挽或单端（偶次谐波），整流管大下垂，偏置随信号漂移造成压缩 | 两通道跳线音量 |
| C 英式甲类 | 两旋钮互动网络（中频固定），接在前级之后 | 一至三级 | 无负反馈，没有 Presence；后置 Tone Cut 高切（顺时针更暗） | 偶次谐波较多 |
| D 英式经典 | 耦合式三旋钮网络（英式取值），接在前级之后 | 冷偏置削波级（不对称）级联；部分型号加二极管辅助削波 | 推挽、负反馈带 Presence（部分带 Resonance） | 两通道跳线音量（老款） |
| E 精品 | 美式取值网络，可旁通（PAB） | 两至三级；主奏型号另加一个过载级，Ratio 调过载占比 | 推挽、中等负反馈 | Bright、Deep、Jazz／Rock 开关 |
| F 魔改英式 | 现代取值网络，接在前级之后 | 两至四级冷偏置高动态 | 推挽、负反馈带 Presence 与 Depth | Sat（加二极管削波）、Fat（低中频） |
| G 现代双模式 | 现代取值网络 | 四级 | Vintage 型号负反馈较多（顺滑），Modern 型号负反馈少、Presence 范围大、低频谐振强；Rectifier 开关在整流管（大下垂）与二极管（紧）之间切换 | |
| H 前置网络＋五段图示 | 美式取值网络放在过载级之前（Bass 开大会发糊） | 四级 | 推挽、负反馈 | 后置五段图示均衡 80／240／750／2200／6600 Hz，可开关 |
| I 高增益多级 | 现代取值网络，接在前级之后 | 五至六级冷偏置，级间高通较高（低频紧） | 推挽、负反馈带 Presence 与 Resonance／Depth | 部分型号有 Aggression 开关 |
| J 贝斯／晶体管／录音室前级 | 有源两段搁架（Baxandall 式）＋中频峰；贝斯型号的耦合高通低至约 35 Hz | 贝斯：一至两级；晶体管：线性；前级：一级 | 贝斯：推挽；晶体管：无下垂、接近线性、硬限幅；前级：无后级 | Ultra Lo／Ultra Hi；晶体管型号有 Bright 与内置合唱开关 |

## 二、设计：57 款型号的核与 Main 旋钮

每个参数 ID 在所有箱头里含义、范围和显示名都一样。Main 页只放该型号原型面板上的旋钮。另外有两个分页：

- **GEQ 页**：只在 H 核型号上出现，含 `geq_80`／`geq_240`／`geq_750`／`geq_2200`／`geq_6600`。
- **Expert 页**：所有型号都有，含 `ex_input`（输入修整 dB）、`ex_low_cut`（前置低切）、`ex_sag`（电源下垂）、`ex_bias`（偏置）、`ex_feedback`（负反馈）、`ex_speaker`（扬声器负载）、`ex_power`（后级开关）。57 号的 Main 里已有 Low Cut，它的 Expert 页就不再有 `ex_low_cut`。

参数名称说明：`volume`／`gain`／`pre_gain` 都是前级驱动（按原型面板的叫法）；`normal`／`bright_vol` 是两通道跳线的两个音量；`master`／`post_gain` 是总音量（后级驱动）；`low`／`high` 是部分高增益型号面板上的 Bass／Treble；`depth`／`resonance` 是负反馈低频谐振；`tone` 是单旋钮高切；`cut` 是甲类的后置高切。

| 序号 | 名称 | 核 | Main 旋钮 |
| ---: | --- | --- | --- |
| 01 | Bsmn 64 Bass | A | volume, bright, treble, mid, bass, level |
| 02 | Dlxe Vrb 64 | A | volume, bright, treble, bass, level |
| 03 | Twyn Vrb 67 | A | volume, bright, treble, mid, bass, level |
| 04 | Prncetn Vrb 67 | A | volume, treble, bass, level |
| 05 | Supr Vrb 63 | A | volume, bright, treble, mid, bass, level |
| 06 | Brwn Dlxe 6G2 | A | normal, bright_vol, tone, level |
| 07 | Bluz Jnr 16 | A | volume, treble, bass, mid, master, fat, level |
| 08 | Chmp Twd 5F0 | B（单端） | volume, level |
| 09 | Twd Dlxe 5E2 | B | volume, tone, level |
| 10 | Twyn Twd 5F7 Brt | B | bright_vol, treble, mid, bass, presence, level |
| 11 | Bsmn Twd 58 Jmp | B | normal, bright_vol, treble, mid, bass, presence, level |
| 12 | Sopro 1963T Trem | B | volume, tone, level |
| 13 | Dv14 FTR38 Clean | C | volume, treble, bass, cut, master, level |
| 14 | Voks AK16 TB | C | volume, treble, bass, cut, master, level |
| 15 | Voks AK31 TB | C | volume, treble, bass, cut, master, level |
| 16 | Voks AK31 Hot | C | volume, treble, bass, cut, master, level |
| 17 | Matshls DC-31 | C | volume, treble, bass, cut, master, level |
| 18 | Dok Ze MZ-39 | C | volume, treble, mid, bass, cut, master, level |
| 19 | Hyvat DR104 Norm | D | normal, bass, treble, mid, presence, master, level |
| 20 | Brit JTN 46 | D | normal, bright_vol, presence, bass, mid, treble, level |
| 21 | Plx 1958 Jmp | D | normal, bright_vol, presence, bass, mid, treble, level |
| 22 | Brit JVN 411 OD1 | D | gain, bass, mid, treble, presence, resonance, master, level |
| 23 | Orenj Rkrvb 51 | D | gain, bass, mid, treble, master, level |
| 24 | Brit JCN 801 | D | gain, bass, mid, treble, presence, master, level |
| 25 | Brit JCN 901 B | D（二极管辅助削波） | gain, bass, mid, treble, presence, master, level |
| 26 | Brit Jubl 2554 | D | gain, bass, mid, treble, presence, master, clip, level |
| 27 | Dmbl OvSp 101 Cln | E | volume, treble, mid, bass, bright, deep, rock, pab, master, level |
| 28 | Dmbl OvSp 101 Lead | E（加过载级） | volume, od_drive, ratio, treble, mid, bass, deep, pab, master, level |
| 29 | Meso LnStr 51 Cln | E | gain, treble, mid, bass, master, level |
| 30 | TuRok J36 | E | volume, treble, mid, bass, bright, master, level |
| 31 | Buda Twnmstr 19 | E | volume, treble, mid, bass, level |
| 32 | KAA 3P SE Lead | E（加过载级） | gain, treble, mid, bass, master, level |
| 33 | Frdmn Shrly 41 | F | gain, bass, mid, treble, presence, master, level |
| 34 | Trenrek Xprs 36 | F | volume, treble, mid, bass, presence, level |
| 35 | Bogmr Ecsty 102 Blue | F | gain, bass, mid, treble, presence, master, level |
| 36 | Bogmr Shva 81 Lead | F | gain, bass, mid, treble, presence, master, level |
| 37 | Frdmn BE-101 | F | gain, bass, mid, treble, presence, depth, master, sat, fat, level |
| 38 | Frdmn HBE-101 | F | gain, bass, mid, treble, presence, depth, master, sat, fat, level |
| 39 | Sldno SLD-101 Lead | F | gain, bass, mid, treble, presence, depth, master, level |
| 40 | BdKat Hot 31 | F | gain, bass, mid, treble, master, level |
| 41 | Meso Rctfr 102 Vint | G（Vintage） | gain, bass, mid, treble, presence, master, rectifier, level |
| 42 | Revx Gnrtr 121 Prp | I | gain, bass, mid, treble, presence, depth, master, aggr, level |
| 43 | Meso Rctfr 102 Mod | G（Modern） | gain, bass, mid, treble, presence, master, rectifier, level |
| 44 | Bogy Mk IIC1 | H | gain, treble, bass, mid, presence, master, geq_on, level ＋ GEQ 页 |
| 45 | Bogy Mk 5R Red | H | gain, treble, bass, mid, presence, master, geq_on, level ＋ GEQ 页 |
| 46 | Pvy Blok 5151 | I | pre_gain, low, mid, high, resonance, presence, post_gain, level |
| 47 | Pvy 6506P Lead | I | pre_gain, low, mid, high, resonance, presence, post_gain, level |
| 48 | Erpt 5152 Blue | I | gain, low, mid, high, resonance, presence, master, level |
| 49 | Bogmr Ubrshl 121 | I | gain, bass, mid, treble, presence, depth, master, level |
| 50 | Dezel VX4 Ch3 | I | gain, bass, mid, treble, presence, depth, master, level |
| 51 | Angl Pwrbl 101 | I | gain, bass, mid, treble, presence, depth, master, level |
| 52 | Ampek SV7 Bass | J（贝斯） | gain, bass, mid, mid_freq, treble, ultra_lo, ultra_hi, master, level |
| 53 | Ampek Prtflx B16 | J（贝斯） | volume, treble, bass, level |
| 54 | Orenj AD201 Bass | J（贝斯） | gain, bass, mid, treble, master, level |
| 55 | Meso Bass 401 | J（贝斯） | volume, bass, mid, treble, level |
| 56 | Rolnd JZ-121 | J（晶体管） | volume, treble, mid, bass, bright, chorus, level |
| 57 | Studio Tube Pre | J（录音室前级） | gain, low_cut, bass, mid, treble, level |

与提示里例子不同的地方：

- Main 旋钮按原型面板的实际配置取，没有照抄例子。例如 03／05 没有 Master；07 的 Fat 是开关；06 的面板是两个音量加一个 Tone。
- 39 号型号的前级驱动沿用 `gain` 这个 ID，显示为 “Gain”，不叫 “Overdrive”。原因是同一个 ID 在所有箱头里只能有一个显示名。
- 例子里的 Structure、C45、Jazz／Rock 等开关，只保留了上表列出的几个。

## 三、实现

- **新文件**：
  - `include/bessel/modules/amp_topologies.hpp`、`src/modules/amp/amp_topologies.cpp`：十套核、57 行型号表（核、级数、变体、Main 面板）、参数、DSP。
  - `src/modules/effects/effect_core.hpp`：从 `effects.cpp` 移出的共用构件（Ramp、带旁通淡变的 Effect 基类、RBJ 双二阶）。移动后、写任何新 DSP 之前，458 个渲染哈希全部逐字节相同（`outputs/2026-12-02-phase3a/split/`）。
- **`effects.cpp`**：只加了三处转接，参数、选项、注册都交给拓扑核。原有三种箱头仍由 `Head` 处理。
- **DSP 要点**：
  - 前级在 4 倍过采样下运行，用 IIR 抗混叠滤波，所以零延迟。
  - 每级都有：耦合高通、不对称三极管曲线（正向栅流限幅比负向截止更硬）、每级偏置（冷偏置级为负）、栅流引起的偏置漂移、Miller 低通。
  - 音调网络按核放在第一级之后或最后一级之后。
  - 后级分推挽、单端、晶体管、无后级四种。另有下垂、阴极偏置漂移（粗花呢的压缩）、负反馈：负反馈降低驱动并决定 Presence／Depth 的作用；负反馈越少，扬声器共振越明显。
- **每个型号的配音**：仍取自生成的 `HeadModel` 表（增益偏移、偏置、耦合与顶部低通、固定搁架与中频峰），所以同一核里的型号各不相同。
- **输出电平**：每个核有一个电平修正，单端粗花呢另减 3.5 dB。在渲染哈希用的两种输入下（`outputs/2026-12-02-phase3a/levels.txt`）：
  - 扫频：57 款 RMS 为 −17.4 至 −10.8 dB，原有三种是 −17.3 至 −14.2 dB；
  - 噪声：57 款为 −16.0 至 −11.2 dB，原有三种是 −19.6 至 −14.7 dB；
  - 峰值最高 −0.5 dBFS。
  - 所以新箱头比最响的原有箱头最多响约 3.5 dB，都不削波。各型号之间的音量平衡留待听音时调（第十节）。
- **三旋钮无源网络**：
  - 由 5 个节点的导纳矩阵（s 的多项式）用行列式求出传递函数，再用双线性变换得到三阶 IIR。
  - 只在三个电位器真正移动时重算；滑动时每 4 帧一次。
  - 电位器两端不低于阻值的 0.5 %（端电阻），避免 Bass 拧到底时网络突变。
  - 结构在中频的插入损耗按中间设置补回。
- **编辑器**：
  - `knobPages` 把 `geq_<Hz>`（GEQ）和 `ex_`（Expert）各自放在单独一页，即使旋钮总数不到一页；其他模块的分页不变。
  - `editorParameterCaption` 增加新 ID 的显示名（Expert 页去掉 `ex_` 前缀，GEQ 显示频率）。
- **生成脚本**：私人脚本 09／19 未改。它们重新生成的 `head_models.cpp` 与仓库逐字节相同。核的分配与面板写在 `amp_topologies.cpp` 的型号行里（手工维护），没有放进生成脚本（见第九节）。

## 四、Schema 10 迁移

- **冻结样本**：改动前，用 `b9d3fdf` 的构建写下 `tests/fixtures/v9-models/`，含 `models.preset` 和 `models.dawstate`。
  - 写入程序（临时，已移除）和 SHA-256 在 `outputs/2026-12-02-phase3a/`。
  - 内容：保留型号 6 个、被删型号 3 个（箱头 `head.m004`、驱动 `drive.m001`、混响 `reverb.m002`，用同长度 ID 替换并重算校验和写入）、原有箱头／驱动／混响各 1 个。
  - 带 Scene 值、Scene MIDI 绑定、宏、Control Map、宿主槽、Stomp、Channel、LFO Modifier、Performance 页限值。
- **原有冻结样本**：`v1-state` 至 `v7-controls`、`v9-routing` 里都没有目录型号，所以本次与它们无冲突，未重新生成。
- **换算规则**（`parameter_migration.cpp` 的 9→10 一步，每个型号一条，含 278 个被删箱头 ID，它们在这一步换成保留型号）：
  - 型号有的控制保留存储的值；但存的正是 schema 9 的旧默认值时，取新设计的默认值。保存的文件里每个值都存着，包括默认值；不这样做，甲类、单端、晶体管、Modern 型号都会带着旧的通用负反馈 50 打开，和新加入的同一型号声音不同；
  - 没有的丢掉（宿主槽失去目标，绑定、宏、Modifier 目标、Performance 控制随之去掉）；
  - 没有存储的参数取新设计的默认值；
  - 绑定范围、Performance 限值、宿主槽位置的端点按原值换算，不套用上面的默认值规则，以免范围两端颠倒；
  - 被删箱头 ID 比较的是它所换成的保留型号的 schema 9 默认值。schema 9 里它已经按保留型号打开、按存的值播放，所以存着自己旧默认值的被删型号，这些值照样保留，与 schema 9 下听到的一致；
  - 旧 Gain 映射到型号的前级驱动；有两个跳线音量的型号，两个都设上。
- **未变的部分**：Scene／Channel／Stomp 只保留它们原来存的值（改名的参数随名字走），不会因为丢掉的控制而多钉住新参数。
- **旧默认值冻结**：schema 9 的旧默认值（每个型号的 Gain／Master／Sag／扬声器）冻结在 `parameter_migration.cpp`，不读当前表。
- **新增换算的容器**：`Step::document` 现在也换算 Channel、Modifier 目标和 Performance 页。这些容器出现在上一次改值的迁移之后，以前不需要。
- **解码顺序**：先逐步迁移（被删箱头在 9→10 时换型并换算），然后 `replaceRetiredModels` 照旧替换被删的驱动和效果型号。
- **原有测试的改写**：`legacy_v9_routing_opens_plays_and_reads_as_tracks` 原来要求“重开后交回的状态逐字节相同”。在 schema 10 下状态会以新 schema 号写出，所以改为“解码后重新编码的文档相同”，即只有 schema 号不同。
- **声音**：旧工程里的 57 款精选箱头，声音按新核改变，这是本阶段的目的。原有三种箱头、所有驱动和效果逐样本不变（见第五节）。

## 五、对照与实测

- **渲染哈希**：229 个类型 × 2 种输入，共 458 个渲染。改动前后对比，正好 57 个类型变化，全是 `head.m###`；其余 401 个逐字节相同，没有渲染失败。数据在 `outputs/2026-12-02-phase3a/baseline`、`after`、`changed.txt`。最后一次源码改动（迁移修正、注释）之后重新构建并重算（`final/`、`changed-final.txt`）：仍是 57／401／0，且与 `after` 逐字节相同。
- **声学特征**（`topology_cores_follow_their_design`、`topology_tone_network_matches_its_nodal_solution` 的输出，48 kHz）：

| 项目 | 实测 |
| --- | --- |
| 三旋钮网络与独立复数节点求解 | 5 组取值 × 36 种旋钮组合 × 6 个频率，差都小于 0.01 dB |
| 中间设置的中频凹陷深度 | 美式取值 14.5 dB，英式取值 7.7 dB |
| 甲类 Tone Cut 0→10，4 kHz | −18.3 dB |
| 五段图示 750 Hz +12 对 −12 | 开：24.0 dB；关：0.00 dB |
| 同一型号在两种负反馈默认值下（90 Hz 与 5 kHz 对 700 Hz） | Vintage 7.3 dB，Modern 10.5 dB |
| 50 Hz 对 1 kHz | 贝斯箱头 +0.2 dB，高增益箱头 −45.7 dB |
| 晶体管型号输入加 5 倍 | 输出加 5 倍（误差 < 0.5 dB），下垂默认 0 |
| 输入加 12 dB 时输出增加 | 粗花呢 1.0 dB，美式清音 10.1 dB |
| 2–5 次谐波与基波的功率比（220 Hz，0.1） | 清音型号约 0.000，高增益型号 0.074 |

## 六、验证矩阵

最终工作树（`b9d3fdf` 加 3A 全部未提交改动，含两轮审查修正）上按顺序跑 8 个配置：`cmake --build build/<预设> -j10`，再 `ctest --preset <预设> --no-tests=error --output-on-failure`。脚本是 `outputs/2026-12-02-phase3a/matrix-final2.sh`，日志在 `outputs/2026-12-02-phase3a/matrix-final2/`。另外检查了 `build/{core-asan,core-tsan,desktop-amp-asan,desktop-amp-tsan}/Testing/Temporary/LastTest.log`（都来自这一轮，含通过的测试的输出），没有 AddressSanitizer、ThreadSanitizer、UBSan 或 LeakSanitizer 报告。

| 配置 | 构建 | 测试 | `core_effects` | `core_heads` | `desktop_editor_effects` |
| --- | --- | --- | ---: | ---: | ---: |
| core-debug | 0 | 32／32 | 38.2 s | 43.0 s | — |
| core-asan | 0 | 32／32 | 107.6 s | 127.1 s | — |
| core-tsan | 0 | 32／32 | 239.6 s | 251.3 s | — |
| desktop-macos-debug | 0 | 45／45 | 38.0 s | 42.9 s | 11.7 s |
| desktop-amp-debug | 0 | 48／49 | 38.2 s | 43.0 s | 11.7 s |
| desktop-amp-asan | 0 | 49／49 | 107.9 s | 127.5 s | 32.4 s |
| desktop-amp-tsan | 0 | 48／49 | 236.0 s | 250.5 s | 80.7 s |
| desktop-amp-release | 0 | 46／46 | 6.7 s | 9.4 s | 2.9 s |

- **两个失败都在 `desktop_editor_presets`，不是同一个用例；后来查明是测试自身的竞争，3A 之前就有（12-02 补记，见 `2026-12-02-editor-presets-intermittent-results.md`）**：
  - desktop-amp-debug：`editor_presets_latching_alias_and_per_preset_layouts`，`waitEditor` 等 25 s 超时，状态是 `busy=1 pending=1 contended=1`（编辑器空闲应用一直没抢到锁）。
  - desktop-amp-tsan：`editor_presets_stale_rows_changed_backups_and_held_switches`，`requestEditorPerformanceSet` 被拒（编辑器忙）。
  - 两个用例都只用通用测试音色，不涉及目录箱头或迁移。3A 对 `BesselProcessor.cpp` 只加了参数显示名。`waitEditor` 的超时诊断与注释（“偶发问题尚未解决”）是 `e0bff97`（11-28）加的，说明当时就有过某种超时，但没有失败率记录。之前各阶段的矩阵日志里都没有这两个用例失败。
  - 复现（desktop-amp-debug，单独跑这一组）：3A 树上先连跑 10 次，第 8 次同一用例超时；之后 3A 树和 `b9d3fdf` 基线（单独工作树，同样的依赖和构建选项）各连跑 30 次，都是 0 次失败。desktop-amp-tsan 上连跑 3 次全过。TSan 的那个用例一次也没复现。
  - 结论（当时）：两个配置在矩阵里都是 48／49。失败率太低，30 次对比区分不出 3A 是否让它变多。
  - 补记：另一会话在 `b9d3fdf` 上用并发负载复现了这两种失败，原因是测试的等待与改设置和开关线程竞争，处理器没有错误。修正只改测试，合并到 `f3b7c80` 之后在 Debug 与 TSan 上复跑全过。
- **矩阵之后的补充**：矩阵跑完后只加了一个测试（`schema9_heads_saved_at_their_defaults_open_as_fresh_heads`），没有改产品代码。`core_effects`、`core_heads` 在 core-debug／core-asan／core-tsan 上重跑都通过（38／110／237 s 与 43／129／250 s），LastTest.log 里没有消毒器报告。
- **旧日志**：`matrix/`、`matrix-final/` 是前两轮的日志（删除旧日志的命令被安全检查拦下，未删），本轮证据只在 `matrix-final2/`。
- **冻结样本**：`v1-state` 至 `v7-controls`、`v9-routing` 和新的 `v9-models`，它们的加载与渲染测试都在上面通过。
- **前两轮矩阵**：第一轮（改测试分组前）在 4 个消毒器配置里 `core_effects` 超过 450 s 时限，只是超时，日志里没有报告，其余全过（第八节）。第二轮在第二次审查修正迁移后中止重跑，中止前 core-debug 和 core-asan 两个配置已全过。

## 七、审查

- **第一轮（checker 子代理）**，已全部修正：
  - 低切开关、中频频率选择、Aggression 开关变化时有咔嗒声：低切一旦用过就一直走滤波（`clear()` 时复位），中频频率改为平滑，Aggression 的增益变化走后级淡变。
  - `head.m288` 面板已有低切，Expert 页的 `ex_low_cut` 却仍在且无效：这种型号不再提供，也不接受它。
  - 迁移：Scene／Channel 的部分集合原本会因换算多钉住新参数；绑定范围的两端被“旧默认值→新默认值”规则改反。两处都改为只换算存储的值。
  - 两个跳线音量的型号：旧 Gain 原本只映射到 `normal`，低 Gain 的工程仍按默认驱动。现在同时设 `bright_vol`。
  - 记录里出现一个真实品牌名，代码注释里有一处“像某型号”的写法：都已去掉。
  - 网络在每次滤波滑动时都重算：改为只在三个电位器变化时重算。
  - 文档里的级数与表不符、多余代码、未用的 `vBass` 标志：已修正、删除。
- **未修正（低优先级）**：`ex_bias` 在 64 帧内从一端拧到另一端，约 20 个型号有 1.5–1.6 倍的瞬时峰值。推测是后级直流偏移经 5 Hz 隔直电容稳定的过程。按编辑器自己的平滑时间改变时，点击测试通过。
- **第二轮（checker 子代理，只读）**：确认第一轮七项修正正确。新发现并已修正：
  - **（高）迁移丢了“旧默认值取新默认值”**：第一轮为了不让绑定范围颠倒，把这条规则整个去掉了。但保存的文件存着每个值，所以几乎所有旧工程都会以旧的通用负反馈 50、旧下垂、旧扬声器打开。现在规则恢复，只对基础值、Scene、Channel、Stomp 生效；绑定、Performance、宿主槽的端点仍按原值换算。新测试 `schema9_head_defaults_open_as_the_new_designs` 在代码里构造 schema 9 预设：两个型号存旧默认负反馈 50，打开后是新默认；一个型号存了 40，保留 40；面板没有的 Presence 被丢掉；绑定 50–100 保持 50–100；Scene 存的 50 变成新默认。冻结样本 `v9-models` 只存了非默认值，覆盖不到这种情况，所以补了这个测试，样本本身未改。另一个新测试 `schema9_heads_saved_at_their_defaults_open_as_fresh_heads` 把三个型号（单端 `head.m001`、两个跳线音量的 `head.m105`、Modern `head.m240`）的全部 schema 9 参数按冻结的旧默认值存入（含各型号的 Gain／Master／Sag／扬声器），经 `migratePreset` 和 `migrateDawState`（含读回值）打开后，每个参数都等于新加入时的默认值，读回值与文档一致。
  - `development-rules.md` 第 10 行与代码不一致：代码改回后两者一致，并补充端点按原值换算的说明。
  - 代码里一处“每 16 帧”的注释过时，测试里一个变量名拼出了真实型号名：都已改。
  - 测试覆盖：单旋钮 Tone（`head.m105`，也是两个跳线音量的型号）原来不在点击测试里；缩小后的非正规数测试也漏了它。两个测试都加上了。

## 八、测试分组与耗时

- **新分组**：新增的拓扑核测试（`topology_*`）原在 `effects` 组。它们使 `core_effects` 在 Debug 下从约 42 s 增到 166 s，在 ASan／TSan 下超过 450 s 的时限（只是超时，日志里没有消毒器报告）。现在它们是单独的 `heads` 组（ctest 名 `core_heads`，时限 450 s）。
- **两个测试改小**（每种代码路径仍有型号覆盖，但不再逐个型号测）：
  - 静音后无非正规数：从“57 款 × 单声道和立体声”改为“17 个代表型号 × 立体声”。代表型号包括每个核、每种变体（单端、二极管削波、过载级、Modern、晶体管、前级）和单旋钮 Tone；其余型号走同样的代码，只是取值不同。Debug 下从 88 s 降到约 18 s。
  - 无咔嗒：从默认拧到两端都测；从两端回到默认只对开关和选项测（它们不平滑），旋钮两个方向的平滑相同。Debug 下从 39 s 降到 22 s。

## 九、偏差与说明

- **核的分配不在生成脚本里**：57 款的核、级数、变体和 Main 面板写在 `amp_topologies.cpp` 的型号行里，由手工维护。私人生成脚本 09／19 只生成配音表，它重新生成的 `head_models.cpp` 与仓库逐字节相同。以后若重新生成型号，核的分配要另外对照。
- **旧工程里的精选箱头声音会变**：这是本阶段的目的。迁移把控制换到新面板上，但声音不保证与 schema 9 相同。原有三种箱头、所有驱动和效果逐样本不变。
- **原有测试的改写**：`legacy_state_test` 中“重开后状态逐字节相同”改为“解码后重新编码相同”（见第四节），因为状态现在以 schema 10 写出。
- **Schema 号**：3A 用了 schema 10。如果 3A 单独提交，3B 若再改参数需要 schema 11；若 3A–3C 一起提交，可以共用 10。（12-02 补记：3A 已单独提交为 `f3b7c80`。本人同意在未安装 AU 时 3B／3C 继续共用 schema 10，见 `2026-12-02-phase3b-drive-topologies-results.md`。）
- **3B、3C 未做**：驱动 20 款和重点效果 5 种照计划留到下一步。

## 十、待本人

- **盲听 A／B**：每个核至少听一款，对比原有三种箱头；Gain、音调、Presence／Depth 拧到两端。建议名单：`head.m124`（美式）、`head.m107`（粗花呢）、`head.m100`（甲类）、`head.m065`（英式）、`head.m204`／`head.m205`（精品，后者有过载级）、`head.m156`（热改）、`head.m239`／`head.m240`（双模式）、`head.m313`（前置网络＋图示）、`head.m227`（高增益）、`head.m279`／`head.m178`／`head.m288`（贝斯、晶体管、前级）。
- **各型号音量平衡**：新箱头最多比原有箱头响约 3.5 dB（第三节）。是否再统一，听后决定。
- **原生窗口与 Logic／Cubase**：Main／GEQ／Expert 三页的分页、标签、自动化名称只在组件测试里验证过，需要在真实宿主里看。
- **`desktop_editor_presets` 偶发超时**：已查明并修正（测试自身的竞争，见第六节补记）。
- **是否提交**：等本人确认。
