# M4 桌面适配入口

M4 为内部 Utility 薄适配：真实 AUv2、VST3 与独立版调用同一个 C++ 核心。2026-11-10 新增[首个共用正式编辑器切片](2026-11-10-m7-first-editor-results.md)，仅默认 Gain 串行图与真实主总线电平，完整编辑器和真实 Amp／Cab 仍待实现。Logic、Cubase 和物理声卡验收分别保留；离线格式测试不代替实际宿主工程。当前已安装 AU 和 M4 停止点见[本地交接](../handoff/2026-11-09/HANDOFF-M4.md)，新面板没有覆盖该安装。

## 构建

默认核心构建 `BESSEL_BUILD_DESKTOP=OFF`，不需要 JUCE。桌面构建必须显式提供锁定源目录；CMake 不下载、不安装插件。版本、源树哈希和许可记录见 `third_party/juce.lock.json`、`third_party/manifest.json`。当前使用 JUCE 9.0.5 的固定提交；内部开发签名不表示具备分发许可或完成公证。

```sh
python3 tools/dependencies/verify-juce.py --help
cmake --preset desktop-macos-debug
cmake --build --preset desktop-macos-debug
ctest --preset desktop-macos-debug --no-tests=error --output-on-failure
python3 tools/validation/verify-desktop.py --output outputs/validation/my-desktop-run
```

`verify-desktop.py` 默认检查 Debug、Release；可通过 `--presets desktop-macos-asan desktop-macos-tsan` 检查桌面 sanitizer。输出包含实际命令、退出码、日志哈希、前后源文件清单与暂存产物身份。请选择新的证据目录。当前预设目标为 macOS arm64、最低部署版本 14；最低版本兼容性仍需要对应系统实测。

产物名为 `BESSEL Development`，插件 bundle ID 为 `com.hankeldsp.bessel.development`，独立版加 `.standalone`；AU 类型 `aufx`、厂商 `Hnkl`、子类型 `Bssl`。标识为内部开发用途，发布前另行确认。

2026-11-19 起，插件按 MIDI 设置分成三个 JUCE 目标（见 [MIDI 与 Control Map](2026-11-19-midi-control-map-results.md)）。原因是 JUCE 在编译期决定是否收 MIDI，而 AU 收 MIDI 就会变成 aumf：

- `bessel_plugin`：AU，`aufx Bssl Hnkl`，不收 MIDI，与以前相同；
- `bessel_vst`：VST3，用同一组代码，两个 class ID 不变，接收 MIDI；
- `bessel_midi_au`：AU，`aumf Bsmc Hnkl`，名为 “BESSEL Development MIDI”，bundle ID 加 `.midi`，只供 Logic 试用。

`bessel_desktop_stage` 暂存四个包：AU、VST3、AU MIDI、Standalone。`desktop_plugin_identity` 读取暂存包，检查这三个身份。

`bessel_desktop_stage` 在原始构建目录以外创建有所有权标记的本地暂存目录，位置见对应 `CMakeCache.txt` 的 `BESSEL_DESKTOP_STAGE_DIR`。它只复制生成内容与权限、进行本地 ad-hoc 签名并严格读回校验；保留源包元数据，不移除隔离标记，不复制到系统插件目录。这样可避免 Documents 的 FileProvider 元数据破坏资源签名。`stage-report.json` 记录三个包及可执行文件哈希。签名会改变 Mach-O 的签名内容，所以源和暂存可执行文件哈希不要求相等。

## 音频与状态契约

