# 2026-12-01 第 1 阶段：工程清理、TSan 偶发失败修复、文档单一事实源

基于提交 `53f56ca`（`feature/generic-graph`）之后的工作树。矩阵编号：V11、V15（新增）。

## 一、TSan 偶发失败：`editor_busy_moments_do_not_flicker_controls_off`

### 现象

11-18 起，desktop-amp-tsan 下这个测试多次以 `flickers == 0` 失败（见 11-18 autoshunt、11-19 多份记录），TSan 从未报告数据竞争。11-20 之后的矩阵没再出现，但原因一直没查。

### 复现

- 当前代码上原测试：空闲时单独跑 6 次（日志未保留）、8 份并发跑 1 轮（`outputs/2026-12-01-tsan-flicker/load-*.log`，均 93 个用例 0 失败），全部通过，没有复现。
- 临时诊断测试（`--group diag`，已删除）在同一循环里同时记录两种判定：测试自己那次 `readEditorState()` 是否忙（原判定），和编辑器自己的读取是否忙（`lastFullReadMs` 是否变化）。TSan 下 3 次运行中第 3 次复现。诊断只输出到终端，没有存日志；原始输出行如下（`oldFlicker` 原判定、`editorFlicker` 按编辑器自己的读取、`testFreeEditorBusy` 同一轮里测试读取空闲而编辑器读取忙；`added=1` 是只加了一个 Drive，诊断里其余添加被拒绝）：

  ```text
  DIAG added=1 oldFlicker=0 editorFlicker=0 testFreeEditorBusy=95 disabled=0 maxEditorAge=334
  DIAG added=1 oldFlicker=0 editorFlicker=0 testFreeEditorBusy=100 disabled=0 maxEditorAge=378
  DIAG added=1 oldFlicker=149 editorFlicker=0 testFreeEditorBusy=96 disabled=149 maxEditorAge=802
  ```

  整理成表：

  | 运行 | 原判定的“闪烁” | 按编辑器自己读取的闪烁 | 测试读取空闲而编辑器读取忙 | 控件被禁用 | 编辑器最长未读到空闲 |
  | --- | --- | --- | --- | --- | --- |
  | 1 | 0 | 0 | 95／400 | 0 | 334 ms |
  | 2 | 0 | 0 | 100／400 | 0 | 378 ms |
  | 3 | **149** | **0** | 96／400 | 149 | **802 ms** |

### 根因

直接原因（证据充分）：测试的判定依据和被测代码的判定依据不一致。

1. 测试每轮先自己调一次 `p.readEditorState()`，用它是否空闲来更新 `lastFree`，再调 `editor.refreshFromProcessor()`，而编辑器在里面**另读一次**。
2. 宿主线程的 `getStateInformation` 用阻塞的 `lock_guard` 取处理器主锁。测试那次读取拿到锁时，宿主线程在锁上等；测试一放锁，宿主线程可能马上拿到，紧接着的编辑器 `try_lock` 就失败。上表约 1／4 的轮次是“测试空闲、编辑器忙”，所以两次读取的结果经常不同。（推断，未证明：这种交替可能加剧编辑器连续读不到空闲。第 1、2 次运行有同样比例却没失败；编辑器自己的读取放锁后宿主线程同样会接手，所以长时间连续忙碌主要来自 TSan 下保存很慢。）
3. TSan 下编辑器可能连续超过 500 ms 读不到空闲（第 3 次运行 802 ms）。编辑器按设计（`contendedHoldMs`）把超过 500 ms 的忙碌显示出来，控件被禁用；测试却因自己的读取刚空闲过而把它算作闪烁。第 3 次运行里 149 个被禁用的帧，全部发生在编辑器自己已超过 400 ms 没读到空闲之后，按编辑器自己的读取算闪烁为 0。

所以产品代码的保持逻辑没有错，错的是测试的判定。没有加 sleep、没有放宽阈值。

### 修正

- `BesselEditor::lastFullReadMs()`：编辑器最近一次读到空闲的时间（公开给测试）。
- 保持规则抽成纯函数 `BesselEditor::holdsBusyRead(readContended, shownContended, readAtMs, lastFullReadAtMs)`，`refreshFromProcessor` 调用它，行为不变；`contendedHoldMs` 移到公开区。
- `editor_busy_moments_do_not_flicker_controls_off` 改写：去掉测试自己的读取；每次刷新前后比较 `lastFullReadMs()`，不变即这次读取忙；忙且距上次空闲不到 400 ms（留 100 ms 给读取到检查之间的时间）时控件必须可用，空闲读取后控件必须可用；另要求确实发生过忙碌读取（`contended > 0`），并且有忙碌读取落在保持期内（`held > 0`）。
- 新增 `editor_busy_read_hold_rule`：给定时钟的确定性测试，覆盖空闲读取、保持期内、刚好 500 ms、超过 500 ms、已显示忙碌后、首次读取，以及 30 Hz 连续忙碌时恰好保持 16 帧后显示忙碌。原记录（11-17）列为局限的“忙碌超过 500 ms”分支现在有确定性覆盖。

### 验证

