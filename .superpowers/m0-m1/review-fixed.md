# Scoped fix review — 2026-11-06

**Verdict: both P2 findings from `review-report.md` are resolved. No remaining important finding in the scoped fixes or their changed call paths. Spec compliance and code quality are acceptable for the authorized M0/M1 offline scope.**

Reviewed `.superpowers/m0-m1/fix-review.diff`, current `tools/render/{main.cpp,rig_io.cpp,text.hpp}`, the three new black-box cases, and the red/green evidence and limitations in `tools-report.md`. The four test aggregate-initialization changes are behavior-preserving warning cleanup. Core DSP implementation was not changed by these fixes; this review does not expand into M2 or repeat the complete configuration suite.

## Finding closure

1. **Ordinary publication failure preserves original output bytes.** Both old byte snapshots complete before either destination changes. A commit failure rolls back the published destinations, restoring the old bytes or removing the newly created audio when no prior audio existed. Failed rollback retains the backup and reports its recovery path. Cleanup removes staged/backup files after successful rollback. This fixes the original immutable-report failure without merely changing rename order. The immutable-audio failure also leaves both original destinations unchanged.
2. **Malformed UTF-8 fails before publication.** `requireUtf8` validates shortest-form Unicode scalar encodings, rejecting invalid leads/continuations, truncation, overlong encodings, surrogate scalars and values beyond U+10FFFF. Validation applies to each CLI argument, all rig text lines, and JSON strings. Valid non-ASCII content and JSON quote/backslash escapes remain supported. Error context for invalid argv does not echo the invalid byte string.

## Independent executed checks

- Replayed the original independent script: `python3 /tmp/bessel-m0-m1-review-repro.py`; exit 0. Log: `.superpowers/m0-m1/review-fixed-repro.log`.
  - Invalid-byte rig render now exits 1 with a valid UTF-8 diagnostic and creates no audio/report. The old observational script consequently logs `FileNotFoundError` when it attempts to read the absent report; this is expected rejection, not a failed render assertion.
  - Immutable-report render exits 1 with publication-failure diagnostics; `audio_preserved: True`, `report_preserved: True`.
- Imported the existing CLI test module and selected only `test_immutable_report_preserves_both_old_files`, `test_invalid_utf8_rig_preserves_old_files`, and `test_unicode_text_and_invalid_utf8_path`. Exit 0, **3 tests run, 0 skipped, 0 failures**. Log: `.superpowers/m0-m1/review-fixed-targeted.log`.
  - Exercises locked report, locked audio, absent previous audio; seven malformed UTF-8 classes; valid Chinese/accent/emoji/quote/backslash ID and input-path JSON round-trip; invalid bytes in generate output and each render path argument; old destination preservation and temporary-file cleanup.

These are focused reviewer checks, not a duplicate of the 15-case CLI suite or the controller's four full build configurations. Reviewed worker red logs demonstrate the regressions fail before the associated fixes. Repro file flags were limited to owned temporary files and cleared in `finally`.

## Binding and limits

- All entries in `.superpowers/m0-m1/final-review-manifest.json` matched current files at review time; no source drift found.
- Fix diff SHA-256: `7c5829b171836f003ed5ac2a3ea5687e71bcab2fe40e8b18d160e08f2353f2d9`.
- Tested `build/core-debug/bin/bessel_render` mtime: 2026-11-06 23:20:49 local; SHA-256: `c21a542430324219007a18aad5e176a600a8dd3714c3d40929c0272d56338e79`.
- Rollback-failure recovery was source-reviewed, not independently fault-injected. It remains explicitly unverified; no claim of crash-atomic two-file publication, fsync durability, concurrent-writer safety or original metadata restoration is made. The documented byte-preservation guarantee for ordinary covered failures is supported by tests.
- No product source was changed in this review. No device, sound output, host, network, publication, or Git operation was performed.
