# BESSEL 工作交接

记录日期：2026-11-08，Asia/Shanghai。产品 BESSEL，品牌 HANKEL DSP；方向为 Amp Modeling & Multi-Effects，独立 C++ 音频核心 + JUCE 桌面适配，后续评估硬件。

**当前状态：用户要求暂停开发。** 最近请求授权整理文件并备份至既有 GitHub 私有仓库 `fc3603-lang/bessel`。备份完成后继续保持暂停；另一设备开始开发前须取得继续指令。此前“继续做，直到把额度用完”已被后来的暂停覆盖。

## 用户决策与优先级

- 目标 DAW：**Logic Pro 和 Cubase**；对应 AU 和 VST3，并有独立 Standalone。
- 已要求先实施 M0＋M1，随后多次要求推进，工作已完成到 M3 并进入 M4。
- 优先可离线、可重复验证的最小核心；真实 Amp/Cab、尾音、正式 UI、硬件放在依赖成立后推进。
- 不以编译、模型自报、旧测试通过或空测试代表本轮声音和宿主验证。
- 没有启动扬声器／真实声卡、修改音量、安装插件、启动 DAW 扫描、公开分发或注册后台开发任务。本次 GitHub 私有备份不扩展这些授权。

## 已交付与验证

| 阶段 | 结果 | 实际验证及文档 |
| --- | --- | --- |
| 原型 | 无真实音频交互原型，路由和 Tempo 检查 | `docs/prototypes/README.md`；两项 Node 检查历史退出 0，覆盖局限已记录 |
| M0／M1 | C++20 核心、离线渲染、DAG、串并联、显式声道转换、延迟补偿、实例隔离 | 四配置各 7/7 CTest，25 C++＋15 Python CLI；独立参考 WAV 读回；`docs/validation/2026-11-06-m0-m1-results.md` |
| M2 | RealtimeEngine／RigService、后台准备、块边界提交、取消及非实时回收 | 四配置各 12/12 CTest，55 C++＋15 CLI；真实并发压力、ASan／UBSan／TSan；`docs/validation/2026-11-07-m2-results.md` |
| M3 | 参数／Scene／宏／控制权／Host Slot、平滑、Rig／DAW 状态、原子保存 | 最终四配置各 17/17 CTest，125 C++＋19 CLI，零跳过、无源码漂移；`docs/validation/2026-11-08-m3-results.md` |
| M4 核心增量 | HostValueEvent、audioApplied、宿主总线／时钟、HostState codec、依赖完整性门禁 | 最新主构建 `build/m4-controller-core` 的实际 CTest **20/20**；分项审查通过，详见下文 |

M3 最终矩阵于 2026-11-08 07:16:29～07:17:28 完成；独立进程 DAW 恢复和源音频字节一致。每配置新压力场景有 10000 个控制命令＋101 个图请求。最终证据审计退出 0，两项整体审查发现已修正并独立重放。结果限定在 Utility Gain／Bypass 核心子集，不能推成完整音频产品。

M0～M3 原始证据分别为 `outputs/validation/m0-m1-2026-11-06/`、`m2-2026-11-06/`、`m3-2026-11-07/`。历史文档中的“没有 Git 元数据”描述的是当轮事实；这次首次恢复远端历史并新增备份提交，不改变原先证据。

## M4 暂停位置

设计：`docs/superpowers/specs/2026-11-08-bessel-m4-adapter-design.md`；实施计划：`docs/superpowers/plans/2026-11-08-bessel-m4-implementation-plan.md`。执行现场在 `.superpowers/m4/`，证据在 `outputs/validation/m4-2026-11-08/`。执行账本部分复选框落后于分项结果；以下按文件和实际日志区分状态。

### 已验证部分