- 主声道支持 1→1、1→2、2→2，辅助输入可为 0／1／2；缺失输入为静音。核心显式输入编号为主 0／1、辅助 2／3。Standalone 的处理器另有 IN3、IN4（核心 4–7）和 OUT2–OUT4（核心 2–7）的立体声总线；插件声明的总线不变（2026-11-19，见[多路 I/O 第 2 步](2026-11-19-multi-io-step2-results.md)）。
- 128 个固定参数 ID 为 `bessel.host.000` 至 `bessel.host.127`，宿主显示 `Host Slot 001` 至 `128`。默认首槽控制 Utility Gain，归一化 0.53125 为 1 倍，0.515625 为 0.5 倍。Gain 使用核心的 64 帧平滑；此参数范围不是最终 Amp 界面设计。
- 参数回调只更新锁自由原子值；实际 process 扫描固定容量事件、借用音频指针并进入核心。已占用槽的宿主读数跟随实际应用状态，更新使用 CAS，保留更新较晚的宿主写入。没有音频回调内的快照编解码或宿主通知。
- 初次准备在音频回调接管前预滚动；运行中 DAW 恢复按实际应用 request ID 和平滑进度保护首块，输出保存音色或静音。后续预设替换接管门控，不能等待已经被覆盖的请求。显式恢复在首次回调前经历 release／reprepare 仍保留恢复意图。
- 宿主明确标记非实时处理时，晚于 prepare 的恢复先在同一音频消费者内处理固定 128 帧零输入，使当前 Utility 恢复与 64 帧 Gain 平滑完成，再处理真实输入，避免离线文件丢失首块。预滚动不推进宿主时间轴，使用固定栈存储；实时门控仍保留。此策略尚不证明未来 Amp／Cab 的历史或尾音恢复。
- 参数文字的长度上限为零或负数时返回完整值，正数才截断，符合 JUCE AU 的文字查询约定。通用宿主滑块的步进精度与参数实际精度不同；精确参考测试输入归一化数值文字，不能据滑块量化结果放宽音频阈值。
- 原生 Rig 与 DAW 状态使用既有核心格式。适配层 `BESSELHS` 有版本、长度、校验和及配置／已应用两种状态。保存采用一致的已应用声音；recovery draft 不自动发声。尚未进入核心帧的宿主写入不冒充已应用状态。
- 活跃处理期间可以切换到延迟不同的计划（2026-11-12 起；此前明确拒绝）。音频线程应用新计划后，下一次非实时的 `readEditorState` 在放开主锁后调用 `setLatencySamples` 通知宿主；编辑器关闭时没有这次读取，宿主要到下次 prepare 才看到新值。宿主对运行中延迟变化的实际补偿行为未在 Logic／Cubase 验证。未准备状态可重新准备。默认内建 Rig 随支持的声道选择调整，自定义 Rig 的不可用端口继续拒绝。
- prepare／release／销毁要求外部先停止并 join 回调；process 只有一个消费者。核心 stop 请求不是 join。参数原子是 lock-free，不承诺任意竞争下的 wait-free，也不承诺采样级宿主自动化。

## 三层验证

1. 标准库契约与实际处理器：总线、时钟、状态、设备门控；实际 processor／bridge 输出比较、零帧与分段、恢复顺序、并发快照、错误保持旧音色，以及受检 C++ 分配／释放。模拟设备测试只证明门控状态机。
2. 隔离格式：VST3 测试真正加载暂存包、创建无编辑器实例、处理常量输入、改变参数、序列化，并在 96 kHz 的新实例恢复。独立版 `--verify-closed` 在 AppKit 初始化前检查真实后端构造未创建设备。AU 另有 `bessel_au_format_probe`，通过 Apple 的进程内 AudioComponentRegister 加载实际 AU 包，检查参数、音频和新实例恢复；一些执行沙箱会拒绝注册并返回失败，不做跳过。它需要允许进程内注册的执行环境，作为独立命令记录，不计入默认 CTest 的 26 组。
3. 真实操作：独立版启动、Global Setup 的设备选择与实际状态单独观察（自动化启动设 `BESSEL_STANDALONE_NO_AUDIO=1`）；Logic AU、Cubase VST3、真实声卡按 [Logic 清单](../../tests/host/logic-au.md)、[Cubase 清单](../../tests/host/cubase-vst3.md)、[独立版清单](../../tests/host/standalone.md) 验证。没有本人的具体授权不安装、扫描插件或开启物理音频。

物理驱动锁、任意系统分配器、deadline／dropout、端到端延迟、峰值内存、Windows／Intel／通用包和其他 macOS 版本尚未据此验证。

## 单独执行 AU 离线探针

完整桌面构建会生成 `build/<preset>/bin/bessel_au_format_probe`。从该配置 `stage-report.json` 取得 AU 的实际暂存路径，执行：

```sh
build/desktop-macos-debug/bin/bessel_au_format_probe "<实际暂存目录>/BESSEL Development.component"
```

这只在当前进程注册工厂；不安装到 AU 搜索路径，不启动 Logic 或声卡。当前 Codex 执行沙箱返回注册失败；本轮在批准的沙箱外执行环境完成四种配置的真实验证。普通构建命令不会自行改变权限。遇到注册失败须保留非零结果，不能当作音频测试通过。
