# 真琴＋DI 集中声音打磨清单（2026-12-03）

本清单供本人用 Phase 6 的 DI Audition 工作台（Tools → DI Audition）统一调校音色区分度与响度平衡。型号表由当前代码的目录表直接生成（`headModels()`、`driveModels()`、`cabModels()` 及效果目录函数，基于 1a2aa12＋Phase 6 工作树），名称为 12-01 本人确认的精选表名称。名称不表示对任何实物的仿真，也没有与实物对比过；本清单中的“听感”“区分度”结论都要由本人实听给出，目前全部未做。

## 一、准备

1. **DI 素材**（自己录或有权使用的干 DI，不提交进仓库）。建议至少四段，每段 10–30 秒：
   - 单音旋律（中高把位，含推弦）；
   - 开放和弦扫弦；
   - 低把位闷音（palm mute）节奏；
   - 清音分解和弦。
   - 贝斯箱头和贝斯预放另录一段贝斯 DI。
2. 加载后记下工作台显示的 `#` 哈希、长度和采样率。导入的 DI 一律标为“calibration unknown”：工作台不知道录音时的输入电平，比较只在同一段 DI 内有效。
3. 每轮比较固定：同一段 DI、同一 Loop 区间、同一采样率与缓冲、Global EQ 关闭（独立版）、监听音量不变。
4. 每次比较记录：DI 哈希、Loop、A 与 B 各是什么、A／B 的读数（K 加权平均，dB）、Match 的补偿量、听感结论、要改的参数。

## 二、工作台用法（每次比较）

1. Load DI… → 拖 Loop 滑条选一段（建议 2–8 秒，含起音与延音）→ Play。
2. 调出 A 的音色 → Capture A；换型号（或改参数）→ Capture B。
3. 各听至少两遍完整 Loop（读数稳定后才记）；按 Hear A／Hear B 来回切换，每次切换都从 Loop 起点重新开始。
4. 打开 Match：B 被补偿到 A 的响度（只调链末端的试听补偿，±18 dB 以内，不改任何参数），在等响条件下判断音色差别；关掉 Match 听原始响度差。
5. 结论：
   - 若要把这个响度差写进音色：用 Adopt（补偿写进 OUT 1 电平，留下当前在响的音色）；
   - 若只是比较：Reset 或关掉工作台（回到第一次切换前的音色，什么都不保存）。

注意：
- 切换 A／B 不清撤销历史。
- 槽是 Capture 时的快照：在正在响的候选上拧旋钮（或自动化、Scene），这个音色就成了你自己的 rig（可保存，Reset 不再改回），读数也重新开始；要继续比较，请重新 Capture。
- 比较进行中（已切换、未改动）不能保存预设；保存工程写的是第一次切换前的音色，直到 Adopt 或 Reset。
- 改 Loop 或换 DI 会清掉 A／B 的读数，需要重新各听两遍。补偿只在 DI 播放时生效。

## 三、对比顺序建议

1. **箱头同核内区分度**：固定 Cab（吉他用 07 4x12 Grnbk 68 或 02 1x12 Blkfce 64，贝斯用 14 8x10），Gain／Master 用型号默认值，Match 开。逐核两两比较，记录哪些型号听不出差别、哪些差别过大。
2. **箱头跨核响度平衡**：每核选一个代表型号，以 02 Dlxe Vrb 64（清音）和 46 Pvy Blok 5151（高增益）为两个参照 A，记录各型号默认值下相对参照的 dB 差，据此决定是否统一型号默认 Master／输出电平。
3. **驱动**：
   - 前级接清音箱头（02 Dlxe Vrb 64）＋固定 Cab，驱动默认值，按核比较区分度与响度；
   - 再接一个推起来的英式箱头（如 21 Plx 1958 Jmp）比较推箱头的效果。
4. **箱体**：固定一个中等失真箱头（如 24 Brit JCN 801），逐个比较 14 款 Cab。同时决定 Phase 4 留下的四项。
5. **效果**：每类在固定的清音音色上比较默认值的响度与特征；压缩、颤音按核比较；空间类效果只看默认 Mix 与湿声电平是否一致。

### 箱头（57 款目录型号＋3 款原有）

