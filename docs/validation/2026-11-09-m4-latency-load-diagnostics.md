# M4 延迟预设加载诊断

2026-11-09，Asia/Shanghai，host-breadth-07。接续 [实际侧链结果](2026-11-09-m4-logic-aux-results.md)。本批没有修改生产代码、依赖、已安装 AU 或延迟变更策略；Logic 非零延迟补偿仍待验。

## 文件读回与限制

host06 的诊断文件 `Logic-latency-load-applied.aupreset` 在该批 23:23 的核验时不存在，随后出现。保留原有不存在回执和检查点，不回写历史。发现文件后取消重复保存，使用 macOS plutil 提取 `jucePluginState`，由链接当前生产 HostState／核心解码库的独立工具读回。

| 文件 | 实际内层状态 |
| --- | --- |
| latency 候选 | Rig `bessel.validation.host-breadth-05.latency`，slot0=.53125，含 128 帧 utility.latency |
| 原 Half Exact | DAW `bessel.desktop.default`，slot0=.515625，无延迟节点 |
| 后来出现的 Logic 导出 | DAW `bessel.desktop.default`，slot0=.53125，无延迟节点 |

候选和实际导出的字节身份不同。一次探索脚本预期实际 slot0=.515625，断言失败；此预期已否定，不将实际值改成期望值。文件出现时间和窗口操作曾不确定，单凭这个文件不能确认来自哪个加载阶段，更不能证明 128 帧 Rig 已应用。结构、SHA256、mtime 和解码命令见 `host-breadth-07/latency-state-readback.json`／`commands.jsonl`。

## 独立 AU 音频对照

`reject-latency.cpp` 使用当前已签名临时 AU、本进程注册、96 kHz／128-frame／双声道／内存离线输入 .25，不打开任何设备。原预设半增益 .515625，候选为不同 Rig／不同增益 unity／128 帧算法延迟。检查全部输出样本、状态 Rig／Host Values 和 latency 属性。两个有限场景实际通过：

| 场景 | 状态及实际音频 |
| --- | --- |
| 半增益已经渲染，再尝试加载 latency 候选 | 加载前／立即读回／再渲染后均为原 default Rig、.515625、latency=0；六块全部 .125，最大误差 0 |
| 半增益已请求但尚未渲染首块，再尝试加载候选 | 首块前保存为当前已应用 default Rig、unity .53125；处理三块后为 .515625，全部输出 .125，最大误差 0；不同延迟仍未应用 |

第二项重现了“首块前读回 unity，但后续正确应用 half”的情况。保存已应用状态、而非未执行请求，符合现有约定；这为 Logic 文件差异提供了可行解释，尚未证明该次 Logic 文件的具体来源和时序。没有复现“拒绝延迟候选会改变原声音”的插件缺陷，因此没有添加猜测修复或放宽运行期延迟限制。

沙箱内首次运行因本进程注册被拒绝而退出1，保留失败。按已有离线验证授权在沙箱外运行后退出0；不是跳过注册或把失败当通过。所有进程有20秒超时和清理回执。原生正向 pre-initialize latency128 的已有通过证据仍在 host05；本轮不是 Logic 补偿验收。

## Logic 现场

清理八个经截图确认内容为空的重复“音频1”插件视图后，重新从当前工程槽位打开，实际控件仍显示 latency 预设名／原 half 近似值。只关闭了这些视图，没有移除插件实例。

随后尝试重新载入 Half Exact，以先离线导出稳定基线，再载入候选做受控比较。当前停在“前往文件夹”弹层：输入／setValue／粘贴及 Esc 后读回没有预期变化；没有确认新预设已载入，也没有执行新 bounce。已停止重复输入，要求本人取消此弹层和后方“打开”窗口，回到自有 `BESSEL-Logic-Latency-96k.logicx`。保持停止播放、录音与监听关闭。

下一步先完成这组受控 Logic 基线／拒绝后音频比较，再确定宿主是否存在公开的重新准备加载路径。只有真正读回已应用 latency128，才建立同源双轨脉冲和独立参考、检查实际补偿。不得使用零延迟 Rig、预设标题或原生 latency 属性替代补偿证明。

## 适用性

`host-breadth-07/verify-readback.py` 复核生产编译输入与 host05 全矩阵身份、当前安装与实际探测暂存 AU 的全文件身份，以及诊断日志和原参考。四配置各26/26为依赖未变的历史结果，本批没有重新运行整套矩阵。48 kHz 连续导出、Cubase、物理实时与 M4 整体仍未放行。GitHub 基线33392ca早于 host06／07，新同步以另行远端回执为准。
