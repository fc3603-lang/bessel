# M7 点击模块与参数详情

沿原稿的四行网格与底部参数区，Gain／NAM／Cab现在是真实可聚焦的圆形按钮。点击模块切换对应详情；缺少模块时保留Choose NAM／Choose IR入口；移除所选模块回到Gain。不改DSP、Host Slot、预设格式或信号顺序，完整图编辑与撤销重做仍待后续。

## 行为与证据

- 选择只改变编辑器本地状态。实际组件事件测试确认不发宿主参数通知、不改变generation或离线样本；Gain2与真实0.5倍IR分别得到预期输出，移除后恢复Gain2输出。
- NAM／Cab显示各自文件名及完整路径提示，固定NAM不虚构Tone Stack。真实用户素材回归检查两类路径不会串位；移除NAM保留Cab。unsupported／pending／busy时不能选错目标，所选模块消失时安全回退；关闭重开编辑器默认Gain，处理器声音保持。
- Tab、Return及未加修饰键的Space采用局部按钮处理，不注册全局Space快捷键；Shift／Ctrl／Cmd修饰键及禁用按钮不触发新增处理。真实DAW按键路由尚未验收。
- 三个模块使用圆形命中区域，具有名称、焦点及选中轮廓。600×600窗口下详情、文件操作及添加入口保持可达；现有未开放的Tap／Tuner／MIDI仍禁用。

`.superpowers/m7-module-inspector/`保留精确baseline、RED／GREEN及独立审查。测试草稿最初直接调用受保护的Button事件方法导致编译失败；改用公开Component虚接口后，真正RED为原8例通过、新5例缺按钮失败。随后13例GREEN。独立审查及真实窗口又发现锁定JUCE只处理Return，聚焦Space未选择；新增消费键回归真实RED，再补局部处理，14例GREEN并通过原生Space复测。额外断言限制修饰键和全局注册。

2026-11-11真实Release窗口：原生选择获授权Deluxe Reverb NAM和Mesa Cab IR、Gain2；鼠标选AMP显示模型详情；修复后从GAIN用Tab／Space选AMP，从AMP用Tab／Return选CAB；600×600下Cab文件与操作可读；移除Cab和Amp分别回到Gain2，添加入口仍可见。全程No audio callback／audio off。

最后恢复展示素材时，系统Go To弹层不接受CUA的重复输入／按键；未确定产品原因，不将其记为应用死锁或全面文件选择器验收。此可选步骤已结束，通过原生应用菜单退出，库存读回进程已关闭。此前必需的素材选择、键盘、移除及最小布局均有实际观察。AX／截图在CUA记录，摘要和包／源码哈希在`ui-final/observation.json`。

## 最终验证

证据根目录`outputs/validation/m7-inspector-2026-11-11/`，最终源码为当前仅三个编译输入的修改，Git元数据仍缺失；`delivery/`保存精确preimage差异、变动源码哈希、日志副本和验证汇总。

| 检查 | 结果 |
|---|---|
| NAM Debug／Release／ASan＋UBSan／TSan，显式真实素材 | 各37/37 CTest；编辑器14例 |
| 默认NAM关闭Release | 34/34 CTest；编辑器13例 |
| 原生AU四配置进程内离线加载／状态恢复 | 全部exit0，组件哈希前后不变 |
| 源码／日志身份 | 全矩阵sourceDrift=[]，命令日志hash一致；完整日志无sanitizer／runtime error／JUCE断言 |
| 原生窗口身份 | 实测可执行文件与最终Release stage完全同hash |
| 已安装AU | 与既有安装回执逐文件一致，没有更新安装 |

真实NAM／Cab的既有独立音频参考、预设库恢复、processor／bridge及格式检查随本轮完整矩阵重跑，不能用旧37/37代替本轮。ASan／TSan属于离线检查，不代表设备deadline或实琴听音。

当前开发包为`/private/tmp/bessel-inspector-release-20261111/BESSEL Development.app`，严格验签stage，默认设备关闭；临时包可能由系统清理，按既有构建入口可重建。本轮未打开声卡、扬声器、DAW或传输，没有安装、发布或上传素材。
