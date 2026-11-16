# 2026-11-12 过载类单块模型（第一批）

## 来由

本人首次试用后的要求：音色可调性不多，希望在每类效果下增加具体的模拟单块。本轮先做 Drive 类，新增三个模块类型，与原有的通用 `drive.overdrive` 并列出现在添加菜单和 Replace 菜单的 Drive 分类下。

## 性质（必须如实说明）

这三个是**按电路家族的公开拓扑写的行为模型**：滤波器放在哪里、什么元件削波、增益怎么随旋钮变。不是元件级电路仿真，没有与任何实物踏板对比，名称也不指向具体产品。没有任何人听过它们；默认值是工程提案。

| 类型 | 界面名称 | 电路家族 | 模型 |
| --- | --- | --- | --- |
| `drive.mid_boost` | Mid Boost Overdrive | 运放反馈环内二极管软削波的过载 | 只有通过 720 Hz 高通（4.7 k／47 nF）的部分被放大并软削波（tanh），再与干净信号相加；增益 1＋(51 k＋drive×500 k)／4.7 k，被 51 pF 滚降；Tone 为 720 Hz–3.2 kHz 低通 |
| `drive.hard_clip` | Hard Clip Distortion | 高增益运放级后接对地二极管的硬削波失真 | 60 Hz 低切，1.5 kHz 以上再提升 20 dB，增益 0–60 dB，硬削波 v／(1＋v⁴)^¼；Filter 为反向低通 1／(2π(1.5 k＋filter×100 k)·3.3 nF)，32 kHz→475 Hz |
| `drive.fuzz` | Fuzz | 双晶体管法兹 | 30 Hz 低切，增益 20–60 dB，静态工作点 −0.2、上限 1、下限 −0.35 的非对称削波，20 Hz 隔直；Tone 为 1–10 kHz 低通 |

参数只在 `effectParameters()` 定义；三者共用一个模板类 `DriveModel`（`src/modules/effects/effects.cpp`），继承共用旁路基类。`mid_boost` 在 4 倍采样率下削波，另外两个在 8 倍。

## 测试（参考值由上表电路取值手算，不是复算实现）

- `effects_mid_boost_lifts_mids_over_clean_lows_and_clips_evenly`（44.1／48／96 kHz）：drive 5 时小信号 60 Hz 增益 14.8 dB、1 kHz 增益 34.0 dB（各 ±0.5）；大信号峰值有界、三次谐波明显、偶次谐波低于 −60 dB、无直流；Tone 两端在 5 kHz 相差 −11.5 dB；越界参数被拒。
- `effects_hard_clip_gain_emphasis_filter_and_square_like_clipping`：distortion 0 时 300 Hz 增益 6.5 dB；旋钮中点比 0 多 30 dB；6 kHz 比 300 Hz 高 13.1 dB；Filter 两端在 4 kHz 相差 −18.5 dB；大信号有界、三次与五次谐波接近方波比例、无偶次谐波；混叠见下。
- `effects_fuzz_clips_one_side_first_without_offset_or_noise_of_its_own`（三个采样率）：起始削波电平下二次谐波超过基波的 20 %；远低于限幅时增益 17.3 dB 且二次谐波低于 2 %；满驱动有界；直流被隔掉；静音输入输出静音；Tone 两端在 8 kHz 相差约 −16 dB；混叠低于 −45 dB。
- 目录一致性与无分配测试（遍历 `effectTypes()`）自动覆盖新类型。

矩阵结果见交付说明。

## 测试中发现并修正的问题

- 硬削波在 4 倍过采样下，5 kHz 满驱动时折回 3 kHz 的分量只比基波低 31 dB。改为 8 倍后为 −41 dB（落在 3 kHz 的第一个谐波变成第 153 次）。这仍不算“听不见”；更彻底的做法是抗混叠削波（ADAA），本轮没做。
- 法兹最初把静态工作点放在 ＋0.25，结果上下两半压缩量接近，二次谐波只有 3 %，并不符合“一侧先削”的设计意图。改为 −0.2（靠近下限）。

## 已知限制与未验证

- 没有听音，没有与实物对比，没有在 Logic 中加载过。
- 8 倍过采样的两个模块 CPU 开销约为 `drive.overdrive` 的两倍，没有实测。
- 过采样滤波器是 IIR，高频段有相位偏移。
- `mid_boost` 的 Tone 只是一个可变低通，没有实物那种有源音色电路的提升段。
- 硬削波模型没有模拟运放的增益带宽限制与压摆率。
- 法兹没有模拟输入阻抗与吉他音量旋钮的相互作用，也没有温度／偏置旋钮。
- 其他分类（调制、延迟、混响、压缩）的具体型号尚未开始。

## 2026-11-17 重新标定

输出电平改为按参考电平自动补偿、Level 默认改为 0 dB，Overdrive 加了 20 dB 固定输入增益，测试参考值随之改写。详见 `docs/validation/2026-11-17-model-menu-and-drive-calibration-results.md`。本文上面的小信号增益数字是补偿之前的削波级前增益，仍是三个型号内部的电路取值。
