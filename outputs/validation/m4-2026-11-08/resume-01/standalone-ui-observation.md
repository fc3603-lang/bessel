# Actual Standalone UI observation

2026-11-08 Asia/Shanghai, Debug app via cua.getApp. Computer-use permissions initially pending; second invocation succeeded. No DAW and no Enable audio action.

Initial AX/screenshot: Audio off; Choose your settings and apply them. Audio stays off. Default Input/Output,48000Hz,128samples,Stereo routing. Apply settings enabled; Enable audio and Disable audio disabled.

Clicked actual Apply settings (AX9): Audio off; Settings ready. Enable audio when your devices are ready. Enable audio becomes enabled; no stream enabled.

Screenshot/AX revealed narrow UTF8 literal mojibake in arrow and multiplication suffix. Changed visible labels to ASCII to/x and device separator to |; rebuilt final UI needs inspection.

Cleanup: super+q sent to this app. Subsequent AX returned procNotFound, confirming exit. GUI observed independently of CLI headless test; no physical device operation exercised.

## Final staged GUI attempt

After fresh Debug build/signature checks, attempted cua.getApp on the actual signed native stage app. CUA returned: "The Mac is locked and automatic unlock could not unlock it. Ask the user to unlock the Mac manually before continuing." No UI was observed or clicked in this attempt. Requested manual unlock asynchronously; no reply received at this checkpoint. Do not infer ASCII-label visual pass from successful builds/headless checks. Prior startup/Apply-off observation remains historical evidence for that actual earlier binary.
