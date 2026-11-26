# 2026-11-18 电平统一（Drive 输入档位、IR 电平归一）；空预设位打开空白预设

用户决定：两项电平措施都做。另外反馈：点预设库里的空位置时只能保存，不能在那里打开一个新的空白预设。

## 一、Drive 输入档位（Instrument／Line）

- 四种 Drive 都新增一个选择参数 `input`：Instrument（默认）和 Line。选项名只在 `effectParameterChoices` 中定义一次。
- **Line**：输入降低 `driveLineDb`（20 dB），输出再提高同样的量。
  - 放在 Amp 之后时，Drive 把线路电平信号当作吉他电平来处理，输出回到线路电平附近。
  - 之前实测，Amp 之后 Drive 的上限比 Amp 输出低约 17 dB。
- **Instrument**：与以前一致。缩放因子为 1，乘法是精确的；测试比对的是“默认”与“显式设为 Instrument”逐样本相等，没有与修改前的输出比对。
- 测试 `effects_drive_input_line_matches_instrument_at_guitar_level`：
  - 四种型号：默认与显式 Instrument 逐样本相等；
  - Line 下，输入提高 20 dB 后的输出 = Instrument 下原输入的输出 × 20 dB（按定义推出）；
  - 只接受 0 或 1：0.5 被记为无效事件。

## 二、Cab IR 电平归一

- IR 统一按单位能量播放：每个采样除以较响声道能量的平方根，所有声道用同一个增益，保持立体声平衡；全零的 IR 保持原样。
  - 白噪声经过后 RMS 不变；单个采样的 IR 原样通过。
  - 文件自身的响度不再决定工程电平：用户的 Mesa 4x12 IR 自带约 +15 dB，现在被拉回。
- 在准备素材时按 IR 文件自身的采样率计算一次（`normalizeCabImpulse`，`prepared_assets.cpp`），在重采样之前，不在音频线程。
  - 审查发现：起初是重采样之后才归一，同一 IR 在 96 kHz 会话里会响约 3 dB、192 kHz 响约 6 dB；已改正。
  - 能量按 48 kHz 折算（`cabReferenceRate`），因为采样值随采样周期缩放。所以同一响应无论录成 48 kHz 还是 96 kHz 的文件，电平都相同。
  - 能量不超过 `cabSilentEnergy`（1e‑12）的 IR 视为无声，保持原样，不会被放大，也不会出现 NaN。
- **声音变化**：所有带 Cab 的现有工程和预设，电平都会变化。用户这个 IR 约低 15 dB，可用 OUT 电平补回。这是用户批准的改动，算法版本号未提升，与之前 Drive 标定的问题相同，尚待用户回答。
- **测试**（参考值都按“单位能量”的定义推出）：
  - 新测试 `cab_ir_is_played_at_unit_energy`：
    - 0.5、1、4 的单采样 IR 都原样通过；
    - 响度加倍的同形 IR 输出相同；
    - 立体声左右能量 1 和 0.25 时，比例保持；
    - 极弱的 IR 保持原样，值有限；
    - 同一 IR 在 44.1、48、96、192 kHz 下，200 Hz 的输出电平相同（差在 0.05 dB 以内）；
    - 同一响应录成 96 kHz 文件，在 48 kHz 会话里电平也相同。
  - `cab_test` 的直接卷积参考仍用原始 IR，因为 `makeCabModule` 不做归一。独立参考渲染器 `direct_cab_reference.cpp` 按同一规则归一，与素材路径一致。
  - 编辑器各测试使用的测试 IR，由单个 0.5 采样改为三个采样 {0.5, √0.375, −√0.375}。它的能量恰为 1，所以按原样播放；首个采样和稳态电平都是一半，原有的期望值不变。
  - 96 kHz 转换测试改为：同一形状在 96 kHz 和 48 kHz 下，稳态输出相同。

## 三、空预设位打开空白预设

- 在预设菜单点空位置，会弹出两项：
  - “New blank preset at NNN”；
  - “Save the current sound to NNN...”。
- 新的处理器请求 `requestEditorBlankRig`：像调用预设一样，把整个 rig 换成空的。
  - 没有模块、没有 Scene；输入电平（宿主参数 001）保持原值；
  - 清空撤销历史；只在空白 rig 被接受后才解除原来的库位置绑定。
- 编辑器记住这个空位置和所属的库：按钮显示 “NNN / New preset (unsaved)”，按 Save 时打开“另存为”，并预先选中该位置。
  - 换了库就忘掉这个位置。
  - 菜单选择到达时会重新确认库没有变、位置仍是空的。
- 测试 `editor_blank_preset_replaces_the_rig`：
  - 准备和未准备两种情况；
  - 原有模块、Scene 被替换，输入电平保持；
  - 不绑定位置，没有可撤销的步骤。

## 已知未处理

- 宿主停住、空白 rig 尚未生效时，如果宿主先调用 release 或 prepare，旧 rig 会回来，但原来的库位置已经解除绑定，按钮仍显示 “New preset (unsaved)”。音色和电平是一致的（输入电平没有被改），影响只是标签。

## 未验证

- Logic 中实际操作：空位置的菜单、空白预设、Save 预选位置（弹出菜单只有代码审查）。
- 实际听感：Line 档位下 Drive 放在 Amp 之后；归一后 IR 的电平。

## 矩阵结果

core-debug／asan／tsan 各 31/31；desktop-amp-debug／asan／tsan 各 46/46；desktop-macos-debug 42/42；desktop-amp-release 43/43。经 `checker` 子代理审查；确认的问题（IR 电平随会话采样率变化、极弱 IR 产生 NaN、Drive 测试未断言拒绝、空白预设失败时仍解除绑定、换库后仍记着空位）均已修正。
