# 2026-12-01 目录精简：761 → 208 款

基于提交 `53f56ca` 加第 1 阶段未提交改动的工作树。事实源：本人确认的私人精选表 `product info/16-箱头精选型号表.md`、`17-驱动精选型号表.md`、`18-效果精选型号表.md`（不提交）。矩阵编号：V02、V05、V06、V11、V12。

## 一、数量核对

| 模块 | 精简前 | 精简后 | 被删 | 原有类型（编号顺延） |
| --- | ---: | ---: | ---: | --- |
| 箱头 Amp | 335 | 57 | 278 | `head.clean`／`edge`／`high_gain`：58–60 |
| 驱动 Drive | 87 | 20 | 67 | `drive.overdrive`／`mid_boost`／`hard_clip`／`fuzz`：21–24 |
| Reverb | 79 | 15 | 64 | `reverb.room`：16 |
| Delay | 28 | 14 | 14 | `delay.digital`：15 |
| Chorus | 27 | 12 | 15 | `modulation.chorus`：13 |
| Flanger | 32 | 11 | 21 | `modulation.flanger`：12 |
| Phaser | 19 | 9 | 10 | `modulation.phaser`：10 |
| Wah | 9 | 7 | 2 | `filter.wah`：08 |
| Compressor | 19 | 10 | 9 | `dynamics.compressor`：11 |
| Tremolo | 7 | 7 | 0 | `modulation.tremolo`：08 |
| Multitap | 39 | 12 | 27 | `delay.multitap`：13 |
| Matrix | 45 | 12 | 33 | `delay.matrix`：13 |
| Dense | 22 | 9 | 13 | `delay.dense`：10 |
| Pitch | 6 | 6 | 0 | `pitch.shifter`：07 |
| Gate | 4 | 4 | 0 | `dynamics.gate`：05 |
| Enhancer | 3 | 3 | 0 | `stereo.enhancer`：04 |
| **合计** | **761** | **208** | **553** | |

精选表点名必含的箱头都在：`head.m335`（25 Brit JCN 901 B）、`head.m313`（45）、`head.m133`（49）、`head.m227`（46）、`head.m020`（48）、`head.m234`（47）、`head.m262`（39）、`head.m156`（37）、`head.m162`（38），由 `head_models_catalogue_is_complete_and_distinct` 守住。

## 二、改动

- **生成脚本（私人，不提交）**：`product info/09`、`11`、`14` 末尾调用新的共用脚本 `product info/19-精选目录筛选（私人）.py`。三个脚本照旧先算出完整目录的配音（改动前先确认：未改的脚本重新生成的三个 `.cpp` 与仓库逐字节相同），再筛选、改名、重排编号（预置型号按族、族内按编号）、去掉不用的预置设置数组、重算数组长度，并生成被删型号表。私人对照表 `08`、`10`、`12`、`13`、`15` 与原始归档 `05`、`06`、`07` 逐字节未变（与改动前的备份比较）；精选表 `16`–`18` 未改。另有私人品牌词表 `20-品牌词（私人）.txt`，测试只用它的哈希。
- **生成的表**：`src/modules/amp/head_models.cpp`、`src/modules/effects/drive_models.cpp`、`src/modules/effects/effect_models.cpp`。用脚本直接写回这三个文件，与提交的内容逐字节相同（可重现）。
- **被删型号**：`include/bessel/modules/retired_models.hpp`、`src/modules/retired_models.cpp`（新增，`CMakeLists.txt` 加入）。553 个被删 ID 各对应一个参数完全相同的保留型号：同模块（合唱与镶边还要同配音种类；合唱目录里唯一的镶边配音 `modulation.chorus.m013` 没有保留的同类，换成保留的镶边 `modulation.flanger.m012`），优先同组或同风格（28 个没有同组可选的——所在组全删，或为了同配音种类——取其他组），再取目录编号最近的。替代可能换前级（278 对箱头中 140 对增益档不同）或混响结构（12 对），只保证参数相同、能打开。`src/persistence/state_codec.cpp` 的 `replaceRetiredModels` 在解码迁移之后把预设、DAW 状态（committed 与 recoveryDraft）里的被删类型换成保留型号，存储值和绑定全部保留，音色变成保留型号的。
- **合唱目录的镶边配音换成镶边**：依据是读代码（`effects.cpp` 的 `effectParameters`）：目录里 kind 为 1 的配音不论类型 ID 前缀，参数都是同一组 delay／rate／depth／feedback／mix／bypass，与保留的镶边型号相同；被删型号已无法构造，测试比较的是表里记下的同种类保留型号与替代型号。
- **审查发现并修正**：第一版按“同模块、同组”选替代，把镶边配音的 `modulation.chorus.m013` 换成合唱 `m012`（参数不同：delay／feedback 对 voices／phase），用它的旧状态会打不开。改为要求同配音种类，并在测试里用真实参数表逐对比较；临时把旧映射放回，测试失败于 `same(r.controls, r.replacement)`。
- **头文件**：`head_models.hpp`、`drive_models.hpp`、`effect_models.hpp` 的说明与原有类型标题（`reverbRoomTitle` 等）；`effects.hpp`、`effects.cpp` 两处注释。
- **型号浏览器**：`adapters/juce/ModelBrowser.cpp`／`.hpp`。目录装得下一页（≤ 64）时没有编号范围按钮，也不留那一行；范围标签改为两位。分组按钮和风格只列有型号的：精简后混响的 Sfx、矩阵与密集的倒放组等已经空了，原来点它们会打开空页（按钮保留原组号，组件 ID 不变）。分组、风格、模糊搜索、编号与编号范围检索、左键替换不关、右键替换并关闭不变。
- **测试**：`tests/unit/effects_test.cpp`、`tests/desktop/editor_effects_test.cpp`（见第四节）。
- **文档**：`docs/development-rules.md`“Drive 型号”一节新增“目录精简（12-01）”，箱头型号一条加指针；`AGENTS.md` 的型号命名禁令改为 12-01 规则。

