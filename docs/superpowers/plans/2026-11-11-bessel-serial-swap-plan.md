# M7 AMP／CAB交换实施计划

> 沿已授权连续开发执行；Inspector五配置／AU／原生UI证据已归档，先保存本片baseline再改编译输入。

**Goal:** 交换已占用AMP／CAB时真正改变串行声音顺序，并能保存恢复。
**Architecture:** 纯图候选→单processor后台事务→原生拖放及Swap按钮；不改DSP或Host参数身份。
**Tech Stack:** C++20、现有RigService／codec／JUCE／CTest。
**Spec:** ../specs/2026-11-11-bessel-serial-swap-design.md

## 约束与审查重点

不打开设备／DAW、不安装／发布；既有NAM支持及资源预算不变。所有重建路径保留双节点顺序；stale图token拒绝、晚到Gain保留；prepared以applied回执显示成功；首块参考须匹配实际priming契约。

## Task 1：纯值图命令

所有权：`include/bessel/application/serial_asset_order.hpp`、`src/application/serial_asset_order.cpp`、`tests/unit/serial_asset_order_test.cpp`。root集成CTest组`serial_asset_order`。

接口：`enum class SerialAssetOrder { ampThenCab, cabThenAmp }; CodecResult<SerialAssetOrder> inspectSerialAssetOrder(const RigDocument &); CodecResult<RigPreset> swapSerialAssets(const RigPreset &);`。只接受含in/g/amp/cab/out及可选convert的完整单in/out音频串链，无多余／重复／sidechain边；保持其他文档值。平台／素材有效性由processor预检，不在此做I/O。

- [ ] 写实际值变换、双向／往返、布局与元数据、非法形状／端口的测试，stub运行RED后实现GREEN；默认核心构建可测，不要求NAM模型。

## Task 2：单线程事务、顺序与持久化

所有权：`adapters/juce/BesselProcessor.{hpp,cpp}`、新`tests/desktop/editor_routing_test.cpp`（含条件真实素材／独立参考）；root添加测试源／组。复用Task1接口。

接口：`NativeEditToken{uint64 owner,epoch,editEpoch,generation,requestId; ==default}`；EditorState新增`assetOrder`及`optional<NativeEditToken> swapToken`；`bool requestEditorSwapAssets(NativeEditToken expected)`。

- [ ] 先提供声明／拒绝stub和行为RED；实现order-aware重建73/95/148/752/1120/1273所有相关位置。单节点不用推断已删除顺序。
- [ ] 复用单worker与sameRigEdit，校验来源图版本、生命周期及回执；Host0／bank绑定保持。GREEN覆盖OFF、prepared、stale／host／release竞争、晚到Gain、bank／Host恢复、替换及mono／stereo适配。
- [ ] 真实素材两顺序分别跑独立NAM/Cab参考；新实例保存恢复对照首块，明确前缀；不得把live换图静音／历史混成同一参考。

## Task 3：原生占用拖放与按钮

所有权：root `BesselEditor.{hpp,cpp}`及新`tests/desktop/editor_routing_ui_test.cpp`，CMake；消费Task2固定接口。

- [ ] UI行为RED：有双节点才可交换，源token随按下／拖动捕获，其他编辑器／其他目标拒绝；请求未applied不能移动成功；选中ID跟随；Swap按钮复用同入口。
- [ ] 实现AMP↔CAB拖放、局部预览和键盘按钮，按实际顺序排布／状态，不更改Gain／其他节点；保持600×600可用。
- [ ] 独立审查、真实原生操作、相关完整桌面／sanitizer／默认／格式与独立音频检查，存源码／diff／命令／失败／未验项后收尾。
