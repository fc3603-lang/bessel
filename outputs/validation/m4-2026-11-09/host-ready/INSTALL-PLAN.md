# Logic 前置验证：具体待执行动作

已验证产物：Release BESSEL Development 0.1.0 AUv2，实际源路径和二进制 SHA256 见本目录 manifest.json。暂存包经严格本地签名验证，离线音频／恢复四配置通过。

准备首次复制到 `/Users/fc/Library/Audio/Plug-Ins/Components/BESSEL Development.component`，只在目标不存在时执行；本轮只读检查确认该路径不存在。复制后再次严格检查签名、架构、bundle 标识及文件哈希，再执行 `/usr/bin/auval -v aufx Bssl Hnkl`，保存完整命令、输出及退出码。

该步骤需要具体授权：既有 M4 计划明确要求 Logic AU 的安装／验证另行授权。不会在这一步启动 Logic、声卡或扬声器，也不覆盖已有插件。失败时保留日志，不通过清除安全属性绕过校验。只在确定归属且与安装清单完全匹配时撤销本轮新增包，其他已安装内容不动。

Logic 工程步骤随后在空工程、明确关闭监听的环境中另行核对。输入为本目录独立生成的 48／96 kHz 双声道常量和错位脉冲；首槽 unity=0.53125、half=0.515625。参考为对应 unity-reference／half-reference 文件，稳定输出逐样本误差不超过 1e-6。须关闭归一化、额外效果和自动淡入淡出；宿主补偿与导出裁切另行记录，不能凭音量表判断通过。
