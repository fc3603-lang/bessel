# 驱动型号：目录 87 项（2026-11-29）

本人要求按箱头的模式补全设备清单里的其他设备，并说明之后不用再问、一直做下去。这一步是驱动：目录 06（`product info/06-驱动与箱体型号索引.csv`）的 87 个 Drive 条目。只做了离线测试，没有听音。

## 改动

- **型号即类型**：新增 `drive.m001`…`drive.m087`，类别 Drive，实例名 `drive`。编号 = 目录中 Drive 行的顺序（目录没有序号列），也是类型 ID 的数字，永不重排、不复用。原有四种驱动保留，编号 088–091（“088 Overdrive”“089 Mid Boost Overdrive”“090 Hard Clip Distortion”“091 Fuzz”）；它们的结构不变，逐样本渲染哈希与改动前相同（含三种原有箱头，`55f47ed6…`）。
- **一个结构、按表配音**：`VoicedDrive`（`src/modules/effects/effects.cpp`）由 `DriveModel` 行（`include/bessel/modules/drive_models.hpp`）驱动：低切 → 4 倍（硬削波、法兹 8 倍）采样率下的前置高通 → 前置峰值 → 增益 → 削波 → 降采样 → 隔直（不对称削波）→ Tone 低通 → 后置峰值 → 电平。削波六种：软削波、干声混合软削波（中频过载、贝斯）、硬削波、不对称（法兹）、倍频（削波波形加其整流，Octave）、位深削减（Bit Crusher，在吉他电平下约 8 位降到不足 1 位）。偏置使软、硬削波的上下半波不对称（产生偶次谐波）；干声混合可用于任何削波（倍频、位深除外）。输出按原有驱动的参考电平补偿（静态曲线上的峰峰值之半，固定滤波不计）；**增益提升类例外**，只按 Drive 0 补偿，Drive 越高越响（Drive 10 时响 12 dB 以上），各型号提升上限略有不同。
- **配音来源**：按目录家族（增益提升、轻中度过载、中频过载、电子管过载、失真、法兹、Muff 法兹、八度法兹、贝斯前级、特殊）定模板，再按通道词（Treble、Bass、Hot、+、Mod、Fat、HP／LP、Hi Cut、Metal、HM-2、Ge／LED／Si、Up／Down、DI、Asym）调整；同家族差异另加按原型名的确定性散列 ±8–10 %。这是设计目标，**不是对任何实物的仿真，也没有与实物对比**。87 组配音参数两两不同。
- **命名**（本人 11-29 规则，与箱头相同）：品牌名取谐音（Vudu、Mystro、Univocs、Nobul、Sovtec、Phas…），型号名取音节缩写（Chrly、Tn Bndr、Scrmr、Mrng Glry、Ryot…），原型数字和短型号代码照原样（DS-1、MT-2、SD-1、OD-1、TS9、TS9DX、808、RAT、OCD、DRV、SDD 3000、B7K…）。生成脚本断言名称不超过 23 字符、去编号后不重名、不含原型列里的品牌词。
- **型号浏览器**：`AmpBrowser` 改为通用的 `ModelBrowser`（`adapters/juce/ModelBrowser.*`），由 `modelCatalogueFor` 给出各类的分组按钮、风格列表、编号范围；箱头与驱动共用。驱动的分组：Boost、Overdrive、Mid drive、Distortion、Fuzz、Bass、Special；风格：十个目录家族。卡片上的 MODEL 下拉框改为按钮（`moduleModelBrowse`），驱动不再用下拉框。切换到另一类模块时浏览器清空筛选；选中别类模块时关闭。
- **类型列表**：原有四种驱动和 87 个目录驱动排在 Compressor 之后。
- **对照表**：`product info/13-驱动型号对照表.md`（编号、类型 ID、BESSEL 名称、目录展示名、参考型号、硬件原型、家族、削波、默认 Drive／Tone），名称对照 CSV 在 `product info/12-驱动型号对照（私人）.csv`，生成脚本 `product info/11-驱动型号表生成脚本（私人）.py`（`python3 <脚本> "product info/06-驱动与箱体型号索引.csv" src/modules/effects/drive_models.cpp "product info/12-驱动型号对照（私人）.csv"`）。私人目录不提交。

## 验证

| 检查 | 结果 |
|---|---|
| 原有四种驱动和三种箱头逐样本不变 | 同一程序改动前后渲染（三种采样率、单／双声道、参数突变、中途 reset），FNV-1a 哈希相同 `55f47ed6fe0806ff` |
| `drive_models_catalogue_is_complete_and_voiced` | 87 项、ID 与编号、名称唯一且不超过 23 字符、配音参数唯一、初值与参数定义一致、在类型列表中的位置；每个型号 1 kHz 参考电平正弦在 Drive 0 和 10 时有限、响度在 ±9 dB 内（增益提升 Drive 10 时响 12 dB 以上）、Drive 10 比 0 失真大（倍频法兹：二次谐波大于基波的 0.3）；偏置 ≥ 0.1 的型号在自身 Drive 下二次谐波大于基波的 2 % |
| 无分配检查 | 原有类型 + 每种削波一个目录驱动 + 有后置峰值、软削波带偏置、硬削波带偏置、硬削波带干声混合的各一个 |
| `editor_drive_model_is_chosen_in_the_inspector` | 卡片显示 MODEL 按钮（无下拉框）；浏览器“Drive model”91 项、2 页、2 个编号段；分组筛选；搜索 “ds-1” 得 2 项；点选原位替换、保持选中，右键关闭；随后选中箱头时同一浏览器换成箱头目录 |
| 离屏截图（非验收） | `editor_snapshot` 新增 25：驱动浏览器 |

## 未做与待本人验证

- 实琴听音：各型号是否符合各自的设计目标、彼此能否听出差别。
- 原生窗口里的浏览器。
- 目录 06 的 46 个箱体（DynaCab）和 4 个麦克风：需要自有或获授权的 IR，仓库里没有，按开发者规范（产品选择器只列有实现和资产的条目）不进选择器，见下一份记录的分类。
- 位深削减（Bit Crusher）只降位深，不降采样率。
- 响度补偿只按静态曲线和 1 kHz 计：Muff 类（1 kHz 处有 −8 dB 中频凹陷）约 −6 dB、HM-2 约 +5 dB、倍频法兹约 −7 dB，属设计如此。
- 同家族的不少型号（尤其轻中度过载）测量上很接近，差别是否听得出待听音。
- 审查后修正：011／012 的品牌谐音统一为 Kolor；001、021、029、087 的型号名改为缩写；卡片上旧的型号下拉框代码已删除。