## 三、原有模块与保留型号逐样本对照

方法：改动前把 `build/core-debug/bin/bessel_render` 复制为 `outputs/2026-12-01-catalogue-trim/bessel_render.before`，改动后复制为 `bessel_render.after`。对 21 个原有基础类型（三种箱头、四种驱动、`reverb.room`、`delay.digital`、合唱、镶边、移相、颤音、哇音、压缩、门限、多抽头、矩阵、密集、移调、立体声增强）和全部 208 个保留型号，各用两种输入渲染：立体声线性扫频（48 kHz，1 s，尾音 0.5 s）和噪声（0.5 s，尾音 0.1 s），默认参数，块长 128。对输出 WAV 取 SHA-256（脚本把渲染用的 rig 写在 `baseline/rigs`、`after/rigs`）。

结果：**458 个渲染全部逐字节相同**（`outputs/2026-12-01-catalogue-trim/baseline/hashes.tsv` 与 `after/hashes.tsv`，差异文件 `hash-diff.txt` 为空），没有渲染失败。即原有基础模块与保留型号的声音和默认值都没变，精简只删了条目、改了名称和显示编号。

冻结样本 `tests/fixtures/v1-state` 至 `v7-controls` 未重新生成，加载与渲染测试见第五节矩阵。

## 四、测试

- `effects_test.cpp`：
  - 新增精选清单（每个模块按标题顺序的目录编号，只有编号、没有名称）和 `checkSelected`：类型 ID 等于精选编号、标题编号 = 序号（两位、无跳号）、名称 ASCII、≤ 23 字符、不重复、不含品牌词（`hasBrandWord`：名称按字母数字分词，FNV-1a 64 位哈希与私人品牌词表的哈希比较）。箱头、驱动、混响、延迟、合唱、镶边、移相与 9 个预置族的目录测试都改用它，并检查数量、原有类型的顺延编号。
  - 无分配检查原来只跑每类代表型号，现在 208 个型号和全部原有类型都跑（参数逐个到最大、最小、越界拒绝、reset、原位处理、大于准备块长）。
  - `head_changes_do_not_click`：精选里没有“三级前级＋音调网络在级间”的型号，级间位置改用两级的 edge 前级（`{1, 1}`）。
  - `head_models_follow_their_voicing`：精选里没有 Bright／Normal 同名对，改为“同前级、同音调位置、同箱体、同 Gain，固定亮音架高至少 4 dB 且顶部低通不更低的一对，高频更多”，至少要有一对（当前 1 对）；清音与高增益型号数下限由 30 改为 10（当前 15、17）。
  - 新增 `retired_models_open_as_their_kept_replacement`：553 个被删 ID 都有存在的替代（同模块；合唱目录的镶边配音换成镶边），参数（ID、范围、选项数）与被删型号原有的相同（合唱、镶边：与表里记下的同种类保留型号比较；其他模块：与该模块全部保留型号比较），保留型号和原有类型不在表里；一份写着被删型号的旧预设（把保留型号写出后换成同长度的被删 ID 并重算校验和，因为编码器拒绝未知类型）打开后变成替代型号，存储值不变，`migrated` 为真；DAW 状态的 committed 与 recoveryDraft 同样；保留型号不被改动。
