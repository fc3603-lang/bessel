# M7 已占用AMP／CAB交换

承接用户持续开发和原稿“拖到已占槽交换位置及链条角色”的要求。本片只做AMP↔CAB相邻串行交换，保持Input→Gain在前、可选声道转换／Output在后；不开放空槽编辑、任意端口、并联或通用历史。不启动设备／DAW、不安装／发布。

实现判断：先用纯值命令生成候选，再复用processor单后台任务准备／提交，最后接原生拖放及键盘可达的Swap按钮。直接调用同步loadPreset会清除库绑定并阻塞UI；只换圆点不会改变声音，均不采用。审计建议的额外Undo／Redo留给后续统一应用事务，不在本片追加。

- 音频顺序来自真实connections，只支持AMP→CAB或CAB→AMP两种严格规范链。交换保持amp／cab实例、类型、资产、控制及所有128 Host值的归属，固定Host001→g.gain不变。纯命令同时交换两个节点的layoutSlot；旧版两者均0的默认布局由桌面在交换前规范为当前可见的3／5位置。其他显式非规范布局不启用本片交换。
- 新增应用层`SerialAssetOrder`、`inspectSerialAssetOrder(RigDocument)`及`swapSerialAssets(RigPreset)`。前者检查含双资产节点的完整串行连接形状，后者按双ID端点置换生成值副本并交换布局；不读取素材或准备DSP。资源、模块版本和完整平台验证仍由既有预检执行。
- `serialGraph`／`inspectSerial`、prepare布局适配、素材更新、普通保存、HostState及原生库载入均须保留已存在双节点的顺序。替换已有NAM／IR保留顺序；删除后重新添加缺失节点使用既有默认AMP→CAB，不宣称保留已删除的相对顺序。原生库仅放宽到这两种排列，控制映射等限制保持。
- EditorState读回实际configured／applied顺序与可选`NativeEditToken`。token包含实例owner、生命周期epoch、编辑epoch、generation及requestId，代表来源图，不含Gain控制revision；拖动按下／开始时捕获，按钮点击即时捕获。后来的宿主Gain4必须保留。token失效、host恢复、生命周期变更或失败均不能覆盖最新声音。
- `requestEditorSwapAssets(token)`只表示接受后台任务。复用既有sameRigEdit；prepared在对应ticket真正applied后才显示新顺序，OFF预检后显示配置。保存库位置保持为已编辑音色。选择跟随实例ID；拖放预览不是已应用成功。
- 原生仅AMP拖CAB或反向，源必须来自同一编辑器；其他目标不接受。增加键盘可达Swap按钮，复用同一命令。保持网格直线不交叉；本片固定两个资产位置，不承诺任意布局。

验收：纯图双向／两次往返、ID／资产／控制保持、坏形状拒绝；OFF和prepared、晚到Gain、stale token／host恢复／生命周期、替换与布局协商不回顺序；bank与Host保存新实例恢复；两种顺序分别对原样NAM及直接Cab参考（阈值1e-5），不得盲用128静音前缀冒充live sameRigEdit。新实例prepare／保护离线恢复可按既有128契约对照。实际原生拖放与按钮另验，设备实时／无缝／完整图仍不放行。