| 核 | 型号（编号 名称） | 数量 | 记录 |
| --- | --- | --- | --- |
| A American | 01 Bsmn 64 Bass；02 Dlxe Vrb 64；03 Twyn Vrb 67；04 Prncetn Vrb 67；05 Supr Vrb 63；06 Brwn Dlxe 6G2；07 Bluz Jnr 16 | 7 | |
| B Tweed | 08 Chmp Twd 5F0；09 Twd Dlxe 5E2；10 Twyn Twd 5F7 Brt；11 Bsmn Twd 58 Jmp；12 Sopro 1963T Trem | 5 | |
| C Class A | 13 Dv14 FTR38 Clean；14 Voks AK16 TB；15 Voks AK31 TB；16 Voks AK31 Hot；17 Matshls DC-31；18 Dok Ze MZ-39 | 6 | |
| D British | 19 Hyvat DR104 Norm；20 Brit JTN 46；21 Plx 1958 Jmp；22 Brit JVN 411 OD1；23 Orenj Rkrvb 51；24 Brit JCN 801；25 Brit JCN 901 B；26 Brit Jubl 2554 | 8 | |
| E Boutique | 27 Dmbl OvSp 101 Cln；28 Dmbl OvSp 101 Lead；29 Meso LnStr 51 Cln；30 TuRok J36；31 Buda Twnmstr 19；32 KAA 3P SE Lead | 6 | |
| F Hot-rod | 33 Frdmn Shrly 41；34 Trenrek Xprs 36；35 Bogmr Ecsty 102 Blue；36 Bogmr Shva 81 Lead；37 Frdmn BE-101；38 Frdmn HBE-101；39 Sldno SLD-101 Lead；40 BdKat Hot 31 | 8 | |
| G Dual-mode | 41 Meso Rctfr 102 Vint；43 Meso Rctfr 102 Mod | 2 | |
| I High gain | 42 Revx Gnrtr 121 Prp；46 Pvy Blok 5151；47 Pvy 6506P Lead；48 Erpt 5152 Blue；49 Bogmr Ubrshl 121；50 Dezel VX4 Ch3；51 Angl Pwrbl 101 | 7 | |
| H Pre-stack GEQ | 44 Bogy Mk IIC1；45 Bogy Mk 5R Red | 2 | |
| J Bass / linear | 52 Ampek SV7 Bass；53 Ampek Prtflx B16；54 Orenj AD201 Bass；55 Meso Bass 401；56 Rolnd JZ-121；57 Studio Tube Pre | 6 | |
| 原有结构 | 58 Clean Head；59 Edge Head；60 High Gain Head | 3 | |

### 驱动（20 款目录型号＋4 款原有）

| 核 | 型号（编号 名称） | 数量 | 记录 |
| --- | --- | --- | --- |
| Clean boost | 01 Xotk RK Clean；02 Rang Treble Boost | 2 | |
| Dual-gang | 03 Kln Cntr Gold | 1 | |
| Transparent | 04 Brit Blzbrkr OD；05 Timy Open OD；09 Btlr Tube Drvr 3 | 3 | |
| Op-amp loop | 06 Ibnz TS-809 Scrmr；07 Boz SZ-1 Asym OD；08 Hrzn Prcsn Tight | 3 | |
| Distortion | 10 Boz DZ-1 Orange；11 ProK Ratt Dist；12 Fltn OCK Peak；13 Boz HN-2 Swedish | 4 | |
| Fuzz | 14 Dlas Fuz Fc；15 EHK Muf P1；16 Tyko Octva Fuzz | 3 | |
| Bass preamp | 17 Drkgls B8K Bass；18 Tek22 SnsBs DI | 2 | |
| Special | 19 Reel Tape Drive；20 Bit Crusher | 2 | |
| 原有结构 | 21 Overdrive；22 Mid Boost Overdrive；23 Hard Clip Distortion；24 Fuzz | 4 | |

### 箱体（14 款）

| 组 | 型号（编号 名称） | 数量 | 记录 |
| --- | --- | --- | --- |
| 1x12 | 01 1x12 Twd 5E2；02 1x12 Blkfce 64；03 1x12 Open V31 | 3 | |
| 2x12 | 04 2x12 Voks Blue；05 2x12 Open 67；06 2x12 Closed V31 | 3 | |
| 4x12 | 07 4x12 Grnbk 68；08 4x12 V31 Ovr；09 4x12 Brit T76；10 4x12 Frdmn Mix；11 4x12 Mod Tight | 5 | |
| Bass | 12 1x15 Prtflx B16；13 4x10 Mod Bass；14 8x10 Ampek SV7 | 3 | |

### 效果目录型号

