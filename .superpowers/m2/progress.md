# Execution ledger — plan: docs/superpowers/plans/2026-11-06-bessel-audio-development-plan.md M2

Scope: user said continue after M0/M1; implement M2 only. No device/plugin/host/background automation.
Baseline: no Git; all 53 source files hashed and copied under this task's baseline-source. No code drift since M0/M1. Fresh baseline Debug CTest7/7 exit0.

Decisions:
- Preserve M1 synchronous Engine and renderer. New RealtimeEngine + RigService own M2 behavior.
- Fixed-capacity unique_ptr plan repository; audio only borrows raw plan pointers and serial-tagged slot tokens. Slot release/acquire acknowledgments cannot overflow like a second ack FIFO.
- All control/worker producers serialized on a non-RT checked mutex; audio consumes a bounded SPSC command queue. No audio locks or shared_ptr destruction.
- Explicit callback lifetime contract: requestStop may race process; final reclamation/destruction requires host/test to stop and join future callbacks. Never infer that from inFlight==0 or wait for an already stopped callback.
- Applied snapshots use atomic active index plus immutable slot metadata read under the same control lock as reclamation. No plain-field seqlock.
- Queue and RT guard owned by controller; M2 engine/service owned by implementer; tests/stress and evidence/docs by controller. Interfaces frozen before stress implementation.
- M3 Scene/ownership/full state migration and M6 crossfade/tail remain later milestones. M2 new Rig switching has independent DSP state; no seamless sound claim.

Tasks:
- [x] Bounded SPSC and RT guard with failure-first tests.
- [x] Repository/commit/cancel/stop + async service; deterministic red→green.
- [x] Actual concurrent 10000+ lifecycle and parameter stress; RT/destructor checks.
- [x] Full Debug/Release/ASan+UBSan/TSan regression and independent review.
- [x] Evidence, source binding, docs and acceptance mapping.

Final verification 2026-11-07 07:58 Asia/Shanghai: all four configs 12/12 CTest, 55 C++ +15 CLI, no build-input drift. Main implementation worker stopped on tool/model quota before its final report; controller completed exception safety, aggregate budget, task-drop ownership, moved-plan validation and transactional receipt collection, independently verified code and final matrix. Independent reviewer identified four corrected findings; three standalone replays pass, narrow cancel mapping race statically verified (no deterministic repro). Results docs: docs/validation/2026-11-07-m2-results.md. M3 remains unstarted.
