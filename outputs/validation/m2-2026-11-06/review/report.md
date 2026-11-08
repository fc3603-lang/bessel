# Independent M2 review — final

Reviewed `/Users/fc/Documents/bessel audio/bessel-main` against the M2 brief, project instructions and M0/M1 baseline source snapshot. No production or repository test files were edited by this reviewer. Review covered public APIs, repository/queue ownership, claim/cancellation linearization, preparation pins, mailbox publication, snapshots, retirement receipts, worker/service lifetime, shutdown contracts and relevant unit/stress coverage.

Final assessment: no unresolved important findings in the reviewed M2 scope. Four fresh findings below were corrected by the controller and re-read. This is a bounded code review plus targeted reproduction, not proof of arbitrary scheduling safety or real-device realtime deadlines.

## Findings and resolution

1. **P2 — Discarded injected tasks stranded repository slots.** The public executor contract allows destroying a task without invoking it. Previously an executor such as `[](RigService::Task) {}` left its accepted request Preparing forever, so collection could not restore capacity. Fixed in `src/application/rig_service.cpp:15` with a shared PendingTask reservation that cancels when its last unstarted copy is destroyed. The controller added `service_discarded_executor_task_cancels_without_service_close`. My standalone repro first compiled after this fix landed, so my evidence is green only; the controller owns its separate red/green regression evidence.

2. **P2 — Moved-from RuntimePlan could crash the audio callback.** Public RuntimePlan move construction leaves a non-null outer object with a null payload. Previously processSpec returned the default spec, so submitPrepared accepted that object into a default engine, then process dereferenced its null payload. My subprocess reproduced `accepted=1`, exit `-11` (SIGSEGV). Fixed by explicit `RuntimePlan::valid()` (`src/engine/core.cpp:180`, public declaration in engine.hpp) and validity rejection at `src/engine/realtime_engine.cpp:252`. Final standalone rebuild prints `accepted=0`, exits 0, and processes safely. Controller regression additionally verifies the previous active audio/generation survives rejection.

3. **P2 — Receipt collection consumed events before returning them successfully.** collectRetired previously set appliedReported and freed slots as it appended receipts. A later allocation or diagnostic-copy exception destroyed the local vector, losing events already marked consumed. My allocation-failure repro produced `collection threw=1 retry first applied=0 first retired=1`, exit 1. Fixed at `src/engine/realtime_engine.cpp:339`: construct the complete vector first, then acknowledge/reclaim exactly its captured events. Re-reading terminal fields in the commit pass would introduce another race, and the final implementation correctly avoids that. Final replay reports `first applied=1 first retired=1`, exit 0; controller regression verifies B Applied, no duplicate receipts, and continuing audio as well.

4. **P2 — Cancellation could misreport a concurrent rejection as cancelled.** The CAS-failure branch of cancel handled committed/superseded but defaulted a concurrently observed Decision::rejected to cancelled, unlike its initial-load branch. A generation-precondition rejection after the audio claim can expose this branch. Fixed at `src/engine/realtime_engine.cpp:308` by mapping rejected explicitly. This was identified and verified statically; there is no deterministic scheduling repro for this narrow race. The final source was re-read after this last one-line change.

## Previously identified fixes checked

- PreparationCompletion is established immediately after startPreparation succeeds and rejects with an empty diagnostic during unwinding, including diagnostic allocation failure.
- Dispatch/task construction failures cancel instead of forcibly releasing a possibly executing compiler pin.
- The constructor validates the aggregate slot/mailbox/event storage product against its 64 MiB preallocation/address allowance before allocating repository arrays. This is not a whole-process heap bound for arbitrary caller-owned documents, diagnostics or custom module payloads.
- Callback shutdown requires the owner to stop/join external callbacks before final shutdown/destruction, and public comments do not promise concurrent destruction of the same C++ object.

## Targeted evidence and limitations

Persistent evidence: `outputs/validation/m2-2026-11-06/review/`.

- `discarded-task.cpp`, `discarded-task-green.log`: compile 0, run 0; accepted request cancels when discarded, one receipt collected, next request not busy.
- `moved-plan.cpp`, `moved-plan-red.log`, `moved-plan-green.log`: original subprocess -11; corrected compile/run 0.
- `receipt-oom.cpp`, `receipt-oom-red.log`, `receipt-oom-green.log`: original behavioral failure 1; corrected compile/run 0.
- `final-replay.json`: exact compiler argument arrays, cwd, output, exit codes, and replay source SHA256 values. Each executable was compiled directly against current production sources with C++20 and pthread support in the separate build/m2-review directory.
- `final-reviewed-source.json`: hashes of the final reviewed sources/tests after the cancellation return-mapping edit. The three successful replay logs precede only that unrelated one-line edit, so they were retained rather than rerun unnecessarily.

The controller owns full Debug/Release/ASan+UBSan/TSan matrices; this reviewer did not rerun the full matrix or use audio devices, hosts, network services, Git, or plugins. Tests cannot establish arbitrary real-device deadline/dropout performance, future custom processor safety, or M3 control migration. No M0/M1 behavior rewrite was requested or introduced by this review.
