# M7 首个正式编辑器切片

2026-11-10，Asia/Shanghai。用户在复核产品方向后要求继续按计划开发。本次范围为原 M7 第一项：原草稿布局、真实 Input→Utility Gain→Output、真实峰值／RMS 和编辑器生命周期。**完整 M4／M7 未放行，真实 Amp／Cab 尚未实现。**

## 实现

- `adapters/juce/BesselEditor.hpp/.cpp`：AU／VST3 和独立版共用 JUCE 编辑器；米白色品牌栏、四行槽位、底部参数区沿用原型。仅展示支持的实际串行图，其他格位不代表物理总线。
- Gain 使用既有 `bessel.host.000`，真实线性范围 −16…16 x，支持拖动、键盘和数字输入，宿主手势配对；UI 刷新不反向改写宿主。请求值与已应用快照分开，未准备时显示等待音频。未知图或无效映射禁用编辑。
- `BesselProcessor` 的电平发布在真实非空 processBlock 内，输入在覆盖前测量、输出在实际静音门控后测量；只计主总线，辅助输入不污染主输入电平。RMS 对主总线声道和样本统一平均，非有限样本按零计。快照使用有界 SC 原子读回；生命周期 epoch 单调，prepare/release 不制造音频帧。超过 300ms 没有新回调，UI 清除过期显示。
- 独立版 Global Setup 在同窗底部覆盖展开原设备设置，保持默认关闭；本次不点击 Enable audio，不改已安装 AU 或现有 Logic 工程。

## 验证账本

修改前 Debug 基线 26/26。`processor-red.log` 在实际执行中失败于缺少受支持编辑状态；`editor-red.log` 在成功编译后失败于 `p.hasEditor()`，均保留在 `.superpowers/m7-first-panel/`。

最终矩阵 `first-panel-final/verification.json`：Debug、Release、ASan＋UBSan、TSan 各 **27/27 CTest**，全部退出 0，sourceDrift=[]。每配置包含 26 个 processor 案例和 5 个 editor 案例；全组测试记录没有 JUCE assertion、ASan／UBSan／TSan 诊断。原生进程内 AU 四配置各退出 0，恢复与实际样本比较通过，见 `native-au-final/verification.json`。这些是隔离格式和组件验证，不替代 Logic／Cubase 实际编辑器加载与物理设备验收。

独立审查发现并关闭两项缺陷，完整记录在 `.superpowers/m7-first-panel/review.md`：

1. 已接受新 Rig、旧快照仍可读时，Gain 可能误写新映射。`pending-mapping-red.log` 证明失败；修复要求先采样 active ticket，再读 DAW frame，ticket、generation 与最新请求一致且恢复 gate 清除，才允许编辑。直接 UI 回归证明此期间控件禁用、尝试修改不改变恢复的 Host Slot。
2. 重开面板不能将历史电平重新当作新回调。`stale-reopen-red.log` 证明失败；新 editor 先记录已有 epoch，只有后续观察到新的块才显示电平；停止 300ms 清除与新块恢复均有回归。

集成最初两次矩阵在旧 M4 身份测试的“没有编辑器”断言处失败；已移除这对过时断言，正式编辑器在单独初始化 GUI 的行为测试中验证。中间矩阵 03／04 为应用审查修复主动中断，均未作为通过。所有失败和中断资料保留，最终矩阵使用新目录、冻结后的源码。

Release 独立版实际窗口操作：Gain 从 1 改为 2，AX 读回请求 2；展开 Global Setup，Apply settings 后仍是 Audio off／Settings ready，仅 Enable 按钮变可用；未点击 Enable。收起设置后 Gain 归 1，保留面板供用户查看。实际截图复查修正了早期 UTF8 标点乱码和数值框低对比度；最终文字清晰。窗口检查不替代音频输出：实际 0.25→0.5、反相 −2、宿主刷新、保存恢复及关闭重开的音频证据来自上述真实处理器／编辑器测试。

最终构建、CTest、源码身份清单及签名暂存回执保存到 `outputs/validation/m7-2026-11-10/`。修改前副本与统一 diff 在 `.superpowers/m7-first-panel/`；此源目录无 Git 元数据，不借用旧备份提交作为本轮身份。

可见预览为同目录 `preview/BESSEL Development.app`，从最终签名 Release 暂存复制后逐文件 SHA256 读回一致；`preview/preview-identity.json` 保存身份。用户 AU 安装目录未更改；本轮成果尚未同步远端。

## 未验证／后续

M4 的 48 kHz 连续导出首块静音、实际非零延迟补偿、Cubase 和物理实时均保留。新编辑器未因此自动安装到系统 AU，当前 Logic 仍可能显示此前版本。图添加／连线／对调／撤销、120 Preset 位置、真实 Tuner／MIDI／Tap 和真实 Amp／Cab 仍属后续计划；禁用控件不算功能交付。
