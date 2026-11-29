# 混响型号：目录 79 项（2026-11-29）

接驱动之后，按同一模式补全目录 07（`product info/07-效果类型与原型.csv`）里的混响 Reverb 79 个类型。目录中这些条目均为“无逐型号归属”的算法预置名。只做了离线测试，没有听音。

## 改动

- **型号即类型**：`reverb.m001`…`reverb.m079`，类别 Reverb，实例名 `reverb`；编号 = 目录中混响行的顺序，永不重排、不复用。原有 `reverb.room`（Room／Hall／Plate／Spring 四种空间可切换）保留，标题改为 “080 Reverb”，仍是新建 Reverb 的默认型号；它的声音逐样本不变（与 HEAD 构建的同一程序渲染哈希相同 `3289b16d7763629c`）。
- **同一结构、按表配音**：`Reverb` 类接受一个可选的 `ReverbModel` 行（`include/bessel/modules/effect_models.hpp`）。有行时空间固定（没有 type 参数）：结构（room／hall／plate／spring）、延迟网络线长与早反射的比例、输入扩散、阻尼倍数、固定湿声高切（弹簧、Cloud 等）、一个离散回声（Echo 类，既听得到也送进混响网络），以及该型号自己的 Decay、Pre-delay、Damping、Early、Low cut、Mix 初值。内存按该型号自己的最长线长申请（状态估算同步），不分配。
- **配音来源**：目录类别（Room、Chamber、Hall、Huge、Plate、Spring、Cloud、Echo、Sfx）定模板，名称里的尺寸词（Small／Medium／Large／Huge／Deep／Wide）、材质词（Tiled、Marble、Stone、Ice、Gold 更亮；Wooden、Deep、Tube 更暗）、空间词（Cathedral、Church、Cavern… 更长；Tunnel、Hallway 早反射更密）等调整，同类别另加按名称的确定性散列。设计目标，**不是对任何实物或其他产品预置的仿真**。
- **命名**：去掉目录的类别前缀（类别成为浏览器分组），名称照目录；其中两处品牌／型号词按箱头规则改为缩写，对照见私人目录 `product info/15-效果型号对照表.md`。
- **编辑器**：添加菜单里 Reverb 只有一项；卡片的 MODEL 按钮打开同一个型号浏览器（“Reverb model”，分组 9 个，无风格列表）；添加菜单按型号目录分项。
- **对照表**：`product info/15-效果型号对照表.md` 的“混响”一节，由 `product info/14-效果型号表生成脚本（私人）.py` 生成（`python3 <脚本> "product info/07-效果类型与原型.csv" src/modules/effects/effect_models.cpp`）。

## 验证

| 检查 | 结果 |
|---|---|
| `reverb.room` 逐样本不变 | 与 HEAD 源码构建的核心库用同一程序渲染（三种采样率、单／双声道、参数突变含 type、中途 reset），哈希相同 |
| `reverb_models_catalogue_is_complete_and_decays` | 79 项、ID 与编号、名称唯一且不超过 23 字符、初值一致、无 type 参数、排在 `reverb.room` 之后；每个型号脉冲响应有限，预延时后 50 ms 有尾音，三倍衰减时间后低 40 dB 以上 |
| 无分配检查 | 每种结构各一个、带回声的、带高切的、线长最长的 |
| 目录一致检查 | 全部类型 |
| 编辑器目录测试 | Reverb 型号排在 `reverb.room` 之后，标题 “080 Reverb” |

## 未做与待本人验证

- 听音：各空间是否符合名称给人的预期、彼此能否听出差别。Cloud 类四个只在线长上略有不同。
- 目录里 “Chorus Hall”“Echo Pitch Plate” 等名称暗示的调制、移调没有做（结构里没有），只按扩散、高切近似。
- 原生窗口里的浏览器。