1. **音频 Host 值和实际应用身份**：`HostValueEvent`、`HostValueOutcome`、`PreparedControl::applyHostValue`、`RealtimeEngine::process` 尾随事件 span、`audioApplied()`。固定容量、无音频字符串和 ticket 构造，块边界在图提交后处理。9 个分项测试及 scoped spec／quality review 通过；见 `task-1-report.md`、`task-1-review.md`。
2. **宿主总线／时钟**：`include/bessel/desktop/host_contract.hpp` 和 `src/desktop/host_contract.cpp`。支持 1→1、1→2、2→2，aux 为 0／1／2；main 映射核心输入 0／1，aux 映射 2／3。缺失输入静音，输出严格匹配。外部 tempo／transport 解析及内部时钟。7 个独立测试；另有实际核心 aux 混音、输入输出原地通道置换、mono→stereo 共 2 个集成测试，C++ 分配／释放探针计数 0。
3. **HostState 容器**：`adapters/juce/HostState.hpp/.cpp`。128 个参数 ID `bessel.host.000`～`127`；区分从未处理的 RigPreset 配置与实际 DawState。8 字节 magic `BESSELHS`，版本／种类／SHA-256／128 个 float32LE／长度／原生核心状态，严格大小和有限值／映射一致性检查。12 个分项测试通过。
4. **依赖锁／门禁**：`third_party/juce.lock.json`、`tools/dependencies/verify-juce.py`、`cmake/JuceDependency.cmake`。JUCE **9.0.5**，commit `d60b7a78030661574a615b586d9325ba7a7fa7dd`；5194 文件整树指纹，不接受只有相同版本号的残缺目录。3 个失败优先测试通过。公开来源许可为 JUCE AGPLv3／商业双许可、随附 VST3 SDK 3.8.0 MIT；此处只保存内部备份，没有商业许可或公开发布结论。
5. **实际默认集成**：`state-integrated-test-20261108T074824790183.log` 中 `100% tests passed, 0 tests failed out of 20`。HostValue／host contract／HostState／依赖辅助的独立审查文件为 `.superpowers/m4/helpers-review-report.md`，12 个文件哈希和 M3 基线差异核对通过。

### 已有实现但未完成验收

- **BesselProcessor**：`adapters/juce/BesselProcessor.hpp/.cpp`、`HostParameter.hpp/.cpp` 与 `tests/desktop/juce_processor_test.cpp`。公开头文件已冻结；已完成初次 JUCE Debug configure/build，stub 下 3/3 行为失败记录保留。后续实现已写入，暂停时正准备第一次 green 构建，**没有可确认的 green 结果**。优先核对编译及全部恢复／并发／延迟边界，不能把 stub 的编译成功代表最终实现通过。
- **DeviceSession**：`include/bessel/desktop/device_session.hpp`、`src/desktop/device_session.cpp`、`tests/desktop/device_session_test.cpp`。假 backend 的默认关闭、配置边界、启停顺序、失败清理／重试、析构归属共 6 个用例，现存 `device-gate/final-run.json` 和 sanitizer 日志退出 0。尚未接入顶层 CMake／真实 JUCE backend／UI，尚无独立 scoped review；只证明状态机的模拟行为。

### 尚未实现／实测

- 自定义 Standalone app、真实设备 backend 和离线可测的实际回调桥接。**不能使用默认启动就打开设备的 JUCE Standalone 包装器。**
- AU／VST3 完整产物构建、包身份及真实格式验证；Logic AU、Cubase VST3 的加载／自动化／离线导出／工程恢复／延迟对齐。
- 实际声卡开关、掉音和实时 deadline、本人听音。后续必须遵守明确授权。
- M5 真实 Amp／Cab、M6 淡化和尾音、M7 正式界面、M8 纵向样机、M9 硬件、M10 测试版。

## 恢复开发的建议顺序

1. 先读 `CROSS_DEVICE.md`、项目 `AGENTS.md` 和本文件，核对工作区／Git 状态和当前源码哈希。保留所有已有修改；未通过或中断日志不要删。
2. 使用新构建目录核对当前 BesselProcessor。按 `.superpowers/m4/task-3-processor-brief.md` 补齐实际音频、固定参数 ID、配置与已应用状态、运行中恢复隔离、无分配、48／96 kHz 重 prepare、延迟／尾音、状态错误保留旧声音及线程 join 后销毁的测试。公开头文件已冻结，勿从旧 stub 测试推断完整覆盖。
3. 核对 DeviceSession 的源码哈希及 6 个假 backend 用例，将其接入默认构建并做独立审查，再实现真正默认关闭的 Standalone。
4. Standalone 采用自有 AudioIODeviceCallback 桥接：预分配缓冲、先读全输入再写输出，处理原地声道置换和超长块；整个桥接回调外包实际分配／释放探针。已检查固定版本 JUCE `AudioProcessorPlayer::audioDeviceIOCallbackWithContext` 内含 `ScopedLock`，不能据此声称整条回调无锁。
5. 等所有相关源文件冻结，重跑 M4 的默认四配置与 desktop Debug／Release，对实际处理器和新桥接做运行期检查及独立审查，再整理新的 M4 结果。**编译时不要修改该构建正在使用的源码或 CMake。**
6. 有具体产物后再按授权完成隔离 AU／VST3／Standalone 验证。暂缺 Cubase 环境不阻断本机核心推进，但对应验收保持未验证。不能把 M4 总阶段勾选完成。