- 新增 `effect_model_voicings_are_distinct`：混响、延迟、合唱、镶边、移相在各自模块内每个配音字段的组合都不重复（箱头、驱动、预置族在各自的目录测试里已检查）。
- `editor_effects_test.cpp`：
  - 新增 `editor_model_browser_offers_no_empty_filters`：每个型号目录（箱头、驱动、混响、延迟、三种调制、预置族）打开后一页装下、没有编号范围；每个有型号的组都有按钮、空组没有，每个按钮和每个风格选项都列出至少一个型号。
  - 其余：原有类型标题（58 Clean Head、15 Digital Delay、16 Reverb、13 Chorus、12 Flanger、10 Phaser、13 Multitap Delay、11 Compressor、08 Wah、22 Mid Boost Overdrive）、宿主参数名、MODEL 按钮文字；驱动浏览器 24 款一页、无编号范围，`dz-1` 搜到 `drive.m015`，左键替换不关（TS、原有 Fuzz、Bit Crusher）、右键替换并关闭（八度法兹）；箱头浏览器 60 款一页、编号 01–60 无跳号、翻页停在唯一一页、无编号范围按钮，编号检索（`10-15`、`23`、`0-3`、`58-`）、名称里的型号数字（`5152`）、完整标题、`58 clean`、分组＋风格（高增益＋Modern）、模糊搜索（`bsmn`、`jcn 901`），左键替换不关、右键替换并关闭、选别的模块时关闭。

## 五、构建矩阵

最终工作树（`53f56ca` 加第 1 阶段与本次未提交改动，含审查修正）上按顺序跑 8 个配置：`cmake --build build/<预设> -j10`，`ctest --preset <预设> --no-tests=error --output-on-failure`。日志在 `outputs/2026-12-01-catalogue-trim/matrix/`，所有日志里没有 ThreadSanitizer、AddressSanitizer 或 UBSan 报告。

| 配置 | 构建 | 测试 | `core_effects` | `desktop_editor_effects` |
| --- | --- | --- | ---: | ---: |
| core-debug | 0 | 31／31 | 41.0 s | — |
| core-asan | 0 | 31／31 | 113.3 s | — |
| core-tsan | 0 | 31／31 | 252.7 s | — |
| desktop-macos-debug | 0 | 44／44 | 40.9 s | 12.9 s |
| desktop-amp-debug | 0 | 48／48 | 41.1 s | 13.2 s |
| desktop-amp-asan | 0 | 48／48 | 114.3 s | 37.0 s |
| desktop-amp-tsan | 0 | 48／48 | 253.6 s | 95.7 s |
| desktop-amp-release | 0 | 45／45 | 7.6 s | 3.6 s |

冻结样本 `v1-state` 至 `v7-controls` 的加载与渲染测试都在上面通过（未重新生成）。

**`core_effects` 耗时**（同一台机器，精简前取第 1 阶段矩阵 `outputs/2026-12-01-phase1-matrix/`）：Debug 45.5 → 41.0 s，ASan 124.9 → 113.3 s，TSan 281.0 → 252.7 s，各约少 10%。降得不多，是因为无分配检查从“每类代表型号”改成了全部 208 个型号都跑：覆盖更多，耗时被它吃掉了一部分；目录测试本身随型号数减少而变快。

第一轮矩阵（审查修正之前）的 core-debug、core-asan、core-tsan 也都是 31／31 通过，之后为修正 `modulation.chorus.m013` 的替代而中止重跑。

上表之后又改了：浏览器不列空组和空风格、`effect_model_voicings_are_distinct`、`editor_model_browser_offers_no_empty_filters`、文档。只重跑了受影响的测试（8 个配置各自增量构建后 `ctest -R "core_effects|desktop_editor_effects"`，日志 `outputs/2026-12-01-catalogue-trim/rerun/`），结果见下；其余测试组没有因此重跑。

8 个配置全部构建成功、所选测试全部通过，日志里没有 sanitizer 报告：`core_effects` 在 core-debug／asan／tsan 为 41.3／114.2／254.0 s，desktop-amp-debug／asan／tsan／release 为 41.7／114.0／255.5／8.0 s，desktop-macos-debug 42.1 s；`desktop_editor_effects` 在 desktop-macos-debug、desktop-amp-debug／asan／tsan／release 为 14.0／14.3／40.1／97.2／4.1 s。

渲染与哈希脚本、矩阵与重跑脚本都存在 `outputs/2026-12-01-catalogue-trim/`（`hash_models.py`、`matrix2.sh`、`rerun.sh`）。

## 未验证与待本人

- 原生窗口里浏览器一页 60 格的观感、无编号范围行和少了几个分组按钮后的布局：只有组件测试，未在原生窗口或 Logic 里看过。
- 翻页手势与编号范围按钮的代码仍在，但现在没有任何目录超过一页，组件测试只能检查“停在唯一一页”。
- 实琴听音：保留型号的声音与精简前逐样本相同，但从未经本人听音；被删型号打开为替代型号后的音色变化未听。
- 旧预设：本机已安装的 AU（11-28）保存过的工程若引用被删型号，打开后会换成替代型号、音色改变；没有在 Logic 里用真实旧工程验证。
- 仓库里精简前就有的品牌词（不是本次引入）：几份 11-10 至 11-18 的验收记录写到本机授权 IR 的文件名与描述，11-28 箱头记录的缩写规则举例里有一个品牌词。没有改历史记录，留待本人决定。
