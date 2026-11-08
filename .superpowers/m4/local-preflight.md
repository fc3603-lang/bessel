# M4 local prerequisite inspection

Observed 2026-11-08, Asia/Shanghai. This is a bounded, read-only prerequisite inspection plus this report and evidence files. It does not start implementation or establish any M4 milestone completion. No DAW, device, playback, plugin scan, install, download, network access, or Git mutation was performed. No source or build inputs were changed.

## Scope and evidence

Read project `AGENTS.md`, the BESSEL development skill, the M4 roadmap section, `third_party/manifest.json`, and current CMake files. Their read-time hashes are in `outputs/validation/m4-local-preflight/read-input-hashes.json`; source may subsequently change in the parent task. Per-command argv/output/exit codes are in `commands.jsonl` in that evidence directory. Location observations and bounded application inventory are in `locations.json` and `bounded-app-matches.json`.

`git status --short --branch` returned 128, not a Git repository. No commit or working-tree diff can be attached. This report owns only `.superpowers/m4/local-preflight.md` and `outputs/validation/m4-local-preflight/`.

## Observed tools

| Probe | Result | Exit |
| --- | --- | --- |
| `uname -m` | arm64 | 0 |
| `sw_vers` | macOS 26.2, build 25C56 | 0 |
| `xcode-select -p` | `/Applications/Xcode.app/Contents/Developer` | 0 |
| Xcode `CFBundleShortVersionString` via `plutil` | 26.2 | 0 |
| `xcrun clang++ --version` | Apple Clang 17.0.0, clang-1700.6.3.2; target arm64-apple-darwin25.2.0 | 0 |
| `xcrun --sdk macosx --show-sdk-version` | 26.2 | 0 |
| `cmake --version` | 4.3.3 | 0 |
| `make --version` | GNU Make 3.81 | 0 |
| `command -v auval` | `/usr/bin/auval` | 0 |
| `command -v ninja` | no result | 1 |
| `python3 --version` | Python 3.14.6; resolved executable `/opt/homebrew/bin/python3` | 0 |

Compiler: `/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang++`.

SDK: `/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX26.2.sdk`. AudioUnit, AudioToolbox AudioUnit/AudioUnitProperties, and CoreAudio public header locations exist. Existence is not a plugin build result. Initial SDK queries emitted filesystem-event/cache warnings but returned the SDK path/version; repeat queries recorded in `commands.jsonl` returned 0 without warnings.

Incidental environment issue: `python3 -c 'import plistlib'` returns 1 because `pyexpat` cannot find `_XML_SetAllocTrackerActivationThreshold` in `/usr/lib/libexpat.1.dylib`. The traceback is recorded; no repair was attempted. `plutil` read the app plists successfully. This does not establish failure of existing project Python tests, which were not run here.

## Dependencies and build entrypoints

`third_party/manifest.json` currently lists no dependencies and explicitly states no JUCE or format SDK is bundled. `third_party/` contains only that manifest; `cmake/` is empty; `adapters/` is absent. A filename search for JUCE/VST3 outside build/output folders returned no match (rg exit 1).

No JUCE was found at `/Applications/JUCE`, `/Applications/JUCE.app`, Homebrew Cellar/share/lib-cmake JUCE paths under `/opt/homebrew` or `/usr/local`. No external SDK directory was found at `/Library/Developer/SDKs`, `/Library/Audio/Plug-Ins/SDKs`, `/opt/Steinberg`, `/usr/local/include/pluginterfaces`, `~/SDKs`, or `~/Developer/SDKs`. These are bounded checks, not a claim of absence everywhere on the computer. JUCE/VST3 dependency version, source hash, licensing and distribution conditions remain unestablished and must be inspected when an actual source is selected.

Current CMake builds C++20 `bessel_core`, `bessel_render`, `bessel_state_probe`, and core tests. Presets are core-debug/release/asan/tsan. No JUCE find/add, desktop-macos preset, AU, VST3, or Standalone target exists. Existing core build inputs were not configured, built, or modified during this inspection.

## Installed host observations

Bounded inventory inspected `.app` names at `/Applications` and `~/Applications`, plus one subdirectory level. Only `/Applications/Logic Pro.app` matched Logic/Cubase. Its `Contents/Info.plist` reports bundle ID `com.apple.logic10`, version **11.2**, build **6306** (each `plutil` command exit 0). No Cubase app matched those roots/depths. Host runtime availability, license status, architecture, successful launch and plugin support have not been tested or inferred.

## What can proceed and remaining gaps

The observed C++20/macOS toolchain and Apple audio SDK headers are present. After the parent establishes stage scope, local implementation of the host-independent adapter contract/tests can proceed without a running DAW or physical device. Actual JUCE format targets require selecting and obtaining a pinned dependency source, verifying its license/hash and inspecting that release's format SDK arrangement; no such source is locally identified by this bounded check.

Isolated AU/VST3/Standalone builds and format validation have not happened. Logic scanning/insertion, editorless state restore, automation, bounce/reopen and latency alignment remain unverified. Cubase VST3 host validation additionally lacks an identified installed host. Standalone default-device-off behavior and offline same-core output require implementation and tests; actual device checks require the specific authorization described by project rules. `auval` existence proves only the tool is present.

M4 roadmap distinguishes isolated builds from host installation/scanning and actual host/device checks. Final M4 release requires separate AU, VST3 and Standalone artifact/operation evidence; these observations provide none of those completion claims.
