# BESSEL 可点击原型

入口：[BESSEL Playground](bessel-playground.html)。自包含 HTML，无需依赖安装，不访问声卡、麦克风或外部 MIDI。

## 已具备的交互

- 顶部右侧 Tap／BPM、Chromatic Tuner、MIDI Control Map、Global Setup。
- 下一行 Preset／Save／Save As、Input／Output Gain 及模拟动态电平。Preset 三页各 40 个位置，共 120。
- 四行圆形槽位，各行左右分别 Interface IN／OUT 1–4。右键／空槽菜单添加，已有线路上新建模块会自动串入。
- 拖到已有模块直接对调位置及链条位置，其他模块不顺延。多端口能力不兼容或未找到无交叉路径时整体拒绝。
- 独立线路禁止交叉或重叠，合法分流／合流只在端口发生；允许平行。
- 紧凑链条下方是全宽参数区，支持旋钮上下拖动、方向键及数值输入。

## 实际验证

迁入本仓库前的浏览器实测已覆盖：三页各 40、041 另存／Save 后刷新恢复名称、9 节点、96 BPM、输入 0.5 dB、参数 Gain 51；120 空位置与 041 来回载入；Tuner 模拟 E2；Control Map CC21 保存刷新恢复；增益旋钮实际拖动；Cab／Amp 对调及撤销。最终示例 11 条 SVG 路径直角、0 交叉。示意截图见 [主界面](images/bessel-main.png)。

迁入后重新运行：

```sh
node docs/prototypes/verify-routing.cjs
node docs/prototypes/verify-tempo.cjs
```

第一项读取当前 HTML 中的实际路由／交换函数，验证八端点、四路平行、强制交叉拒绝、占用格避让、直接对调、身份保留及连续修改；第二项使用固定时钟验证实际 Tap 处理器。

## 边界

当前是无音频设计试验，不决定正式 UI 技术栈。全部效果参数统一为 0–100 示意范围；音高、电平为明确标记的模拟。真实算法、资源选择、宿主、声卡／MIDI 绑定、触屏和参数历史事务仍待实现，不放行音频验收矩阵。有限走线搜索可能保守拒绝某些可行布局。

原型 Preset 的参数归属与 JSON 格式不构成正式 RigDocument 契约。原型交互与采样率／实时音频验证分开记录。
