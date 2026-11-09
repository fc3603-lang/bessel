# Release 独立版实际界面复查

2026-11-09，通过 CUA 启动 `desktop-macos-release` 的已签名原生暂存 App；身份对应前轮 desktop-final-03 的 Release stage-report.json。

初始 AX 与截图：Audio off；48000 Hz／128 samples／Stereo to Stereo；Apply settings 可用，Enable／Disable 均禁用；Gain 1.00 x。截图确认 ASCII 声道文字和倍率正常，无此前乱码。

点击 Apply settings 后 AX 与截图：仍 Audio off，Settings ready，Enable 可用、Disable 禁用。展开 Channels 菜单，实际截图有 Mono to Mono／Mono to Stereo／Stereo to Stereo；选择 Mono to Mono 后 AX 显示该值，状态回到待 Apply，Enable 禁用。再次 Apply 后 AX：Mono to Mono，仍 Audio off／Settings ready，Enable 可用。

全程没有点击 Enable，没有打开声卡或播放。发送 super+q 后 AX 返回 procNotFound，确认本轮 App 已退出。该结果补齐前轮因锁屏未完成的最终文字与操作复查；不改变实际设备／Logic／Cubase 待验状态。工具截图保留在本次聊天的 CUA 输出中，本文件为与产物身份关联的观察记录，不冒称另有本地截图文件。
