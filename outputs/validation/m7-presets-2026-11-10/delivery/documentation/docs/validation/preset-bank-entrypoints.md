# 原生预设库入口

当前切片为规范串行链Input→Gain→可选NAM→可选Cab→Output，固定Host Slot001→`g.gain`。泛型Rig／DAW状态格式和宿主program数量保持既有契约。此页描述实现入口，最终验收状态以本轮结果记录及`.superpowers/m7-preset-bank/CONTINUE.md`为准。

## 原生面板

1. 用Library选择显式库文件夹；实例启动不会自动打开其他实例的库或最后声音。
2. Save As保存打开对话框时的声音，在001–120选择位置并填写名称。已有位置需勾选Replace；切换位置会撤销旧覆盖同意。库在别处被修改时，旧token会拒绝覆盖。
3. Save更新本实例已绑定位置；尚无绑定时进入Save As。Gain／资产编辑保留当前位置，外部宿主状态恢复清除绑定。
4. Presets分为001–040、041–080、081–120。已有位置载入，空位置进入Save Here，不清空当前音色。

音频关闭时保存当前配置和请求Gain；载入先按48kHz离线预检，仍不打开设备。已准备的处理器等待目标ticket真正应用后才改变绑定位置。受保护恢复可能暂时静音，不代表无缝切换。Scenes／macros／Stomps或其他Host映射不属于本切片。

## 非实时API

`include/bessel/application/preset_bank.hpp`提供`PresetBank(root)`：

| 操作 | 结果／调用方责任 |
|---|---|
| `refresh()` | 读回固定120项和全库revision；新显式文件夹可初始化空索引 |
| `readSlot(slot, expected)` | 验证位置token、blob哈希、codec与预设；不准备DSP |
| `saveSlot(request)` | 使用目标token和显式覆盖意图；提交后读回索引与载荷 |

桌面入口位于`adapters/juce/BesselProcessor.hpp`：`requestEditorBank`、`requestEditorSavePreset`、`requestEditorLoadPreset`及`readEditorState`。请求返回true仅表示后台操作已接受；成功／失败、pending、token和绑定以快照读回为准。

Save As使用`captureEditorPresetSaveSnapshot()`获取句柄，再用`requestEditorSavePresetSnapshot()`提交；确认不重新捕获声音。普通`requestEditorSavePreset()`在调用时捕获。已准备时要求一次一致DAW帧且Gain已应用；OFF时更新配置副本中的occupied槽值。临时DSP历史和Scene效果不烘焙进普通预设。

单个processor编辑工作线程处理库／资产／预设I/O。UI不持有DSP对象；关闭编辑器不取消processor任务。生命周期先失效／join，再取处理器主锁；仍须由宿主先停止并join音频回调，随后prepare／release／销毁。

## 文件与失败语义

库包含`index.bessel-bank`、`blobs/<SHA-256>.preset`和`.bessel-bank.lock`。名称是索引元数据，最多256 UTF-8字节且无控制字符；不作为路径，也不改变rigId。载荷沿用4MiB上限，索引最多128KiB。素材仅保存引用及内容哈希，不自动复制／重定位模型和IR。

跨进程库锁序列化写入；不可变blob先发布，原子替换索引是提交点。目标token包含位置最后修改revision和内容哈希；同内容重存也改变revision，阻止ABA覆盖。写其他位置会重新合并最新索引。首片不清理孤立blob。

提交前失败保留旧索引。`bank.readback`明确表示索引可能已提交但读回失败：先刷新，不能假定没有保存并盲目重试。缺失已初始化索引、损坏索引或blob都作为错误，不能重置为空库。这里承诺正常进程并发及单文件原子替换，不承诺断电持久性，也不保护忽略锁直接篡改文件的外部程序。

## 检查入口

仓库CTest组为`core_preset_bank`、`desktop_editor_presets`、`desktop_preset_save_form`和既有`desktop_editor`。真实用户素材另由`BESSEL_TEST_USER_ASSETS=ON`明确启用。完整桌面矩阵使用`tools/validation/verify-desktop.py`，不要把旧资产选择器的结果当作预设库已通过。

原生窗口实测使用`BESSEL_DESKTOP_STAGE_DIR`里的严格验签临时包。FileProvider工作区的归档副本可能重新附加资源属性；复制时丢失可执行模式也会导致启动失败。既有`stage-desktop.py`保留模式并在临时目录签名，不安装插件。
