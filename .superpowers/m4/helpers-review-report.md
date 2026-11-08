# M4 helper and dependency gate review

Spec-compliance verdict: PASS for the frozen 12-file task scope. Task-quality verdict: PASS. No actionable P0–P3 findings were identified. This is a scoped source/evidence review, not whole-M4 or host/device release approval.

## Scope and integrity

Reviewed the complete `.superpowers/m4/helpers-review.patch` against task-2 and task-3 briefs and the dependency paragraphs of `docs/superpowers/specs/2026-11-08-bessel-m4-adapter-design.md`. The 12 current files match all supplied SHA256 values. Independently regenerated the named-file unified diff against `.superpowers/m4/baseline-source` without Git: exact byte match to the supplied patch. Frozen reviewed scope is recorded in `.superpowers/m4/helpers-reviewed-file-hashes.json`; context/evidence hashes and integrity results are in `outputs/validation/m4-2026-11-08/review-helpers/integrity-check.json`.

Read project AGENTS and bessel-development skill. Kept review limited to assigned files, task reports, CMake opt-in wiring, and named native persistence codec boundaries. No product edits, Git commands, network, dependency acquisition, device/UI use, subagents, installs or publication. No broad suites were rerun: no new source doubt required a focused executable probe.

## Compliance assessment

- Host contract: explicit main 1→1 / 1→2 / 2→2 and optional aux 0/1/2 matrix; missing inputs retain null silence; aux uses logical inputs 2/3; extra inputs and non-exact/null outputs fail with an empty block. Pointer arrays are copied before processing, outputs are untouched, and caller lifetime is documented. Actual-core integration tests cover aux values, permuted in-place buffers, blocks exceeding the prepared slice size, and explicit mono-to-stereo conversion.
- Host clock: external sync remains authoritative while stopped or with absent/invalid tempo; only finite BPM in (0,1000] is accepted, position rewinds/clamps are honored, and tap cannot override external mode. Internal mode ignores host optionals and advances; zero frames preserve position; uint64 saturation and reset defaults match the brief.
- Host state: helper remains JUCE-free and non-real-time. The 74-byte BESSELHS/version/kind/checksum header and finite 128-float LE payload match the format. Bounded envelope and borrowed-payload checksum precede core parsing; core count must exactly match the remainder. Native codecs retain responsibility for schema/UTF8/structure/budgets and committed/applied coherence. Active core-map identities above 127 reject, including unoccupied entries. All supplied host floats validate before canonicalization; occupied entries, including sticky invalid aliases, take authority from the same core frame. Encoding uses a local values copy; decoding rejects rechecksummed contradictions. Rig/Daw variant kind and existing applied generation are preserved, without manufacturing an applied generation.
- Dependency gate: desktop option defaults OFF; only the opted-in adapter includes the macOS gate. An explicit source directory is required and is verified before add_subdirectory. The version and complete normalized path/hash map must match the 5194-file locked tree; matching CMake version alone cannot pass. The lock records official JUCE 9.0.5 commit/archive/tree hashes and retained license decisions. The gate and CMake path contain no implicit network acquisition. `.DS_Store` metadata is explicitly ignored by the fingerprint.

## Evidence assessed

Inspected actual logs in addition to the worker summaries:

- Host-contract red: 7 cases / 6 expected behavior failures; green and ASan+UBSan logs: 7 cases / 0 failures. Release success and exact compile argv are recorded in task-2 report/additional manifest. Its original allocation-probe dependency hash predates the root's later shared probe extension; that historical isolated result is not treated as proof of the later dependency state.
- Host-state red: 12 cases / 11 failures; green: 12 cases / 0 failures. Tests use native production encode/decode and assert selected diagnostic identities to avoid unrelated-failure false positives. Hostile checksum/length cases exercise the bounded allocation-failure probe. The state worker makes no real-time allocation claim.
- Dependency behavior red: all 3 gate tests fail under the permissive stub; green: 3 tests / OK, including actual pinned sources, missing directory, and same-version incomplete tree.
- Root combined actual-header evidence `state-integrated-test-20261108T074824790183.log`: 20/20 CTest entries passed, including desktop_contract and desktop_state. This supersedes the previously reported 19-entry snapshot for current combined helper integration. The root's actual-core integration source adds 2 behavioral cases to the 7 isolated contract cases.

Only reviewer execution was integrity checking (exit 0), which validated the 12 hashes and complete named-file baseline diff and saved the evidence manifests. Historical worker commands/tests were inspected rather than rerun.

## Limits

JUCE processor restoration/automation/lifecycle, AU/VST3 format wrappers, Standalone/device policy, real hosts, real audio devices, whole-M4 configuration matrix, and final source/dependency evidence binding remain the root's separate review/validation responsibility. No new ASan/Release/TSan results for the state helper or full desktop adapter are inferred from the host-contract isolated checks. Official archive provenance is assessed from the retained acquisition/lock evidence; this reviewer did not fetch or independently re-download it.
