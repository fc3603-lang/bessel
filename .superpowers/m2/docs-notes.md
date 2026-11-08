# M2 documentation notes

Start time 2026-11-06 23:46 Asia/Shanghai; continuation crossed to 2026-11-07. Evidence directory keeps start-date ID m2-2026-11-06.
New API is full Rig replacement, not M3 same-Rig parameter migration. M1 Engine/renderer preserved.
No extra ack FIFO: per-slot applied+terminal sticky acknowledgements. readApplied control lock + atomic active slot and immutable metadata; stats independent atomic fields (not transactional snapshot).
commit busy owns prepared plan in Ready; submitPrepared(ticket,nullptr) retries; collectRetired bounded scan progresses Ready plans.
SPSC command queue root tests include cap1, wraparound, 100000 actual concurrent FIFO entries.
Root guard tests: actual ordinary/array/aligned C++ allocations, controlled lock/file denial, nested TLS scope. RuntimePlan destructor hook. No claim for arbitrary malloc/private allocator/system-call interception.
Two root stress cases each 10000 new accepted lifecycle requests plus one seed, independent audio/observer/control; async mode adds actual default worker. Every block all-ones input must have a single finite gain sample value; track processor creation/destruction and independent TLS audio-destruction flag, repository peak<=6, no retained resources after stop/join/shutdown.
Stop protocol: requestStop concurrent; owner prevents all future callbacks and joins; finishShutdownAfterAudioStopped. Destruction cannot race methods on the same C++ object. Service close/join alone leaves external engine active.
Completed integration fixes: stale cancelled queued compiler jobs are pruned; active preparations pin their slot until completion; exception cleanup releases pins without allocating diagnostics; discarded executor tasks cancel reservations; invalid moved-from plans are rejected; receipt collection commits only after constructing the entire return vector. The narrow cancel CAS-failure rejected outcome is statically corrected with no deterministic race repro.
Final 2026-11-07 07:58 matrix: four presets each12/12 CTest,55 C++ +15 CLI, eight10000-request synthetic stress reports, no sanitizer diagnostics or build-input drift. Independent reviewer no remaining important findings. Evidence audit final-evidence-audit exit0 verifies captured full outputs and reviewed source hashes. API/results docs complete. M3 not started.
