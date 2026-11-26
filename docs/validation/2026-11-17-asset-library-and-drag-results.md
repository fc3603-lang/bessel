# 2026-11-17 Amp／Cab 库位；模块拖不到 Cab 后面

基于提交 `576fe83` 之后的工作树。

## 用户反馈（要点）

1. Amp 和 Cab 的预存（库位）还没做。参考 FM9 文档里 NAM 模块的做法。
2. Cab 前面的模块都拖不到 Cab 后面，提示 "Grid position is occupied; swap instead"。
3. 调音表提的那些问题还没改。

## 三、调音表“没改”

不是代码问题：

- 已安装的 AU 二进制里有新调音表（含 `tunerMute`、`A4 =` 等字符串），安装时间是 13:38。
- Logic 进程（以及它的 AUHostingService）是 12:54 启动的，在安装之前，内存里仍是旧版。
- 需要完全退出 Logic 再打开。同一个二进制里的菜单闪退修正，因此也还没有在 Logic 中得到确认。

## 二、拖不到 Cab 后面

- **找到并修正了一个缺陷**：
  - 加了 OUT 电平后，从 Cab 到 OUT 电平有一条连线，把模块拖到 Cab 后面就是“移到这条连线上”。
  - 处理器把这条编辑当成“动了电平”而拒绝（报 "The input and output levels stay where they are"）。
  - 现在“移到通向输出电平的连线上”是允许的。仍然拒绝的有：移动、替换、并联、删除电平本身，以及把任何东西放到输出电平之后。
- **用户看到的报错找到了原因**（审查子代理按几何推算，我用测试确认）：
  - 模块的圆形按钮约 56×56，格子却有 107×72。
  - 松手在 Cab 格子里、圆圈旁边的空白处时，编辑器认为“没放在模块上”，于是当作放到 Cab 所在格子。那一格已被占用，处理器就报 "Grid position is occupied; swap instead"。
  - “拖到 Cab 后面”时，最容易落在 Cab 圆圈右边一点，正好就是这里。
  - 修正：松手在某个模块的格子里任何位置，都算放在这个模块上（互换位置）；在被拖模块自己的格子里松手则什么都不做。
- 测试 `editor_a_module_drags_past_the_cab` 覆盖：
  - 用鼠标事件拖 Drive，有和没有 OUT 电平两种情况；
  - 放在 Cab 圆圈右侧 40 单位处（仍在 Cab 格子里），结果为互换、Drive 到了 Cab 后面；
  - 放在自身格子空白处，没有改动；
  - 放在 Cab 之后的 3 个格子正中，结果正确。
- 用旧的落点逻辑运行这个测试时失败，报错与用户看到的完全相同；修正后通过。修正前，“有 OUT 电平”的情况在临时探测中也被拒绝。

## 一、Amp／Cab 库位

参考 FM9：

- NAM Player 的 Type 页列出设备里存着的采样（capture），选一个就载入，可以按编号、名称、类型排序和筛选。
- Cab 有 1024 个用户 Cab 位，配有 Manage Cabs 工具。

本次只做“编号列表＋从列表选取”。

- **库**：NAM 和 IR 各一个编号列表，每个最多 1024 项。每项记编号、名称（默认取文件名）和文件路径。
  - 只记录引用，不复制文件。
  - 工程仍以文件路径和校验值为准，所以在库里删除或重排条目不会改变已保存的声音。
  - 索引文件是 `~/Library/Application Support/HANKEL DSP/BESSEL/Asset Library.json`。环境变量 `BESSEL_ASSET_LIBRARY` 可以指向别的文件，测试用它，从不碰真实的库。
  - 整个文件一次写入（临时文件替换）；索引损坏时视为空库。
  - 只在消息线程读写，音频处理不接触。
