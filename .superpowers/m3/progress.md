# Execution ledger — M3 completed 2026-11-08

Plan: docs/superpowers/plans/2026-11-07-bessel-m3-implementation-plan.md.
Final outcome: docs/validation/2026-11-08-m3-results.md; API docs/validation/control-state-entrypoints.md.
Authority: user requested next stage after completed M2, repeatedly continued, then requested continue until allowance. M3 implemented existing roadmap/contracts. No device/DAW/network/install/publish/automation performed. M4 only read-only local prerequisite inspection so far; actual implementation separate stage.

- [x] Task1 control runtime, failure-first tests, scoped review, macro state.
- [x] Task2 persistence/identity, failure-first tests, scoped review, macro codec.
- [x] Task3 engine/service integration, latest migration, coherent snapshot/restore, concurrent controls and cross-process real render.
- [x] Task4 final matrix, final independent review, evidence/docs (final snapshot/audit refreshed after doc edits).

No Git metadata; never initialize Git or fabricate commits. Baseline67 files copied/hashed under .superpowers/m3/baseline-source and outputs/validation/m3-2026-11-07/baseline.json. Preserve existing M0/M1/M2/user HTML.

Frozen code formatted23 changed C++ files before first final matrix. Whole-M3 review then found fixed temp-directory cleanup ownership and valid/invalid Host Slot alias restoration bug. Both original independent probes rebuilt/replayed unchanged ->0 after scoped fixes; final reviewer approved, no open finding. Source manifest review/final-reviewed-source.json has30 read inputs, matches final code. Old matrix before those fixes retained before-temp-ownership/ and is superseded.

FINAL 07:16:29–07:17:28 Nov8: verify-core.py four configurations configure/build/test all0, each17/17 CTest,125C+++19Python, zero skipped/warnings/sanitizerreports; verification.json exit0/sourceDrift[]. Node both0. Final includes control37/state21/version1/integration8. 12stressreports (2M2+1M3 perconfig), M3each10000controls/allreceipts+101graphrequests/allterminal. Release1464callbacks/129codecroundtrips/5actualatomicreadbacks/RTforbidden0; scheduling counters not performance.

Final Release reference fixture/restore/preset commands at07:17:45 all0; actual128mono48k floats: DAW/source byteidentical .4, hash68b80b67f10a6fc994760b35a9aefffc33e3889e56412091f900e954550b8787, SceneB macro.3 hasValuetrue, recoveryDraft notapplied. Ordinarypreset SceneA unsetmacro and noStomp output1 hash02722f124d0f1736a9dd7c4ddcd05630dcf16ee1ce3454e9a876005ce005d4ac. Audit-evidence.py --cpp-cases125 --cli-cases19 exit0 checks complete logs/counts/stress/render/source/review. Run snapshot and audit once after docs settle (no source rebuild necessary for docs).

Ownership: workers controlpaths and persistencepaths frozen/done. Control worker hit quota before final addendum; root inspected source/raw37/2red->37/0green and appended report. Finalreview independent bothfixes closed. All production changes frozen; no needed sourcechanges remain. Root owns final docs/snapshot/audit. m4_local_preflight read-only agent active only .superpowers/m4/local-preflight.md/outputs.

Rulings/limits: engineering capacities configurable, not permanentproductcounts; onlyutilitygain/bypass, noAmp/Cab orJUCE. schema1 rejectsunsupported originals, no releasedoldmigration. Host targetValid stickyinvaliduntil explicitrelease/rebind/adopt/restorevalidmap; multipleinvalidhistoryaliases ownnothing and can coexist withonevalidowner. Physical/macro-boundbypass overlappingStomp compile-rejected because hiddenunderlyingphysicaltarget notencoded. Macropositionruntime independenttargets, directmacro batchmanualownership. readDawState maylag lastcompletewatermark, nevermixed; noDSP history/midramp sample. lastSequence savedmax vs engine-localpostorder, receipt gen+revision authoritative. atomicreplace notfsync/crashdurability/metadata/concurrentordering orWindowsproof. Externalcallbackstop/join beforedestruction; requestStop notjoin.

Failure recovery: prior staleobjectlinkerror caused editingcore.cpp duringbuild; diagnosednm andcleanrebuild. Futurebuildinputs frozen forverification. Initialincrementalstateprocess redwrongmissingbinary preserved but notbehaviorclaim; correctedoldbinaryfailed missingmacrofield; actualnewcrossprocesspassed. All rawfailures retained. Do not repeat fullmatrix unless inputs/newfailure justify.
