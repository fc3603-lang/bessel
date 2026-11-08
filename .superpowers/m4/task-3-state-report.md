# Task3 host-state codec helper report

Status: implemented and independently verified. No changes to CMake, core, JUCE processor, or dependencies. Owned source files are `adapters/juce/HostState.hpp`, `adapters/juce/HostState.cpp`, and `tests/desktop/host_state_test.cpp`.

## Frozen interface and format

The requested public API is frozen in HostState.hpp. There are no JUCE includes or preparation, engine processing, DSP, or history functions. It directly uses the existing core codec result and RigPreset/DawState types.

Parent confirmed that brief `BESSELHS8` meant eight-byte ASCII `BESSELHS`, rather than nine literal characters. Header is 74 bytes: magic 0–7, version=1 at 8, kind=P/D at 9, SHA256 lowercase ASCII at 10–73. Payload is 128 IEEE float32 LE values, uint32 LE core-byte count, then exact native encodePreset/encodeDawState output. Envelope limit is 74+512+4+maxStateBytes (4,194,894 bytes). No trailing bytes or legacy raw core acceptance.

All 128 supplied host floats are checked before canonicalization. Every occupied active core slot, including sticky invalid targets, supplies its value to a local HostValues copy. Unoccupied values retain independent host memory. All active core-map slot identities must fit 0…127, whether occupied or not. Decode rejects contradictory rechecksummed memory/core pairs and delegates native schema, structure, UTF8, items, committed/applied coherence, and byte validation. Input references and borrowed bytes are never modified. Configured and applied kinds remain distinct; the codec creates no applied generation.

## Evidence and commands

Evidence directory: `outputs/validation/m4-2026-11-08/host-state/`.

- `commands.txt`: exact build/test/format argv and working directory.
- `red-build.log` / `.exit`: linkable stub build, exit 0.
- `red-test.log` / `.exit`: tests written before production implementation; 12 cases, 11 failures, exit 1. One negative-only native-schema case already passed with stubs.
- `green-build.log` / `.exit`: native-production build, exit 0; warning log empty.
- `green-test.log` / `.exit`: final 12 cases, 0 failures, exit 0.
- `format.log` / `.exit`: prescribed clang-format dry-run with Werror, exit 0.
- `hashes.json`: final source/dependency/test/binary SHA256 manifest. Frozen engine.hpp overlay is first on include path; live engine.hpp was excluded from manifest because it was not used by this isolated executable.
- `environment.txt`: actual Apple clang 17.0.0, arm64 target, Darwin 25.2.0.

Tests cover stable .000/.127 identities and rejection beyond capacity; half defaults; configured/applied exact native bytes and type preservation; generation/recovery retention; canonical bound override and independent unoccupied values; sticky invalid aliases on separate indices; finite normalized boundaries, NaN/infinity/overflow; adapter capacity in configured/applied states even for unoccupied slots; caller object/bytes preservation; checksum/header/version/kind corruption; truncation/trailing/length/oversize; native schema/UTF8/duplicate/count validation; and rechecksummed contradictions.

After initial green, negative tests were strengthened to assert specific capacity, contradiction and native error messages, avoiding false positives from unrelated coherence failures. An intermediate run exposed an incorrectly named expected native-schema diagnostic (test expected `unsupported rig schema`, core actually reports `unsupported preset schema (only 1; no implicit migration)`). Corrected test expectation from the native source; final run passes. No production code was changed for that assertion mismatch.

A bounded allocation-failure injection rejects allocations >=4096 bytes while validating a 100000-byte appended hostile envelope. It observes checksum rejection and rechecksummed length rejection before core payload allocation. This is a non-real-time codec check, not an audio allocation claim.

## Scope and remaining integration

Only the standard-library adapter codec and real native codec are linked. No graph compilation, asset loading, engine audio restoration, actual JUCE processor, AU/VST3/Standalone, host scan, DAW, device, UI, network, install, or publication was tested. Parent owns processor/CMake/final matrix/review. No Git commands were run, per task ownership instruction; parent must bind this evidence to its repository baseline/diff. The frozen engine.hpp SHA256 is ab97da6b8af5608cc7f159f62095129a8f8256fa4b32aaad34376b3f9a5c4c2e.