- **界面**：
  - 选中任意 NAM 或 Cab 模块时，检查器里显示 "NAM library..." 或 "IR library..."。
  - 板上还没有 Amp 或 Cab 时，顶栏也有这两个按钮。
  - 点开是一个平铺菜单：
    - 编号条目，当前文件打勾，文件丢失的显示 "(file missing)" 且不可选；
    - "Add a NAM/IR file to the library..."：选文件，存进第一个空位，并载入；
    - "Remove NNN from the library"：只删条目，不删文件，也不影响正在用它的工程。
  - 从网格加 Amp 或 Cab 时，也先弹出这个菜单，不再直接打开文件夹。
- **换文件时保持模块身份**：
  - 新增 `requestEditorModuleAsset(instanceId, path, token)`：给已有的 NAM 或 Cab 模块换文件，身份、格子、Scene 值和自动化都保留。
  - 以前，非默认的 Amp／Cab 模块只能用 Replace，会变成新模块，丢掉这些设置。
  - 走 `startGraphJob`，计入撤销历史；文件读不出时保留当前声音和文件。
- **审查后的修正**：
  - 索引文件位置：macOS 上 JUCE 的“应用数据”目录是 `~/Library`，现在补上 `Application Support`。
  - 索引存在但解析不了时，绝不覆盖，以免一个坏字符就清空整个库；此时加入和删除都会失败，原文件保持不动。
  - 编辑令牌改在菜单打开时取得。菜单或文件框开着时，工程被恢复或换了预设，这次选择就不会作用到别的模块上。
  - “库没能记住这个文件”的提示，以前会被随后的状态覆盖，现在能显示出来。
  - 文件框从当前文件所在的文件夹打开。
  - 手工改坏的非绝对路径条目会被忽略。
- **测试**：
  - `asset_library_numbers_files_and_keeps_kinds_apart`：
    - 编号从 1 起，已有文件返回原编号；
    - NAM 与 IR 分开；
    - 另一实例读到同一列表；
    - 删除后空位复用，删除不碰文件；
    - 文件丢失时标记 missing；
    - 索引损坏时列表为空，且不会被覆盖；
    - 非绝对路径的条目被忽略；
    - 默认位置在 Application Support 下；
    - 环境变量可改索引位置。
  - `editor_a_cab_module_takes_another_file_and_stays_itself`：
    - 第二个 Cab 换 IR 后身份、格子、类型不变，另一个 Cab 不受影响；
    - Scene 2 的 bypass 值保留，Scene 1 仍是自己的值；
    - 宿主自动化在再次换文件后仍在；
    - 非 NAM／Cab 模块、空路径、过期令牌都被拒绝；
    - 读不出的文件会报错，并保留原文件。

### 有意留到以后

- 列表的排序、按类型筛选、改名、拖放导入（FM9 的 Manage Cabs）。
- NAM 模块的 Input Gain、Output Level、Tone Stack、Info 页（采样元数据）。
- 把库放进预设库文件夹随预设一起迁移。

## 未验证

- 没在 Logic 中操作：库菜单、加文件、换文件后的声音。弹出菜单和文件选择框只有组件测试和代码审查，没有真实点击。
- Logic 的 AU 宿主进程能否写入 Application Support 目录。写不进时，文件仍会载入，但会提示“库没能记住它”。
- 已知未处理：
  - 文件在处理器验证之前就存入库，坏文件会一直留在列表里，需要手动删除；
  - 两个进程同时写库时，可能丢失一次更新；
  - Logic 的 AU 宿主若在沙盒中运行，可能有自己单独的一份库。

## 矩阵结果

审查修正之后：core-debug／asan／tsan 各 31/31；desktop-amp-debug／asan／tsan 各 46/46（用户素材测试开启）；desktop-macos-debug 42/42；desktop-amp-release 43/43。AU 探针 PASS，`auval -v aufx Bssl Hnkl` SUCCEEDED，已覆盖安装到用户授权的组件目录。改动经 `checker` 子代理审查，确认的问题见上文“审查后的修正”。