## 构建入口（供恢复后运行，本次备份未重新执行）

```sh
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug

# 整个默认核心矩阵及原型检查，必须写新的证据目录：
python3 tools/validation/verify-core.py --output outputs/validation/<new-run-id>

# 确认固定 JUCE 源码路径存在后：
python3 tools/dependencies/verify-juce.py build/dependencies/JUCE-d60b7a78030661574a615b586d9325ba7a7fa7dd
cmake --preset desktop-macos-debug
cmake --build --preset desktop-macos-debug
ctest --preset desktop-macos-debug
```

desktop 默认关闭，核心无需 JUCE。便携包没有 `build/`，须从完整包取得指定 JUCE 源码或从 lock 中官方 URL 获取完全相同的归档并验证。CMake 不自动下载／安装。当前 desktop 代码可能无法编译或测试失败，这是已标明的未完成工作，不通过删除检查掩盖。

## 关键接口和实时边界

- `Engine` 为 M1 同步入口，loadRig／prepare 不能与 process 并发；M2 `RealtimeEngine` 固定槽／队列，不把 shared_ptr 最后释放留给音频线程。
- accepted ≠ applied；后台准备成功也不等于音频已采用。以实际 requestId／generation／controlRevision 及回执确认，不拼接跨来源快照。
- `audioApplied()` 仅供同一逻辑音频线程 process 之后读取；非实时侧用 `readApplied`／`readDawState`。销毁前外部停止并 join 回调，requestStop 本身不是 join。
- 新图 Preparing 时保留旧声音；保存正在应用的状态及可恢复 draft，不能把尚未运行的默认配置假扮实际声音。
- 普通预设与 DAW 恢复不同：普通替换默认保留已有 Host 映射；DAW 恢复精确保留实际 Scene／宏／Stomp／Host 值。无效历史 slot 保留身份和值且不控制参数，可与一个新的有效 owner 共存。
- `HostState` 的 occupied Host slot 以原生核心映射为权威；数组与核心矛盾必须拒绝。无绑定 slot 的值独立保存。
- Gain 线性范围 [-16,16]，64 帧平滑；Host slot 0 默认 unity 归一化 `.53125`。128 个 ID 固定，后续不得按界面节点顺序重新编号。
- 回调中不做文件／网络、锁等待、动态分配或大对象析构。new/delete 探针只证明所截获的 C++ 分配，不等于 malloc／所有系统调用／硬件性能已验证。

详见 `docs/validation/audio-entrypoints.md`、`realtime-entrypoints.md`、`control-state-entrypoints.md`。

## 环境与依赖

本机 macOS 26.2 arm64，Xcode／SDK 26.2，Apple Clang 17、CMake 4.3.3、Python 3.14.6，make 可用、未发现 Ninja。Logic Pro 11.2（6306）通过 plist 只读确认，尚未启动；有限目录检查未找到 Cubase。跨设备应重新核对，不继承这些环境结论。

JUCE 归档 SHA-256：`8237b2976871982eb9107fd67b576d95bf02355d99540a0127c4e7c001ecd9f5`；整树 canonical manifest 指纹 `7f405694fc46c102722c05cc1c0ea8152d5a0bfecdf7fc703b0a35dcb4ded9ae`。完整包保留 `build/dependencies/` 的归档及源码；锁文件和许可证在 Git 中。

原开发路径 `/Users/fc/Documents/bessel audio/bessel-main` 没有 Git 元数据。此次备份使用相邻独立 clone 保留已有 `main` 历史，之前的验收哈希和 baseline 快照不改写。完整包中的旧 CMakeCache 路径不可直接跨设备复用。

## 可直接交给另一设备的继续提示

> 请先阅读 CROSS_DEVICE.md、docs/handoff/2026-11-08/HANDOFF.md 和 AGENTS.md。当前开发此前已暂停；现在我授权继续 BESSEL 的 M4。先核对代码与历史证据，完成真实 JUCE 处理器验证，再做默认设备关闭的自定义 Standalone。不要将旧的 20/20 默认核心结果作为实际 JUCE 通过；不要打开真实声卡、安装插件或启动 DAW 扫描，直到有具体授权。保持源码／构建输入冻结并保存真实失败与通过记录。