| 类别 | 型号（编号 名称） | 数量 | 记录 |
| --- | --- | --- | --- |
| 混响 | 01 Ambience；02 Studio Room A；03 Large Room；04 Medium Chamber；05 Deep Chamber；06 Small Hall；07 Concert Hall；08 Grand Cathedral；13 Cloud Wash；14 Deep Space；15 Echo Hall | 11 | |
| 混响（3C 自有面板） | 09 Small Plate；10 Gold Plate；11 Dlxe Spring；12 Tube Spring | 4 | |
| 延迟 | 01 Digital Mono；02 Digital Stereo；03 Vintage Digital；04 Stereo BBD；05 MKR Crbn Analog；06 Boz DN-2 Analog；07 Stereo Tape；08 Dual Head Tape；09 Ping-Pong；10 TCE 2291 Mod Echo；11 EHK Mmry Mn Dlx；12 Ducking Delay；13 Ambient Stereo；14 Sweep Delay | 14 | |
| 合唱 | 01 Digital Stereo；02 80's Rack Chorus；03 Analog Stereo；04 8-Voice Analog；05 Tape Chorus；06 Pitch Vibrato；07 Boz KE-1 Ensemble；08 Boz KE-2 Chorus；09 Boz KE-2B Bass；10 EHK Sml Cln；11 Rolnd Dmnsn D1；12 Dytr Tri-Chorus | 12 | |
| 镶边 | 01 Analog Mono；02 Analog Stereo；03 Digital Stereo；04 80's Rack Flange；05 Thru-Zero Tape；06 Stereo Jet；07 Boz BV-2 Flange；08 AdA Sweep；09 EHK Mstrs Flange；10 MKR M118 Flange；11 Step Flanger | 11 | |
| 相位 | 01 Digital Mono；02 Digital Stereo；05 MKR Blok Phs 91；06 Stereo 8-Stage；09 Barber Pole | 5 | |
| 相位（3C 自有面板） | 03 MKR Scrpt Phs 46；04 MKR Scrpt Phs 91；07 Shn Uni-Plse Clsc；08 Shn Uni-Plse Mod | 4 | |
| Wah | 01 Dnlp KryBby Clsc；02 Voks Klyd McKoy；03 Voks V848 HW；04 Klrsnd Sweep Wah；05 Funk Shaft Wah；06 Mrlie Optical Wah；07 PrPdl Deep Wah | 7 | |
| 压缩（VCA 核） | 01 Modern VCA Studio；02 VCA Bus Glue；03 Fast Compander | 3 | |
| 压缩（FET 核） | 04 Uray 1177 FET | 1 | |
| 压缩（Opto 核） | 05 Opto LA-2B Studio | 1 | |
| 压缩（Vari-mu 核） | 06 Altk 437 Tube | 1 | |
| 压缩（Pedal comp 核） | 07 MKR Dyno Cmp Vint；08 JFET Pedal Comp；09 DnArm Orng Sqz；10 Analog Sustainer | 4 | |
| 颤音／声像（Amplitude trem 核） | 01 Classic Tremolo；02 Bias Tremolo；05 Optical Trem 1；06 Optical Trem 2；07 Neon Chop Trem | 5 | |
| 颤音／声像（Harmonic trem 核） | 03 Harmonic Tremolo | 1 | |
| 颤音／声像（Panner 核） | 04 Stereo Auto-Panner | 1 | |
| 门限／扩展 | 01 Classic Gate；02 Modern Gate；03 Classic Expander；04 Modern Expander | 4 | |
| 立体声增强 | 01 Modern Enhancer；02 Classic Enhancer；03 Stereoizer | 3 | |
| 多抽头延迟 | 01 Quad-Tap Delay；02 Quad Parallel；03 Quad Series；04 Quad Tape Delay；05 Circular Pan；06 L-C-R-C Pan；07 Dub Echo；08 Quad Diffusor；09 Quad Chorus；10 Comb Filter Tap；11 Swell Long；12 Shdws Multi-Tap | 12 | |
| 矩阵延迟 | 01 Plex Delay；02 Delay Swell；03 Discrete Echoes；04 Plex Tape Echo；05 Plex Detune；06 Detuned Space；07 Plex Verb；08 Ambient Depths；09 Plex 5th Shift；10 Shimmer Verb；11 Subtone Shimmer；12 Warm Shimmer | 12 | |
| 密集延迟 | 01 Bounce Rhythm；02 Diffused Ping-Pong；03 Staccato Spread；04 Take Five Taps；05 Dense Hall；06 Gated Reverb；07 Megaverb；08 Late Bloomer；09 Reverb Pre-Swell | 9 | |
| 移调 | 01 Mono Detune；02 Chromatic 5th；03 Diatonic Harmony；04 Octave Divider；05 Custom 4th Shift；06 Virtual Capo | 6 | |

此外还有不属于目录的基础模块（Parametric／Graphic EQ、Tone Match、滤波、移调、Looper 等），按需要逐个检查默认电平。

## 四、留待这次打磨决定的事项

- **Phase 3C**：
  - 磁带延迟 m008／m011 与两款弹簧混响的默认声音已经和 3C 之前不同；
  - 全目录型号之间的响度平衡还没有调过。
- **Phase 4**（本人 12-03 说留到最后统一实听）：
  - Distance 跳变时的音高弯曲（滑动还是交叉淡化）；
  - 话筒名称里的型号数字；
  - 换型号时话筒设置不带过去；
  - 浏览器里 “02” 排在 “01” 前面。
  - 另：`cab.grid` 只用合成 IR 测过。
- **Phase 5**：Parametric EQ／Global EQ 切到高通／低通或改斜率时有咔嗒（本人 12-03 暂按现状接受）。
- **Phase 6**：
  - 工作台的响度读数是 K 加权、无门限的平均值，不是完整的 LUFS 测量；
  - 频谱和演奏方式也影响主观响度，“等响”不等于“同样好听”。
  - 其余差异（Adopt 不能在 BESSEL 里撤销、播放时实时输入一律静音、离线导出不含 DI 等）见 [Phase 6 记录](2026-12-03-phase6-di-audition-results.md) 第八节。

## 五、记录方式

每轮比较的结论写到 `docs/validation/<日期>-listening-pass-results.md`（新建）。
- 只记结论和要改的参数，不贴音频。
- DI 只记哈希与内容描述。
- 改型号默认值时，按 `docs/development-rules.md` 的目录规则改代码并跑相关测试。