- 修正后 desktop-amp-tsan 的 `editor_effects` 组 8 份并发运行：两个测试 8／8 通过，日志没有 ThreadSanitizer 报告（`outputs/2026-12-01-tsan-flicker/fixed-*.log`）。
- **测试仍然有效**：在 desktop-amp-debug 上临时把保持关掉（`held = false && …`），改写后的线程化测试失败于 `editor_effects_test.cpp:1430: flickers == 0`（终端输出，未存日志）；恢复后通过。（确定性测试只检验规则本身，这时不失败是预期的。）
- 测试里 `model`（MODEL 按钮）总是可用（`BesselEditor.cpp` 无条件 `setEnabled(true)`），实际起作用的是 Drive 模块按钮；这是原测试就有的情况，没有改。
- 完整矩阵见第四节。

## 二、`.superpowers/` 移出 Git 追踪

- `.superpowers/` 早已在 `.gitignore` 里，但 315 个历史快照文件（m0-m1、m2、m3、m4、m7-module-inspector、m7-serial-swap）仍被追踪。用 `git rm -r --cached` 移出索引，本机文件全部保留（移出前逐个确认存在，并另存一份 `outputs/2026-12-01-superpowers-backup.tgz`）。
- 旧验收记录里指向 `.superpowers/` 的路径保留原样，作为原机器上的本机证据；`docs/development-rules.md` 的“入口与文档”说明了这一点。`include/bessel/control/README.md` 改为指向已追踪的 M3 记录。

## 三、文档单一事实源

- `docs/design/2026-11-04-*.md`（3 份）、`2026-11-06-*.md`、`2026-11-17-grid-routing-plan.md` 顶部加“历史设计基线”说明：不再更新，冲突时以 `AGENTS.md`、`docs/development-rules.md` 和最新验收记录为准；11-17 方案另注明连线规则后来的三次修订。
- `docs/development-rules.md`：
  - 开头声明它是现行规则的单一事实源，历史设计与旧记录的关系；
  - “里程碑现状”改为当前基线（原文停在 11-10 的 M7 首个切片），早期里程碑保留为一段；
  - “入口与文档”补上 `adapters/juce/`、桌面入口、验收矩阵，删去已过时的“技能中的无音频入口”说明；
  - 新增“预设 Schema 演进”：schema 1→9 每一版新增或改变什么、旧文件读入时怎样、有没有换算、对应记录，以及几项“默认值逐样本不变所以没升 schema”的改动。内容按 `control_document.hpp`、`parameter_migration.cpp`、`state_codec.cpp` 核对；
  - 删除已被“扁平外观”取代的“玻璃模块”规范，小节改名“网格动画、连线点与 IN／OUT 行”，只保留仍有效的动画规则（`ModuleButton::Spring` 60 Hz、不提高 30 Hz 定时器、断言不依赖动画相位）。
- `AGENTS.md`：项目方向一段改为指向 `docs/development-rules.md`（单一事实源），11-04 平台设计标为历史基线；删去过时的“技能中的无音频入口”说明。硬性禁令未改。
- `docs/validation/acceptance-matrix.md`：状态改为当前基线并强调证据层次；更新 V01、V02、V05、V11、V12 的当前状态；新增 V15（编辑器忙碌与并发读取）；“首个纵向样机”标为历史；构建入口要求改为现状。
- `.agents/skills/bessel-development/SKILL.md`：重写“当前基线”（实际构建预设、8 配置矩阵、渲染与桌面验证脚本、按组过滤、宿主清单）、“不能充当验收证据的”清单，并加“偶发失败”的处理方法；去掉“尚无构建入口／只有无音频原型”的过时描述。

## 四、构建矩阵

第 1 阶段工作树（`53f56ca` 加本阶段未提交改动）上按顺序跑 8 配置矩阵（`cmake --build build/<预设> -j10`，`ctest --preset <预设> --no-tests=error --output-on-failure`，日志在 `outputs/2026-12-01-phase1-matrix/`）：

| 配置 | 构建 | 测试 |
| --- | --- | --- |
| core-debug | 0 | 31／31 通过 |
| core-asan | 0 | 31／31 通过 |
| core-tsan | 0 | 31／31 通过（`core_effects` 281 s） |
| desktop-macos-debug | 0 | 44／44 通过 |
| desktop-amp-debug、desktop-amp-asan、desktop-amp-tsan、desktop-amp-release | — | 未跑完：本人随即给出目录精简任务，为开始改源码而中止。这几项由目录精简之后的合并矩阵覆盖：8 个配置全部通过，desktop-amp-debug／asan／tsan 各 48／48、release 45／45（见 `2026-12-01-catalogue-trim-results.md` 第五节）。 |

修正后的两个防闪烁测试另在 desktop-amp-tsan 上 8 份并发通过（第一节）。

## 未验证与待本人

- 修正只改了测试判定和一个等价的纯函数抽取，原生窗口与 Logic 中“菜单不再一闪就关”仍待本人确认（11-17 起一直待确认）。
- 当前代码上的原测试没有在原判定下复现失败；根因由诊断测试的两种判定对比支撑（第 3 次运行），不是在出问题的历史提交上复现。
