# M7 正式面板的 NAM／Cab 入口

2026-11-10，Asia/Shanghai。承接用户继续既有开发计划，沿原草稿的品牌栏、四行网格、底部参数区，接入真实模型／IR 选择与移除。完整M7、实际设备与DAW验收未放行。

## 行为

- Input→Gain→可选NAM→可选Cab→Output；保持Gain Host Slot001。显示实际文件名、完整路径提示及规范链模块；不提供固定模型不支持的Tone Stack。
- 原生异步文件选择器，processor所有的单任务后台准备。界面快照在准备锁忙时返回禁用控制的缓存状态，不等待模型编译；编辑器关闭后任务生命周期仍由processor管理。
- 关闭音频时在48k离线预检并保存待使用配置，明确显示audio off／等待音频；不会开启声卡。已准备的宿主按当前规格验证，成功后等待真实块边界生效。失败保留原音色和路径。
- 非规范图或其他Host Slot映射只读。仅本面板仍拥有的规范链随新协商的mono／stereo布局适配；外部显式预设／DAW图不自动改写。外部状态或生命周期操作使旧任务失效并等待其退出。
- NAM关闭的构建禁用模型选择，标准库Cab仍可使用。素材不嵌入插件或上传。

## 证据与当前验证

`outputs/validation/m7-assets-2026-11-10/` 保存命令、输入与源码快照。`.superpowers/m7-asset-picker/` 保存baseline原文、RED/GREEN和审查。

组件RED：旧编辑器缺少selectCab按钮；CTest按预期退出8。Processor RED覆盖未实现请求入口；另以回退适配及请求路径更新分别证明mono布局失败、旧pending路径问题，再验证修复。

最终专项Debug四项CTest通过：desktop_editor、desktop_editor_assets、desktop_processor、desktop_standalone_bridge。资产组9个用例包括关闭音频配置、保存恢复、Gain迁移、坏文件／错误采样率保留原声、特殊文件拒绝、外部新请求与关闭竞争、规范链mono适配、pending路径。

真实用户NAM／IR通过新选择入口处理双声道2049帧，Host Slot Gain=2；独立参考为原样NAM进程＋直接double Cab卷积。参考显式加入适配器原有128帧静音pre-roll，最大误差0，阈值1e−5；一侧激励、另一侧零输入。WAV I/O共享既有工具，不将其称为独立格式解析验收。

候选Release真实窗口：原生选择Deluxe Reverb.nam与Mesa IR，设置Gain2、移除IR、加载无效NAM、重新加载IR；旧模型／Gain在失败时保留，错误随后清除。截图及AX状态在本轮CUA记录，摘要和候选包hash在`ui-candidate/ui-observation.json`。全程No audio callback／audio off，未点击Enable audio。候选包早于最终外部pending路径提示修复；最终冻结构建另行验证。

候选预览复制到FileProvider目录后附带Finder资源属性，严格签名验证失败；只清理本轮创建的副本属性后，当次严格验证exit0。后续预设库实测又发现：工作区预览复制过程会丢失可执行模式，且FileProvider可能重新附加资源属性。因此该目录副本不能作为可靠启动入口；实际启动使用既有`stage-desktop.py`在系统临时目录生成并严格验签的包，位置从对应构建的`BESSEL_DESKTOP_STAGE_DIR`或`stage-report.json`读取。原始源码／素材与已安装AU不受影响。

独立静态审查及追加检查发现损坏NAM的UTF-8转换会触发JUCE调试断言；单字节0x80真实RED后，转换前验证并作为普通错误拒绝。旧Cab、Gain2、路径、generation及随后音频不变。第一次回归因测试目标没有NAM宏而被编译排除，未计通过；显式ON/OFF定义及缺定义#error已加入，随后真实10例RED→GREEN。记录见`utf8-fix-report.md`。

最终冻结结果（含UTF-8修复）：

| 配置 | 实际结果 |
|---|---|
| NAM Debug／Release／ASan＋UBSan／TSan，显式真实素材 | 各34/34 CTest；资产组10例；无跳过；sourceDrift=[] |
| 默认NAM关闭 Release | 31/31 CTest；Cab及通用资产入口回归 |
| 原生AU四配置进程内离线检查 | 全部exit0，组件hash前后不变 |

`verified-matrix/`为最终矩阵；较早`final-matrix/`不含UTF-8修复。命令日志hash读回一致；完整LastTest及AU日志未发现sanitizer、runtime error或JUCE断言，副本与汇总在`delivery/`。ASan和TSan是离线检查，不是设备实时性能证明。`preview/BESSEL Development.app`保留为该轮归档副本，当次验签通过；启动入口以临时暂存包为准，默认音频关闭。

## 可运行入口

```sh
python3 tools/validation/verify-desktop.py --output outputs/validation/NEW-RUN --presets desktop-amp-debug desktop-amp-release desktop-amp-asan desktop-amp-tsan --user-assets
```

依赖须按锁定清单预先stage；构建不下载、不安装。关闭素材验收的通用构建不能代替真实素材结果。

## 后续

预设文件／120位置索引、Save／Save As、完整图编辑、Tuner／MIDI／Tap仍待接入。新链尚未在真实DAW恢复或声卡实时演奏；合成／离线参考不代替实琴听音或实时性能结论。
