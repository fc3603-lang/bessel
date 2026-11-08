# Task 2 — independent host-neutral contract

Status: implementation frozen; isolated Debug/default, Release, and ASan+UBSan checks passed. No M4 completion claim. Root owns CMake integration, full matrix, combined real headers, real-core in-place/permutation audio processing, and desktop wrappers.

Scope: only the three assigned C++ files plus this report were edited; evidence and binaries use assigned output/build directories. No Git commands/mutations, network, device, GUI, installation, publishing, or subagents. Read project AGENTS, task brief, design, bessel-development, TDD and verification skills. Parent established design/API/ownership; no approval rounds were added.

## Implemented behavior

- Main 1→1, 1→2, 2→2; aux 0/1/2. Missing/null inputs stay null (silence), aux sits at logical 2/3, unused mono right is null. Extra inputs, unsupported layouts and non-exact/null output spans are rejected with empty zero-frame blocks. Mapper copies pointers without touching audio. Returned block spans the mapped object's pointer arrays; caller retains its lifetime. Public malformed counts above array capacity are defensively rejected before span construction.
- Host clock returns block start then advances only while playing, saturating uint64. External sync applies valid finite BPM in (0,1000], signed sample position clamped at zero, and optional playing; absent/invalid metadata retains state. Host authoritative even while stopped; tap rejected until internal mode/reset. Internal mode ignores host optionals and plays. Zero frames preserve position while metadata can update.
- Ruling from brief: reset(uint64_t position=0) supports internal seek/overflow testing and resets BPM=120, playing=false, externalSync=false. No actual tempo DSP/sample-accurate automation claim.

## Test evidence

Tests were written before linkable honest empty stubs. Stubs compiled exit 0 with four unused-private-state warnings; test execution exit 1: 7 cases, 6 expected behavior failures. The invalid-input rejection case passed the empty stub, as its empty-return behavior was already correct. Snapshot source/header/test preserved as red-* files. Full real implementation compiled without warnings; all 7 cases passed in each tested configuration. Allocation test executes 1000 iterations of mapper/block/resolve/tap/reset with actual tests/support/allocation_probe.cpp global operators linked; observed 0 allocations and 0 deallocations. This does not prove private allocators or lock freedom.

Coverage: 125 small layout combinations plus uint32 maximum, all 9 valid main/aux combinations with literal sample values, missing/null inputs, mono unused right, all output rejection paths/output protection, zero-frame mapping, in-place/permuted pointer identity and pointer-array snapshot/copy lifetime, valid/invalid/missing host tempo, stopped authoritative tap rejection, rewind/negative position, internal metadata ignore/tap/default/reset/zero and overflow saturation.

All commands ran from /Users/fc/Documents/bessel audio/bessel-main. Frozen engine header is first include path throughout; its SHA256 matches parent's captured .superpowers/m4/task-2-frozen-engine.json. No owned sources were edited during compilation. Formatting used the assigned Xcode clang-format with LLVM, IndentWidth 4, ColumnLimit 100, SortIncludes Never. Header freeze notification sent to root after first green.

### red.json

```sh
clang++ -std=c++20 -Wall -Wextra -Wpedantic -Ibuild/m4-host-contract/frozen-include -Iinclude -Itests tests/test_main.cpp tests/support/allocation_probe.cpp src/engine/realtime_guard.cpp src/desktop/host_contract.cpp tests/desktop/host_contract_test.cpp -o build/m4-host-contract/host_contract_tests
```

Exit 0; full output: `outputs/validation/m4-2026-11-08/host-contract/red-0.log`.

```sh
build/m4-host-contract/host_contract_tests --group host_contract
```

Exit 1; full output: `outputs/validation/m4-2026-11-08/host-contract/red-1.log`.

SHA256 at this stage:

```json
{
  "include/bessel/desktop/host_contract.hpp": "8aeda3f4e01d0af906b66a6a525ef1105c2deb901422994f7deb459f21cc9971",
  "src/desktop/host_contract.cpp": "7471a8093fae4b966ecc14bf3aafa758c25b5aae904af55bf2caf090cf858e16",
  "tests/desktop/host_contract_test.cpp": "5b3638f0052cbc15b8ba0c1542b54427e2831bdabfab0caf43d079257faf2198"
}
```

### green.json

```sh
clang++ -std=c++20 -Wall -Wextra -Wpedantic -Ibuild/m4-host-contract/frozen-include -Iinclude -Itests tests/test_main.cpp tests/support/allocation_probe.cpp src/engine/realtime_guard.cpp src/desktop/host_contract.cpp tests/desktop/host_contract_test.cpp -o build/m4-host-contract/host_contract_tests
```

Exit 0; full output: `outputs/validation/m4-2026-11-08/host-contract/green-0.log`.

```sh
build/m4-host-contract/host_contract_tests --group host_contract
```

Exit 0; full output: `outputs/validation/m4-2026-11-08/host-contract/green-1.log`.

SHA256 at this stage:

```json
{
  "include/bessel/desktop/host_contract.hpp": "8aeda3f4e01d0af906b66a6a525ef1105c2deb901422994f7deb459f21cc9971",
  "src/desktop/host_contract.cpp": "b9cf444f53000e67281f28b8aa84f1e3f09a7d4583a56cf3ca9180e79f45d1b5",
  "tests/desktop/host_contract_test.cpp": "5b3638f0052cbc15b8ba0c1542b54427e2831bdabfab0caf43d079257faf2198"
}
```

### additional.json

```sh
clang++ -std=c++20 -Wall -Wextra -Wpedantic -Ibuild/m4-host-contract/frozen-include -Iinclude -Itests tests/test_main.cpp tests/support/allocation_probe.cpp src/engine/realtime_guard.cpp src/desktop/host_contract.cpp tests/desktop/host_contract_test.cpp -o build/m4-host-contract/host_contract_tests-release -O2 -DNDEBUG
```

Exit 0; full output: `outputs/validation/m4-2026-11-08/host-contract/release-compile.log`.

```sh
build/m4-host-contract/host_contract_tests-release --group host_contract
```

Exit 0; full output: `outputs/validation/m4-2026-11-08/host-contract/release-run.log`.

```sh
clang++ -std=c++20 -Wall -Wextra -Wpedantic -Ibuild/m4-host-contract/frozen-include -Iinclude -Itests tests/test_main.cpp tests/support/allocation_probe.cpp src/engine/realtime_guard.cpp src/desktop/host_contract.cpp tests/desktop/host_contract_test.cpp -o build/m4-host-contract/host_contract_tests-asan -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
```

Exit 0; full output: `outputs/validation/m4-2026-11-08/host-contract/asan-compile.log`.

```sh
build/m4-host-contract/host_contract_tests-asan --group host_contract
```

Exit 0; full output: `outputs/validation/m4-2026-11-08/host-contract/asan-run.log`.

SHA256 at this stage:

```json
{
  "include/bessel/desktop/host_contract.hpp": "8aeda3f4e01d0af906b66a6a525ef1105c2deb901422994f7deb459f21cc9971",
  "src/desktop/host_contract.cpp": "b9cf444f53000e67281f28b8aa84f1e3f09a7d4583a56cf3ca9180e79f45d1b5",
  "tests/desktop/host_contract_test.cpp": "5b3638f0052cbc15b8ba0c1542b54427e2831bdabfab0caf43d079257faf2198",
  "build/m4-host-contract/frozen-include/bessel/engine/engine.hpp": "ab97da6b8af5608cc7f159f62095129a8f8256fa4b32aaad34376b3f9a5c4c2e",
  "tests/support/allocation_probe.cpp": "512bdfb4dd114b9de7d0b3abb25d3330d1345d77f07d95566d4b4579ffee93ff",
  "src/engine/realtime_guard.cpp": "2e99af9cbb7dbc5bc9861eabcbaa5bb030ea544f83991057198c0ac35f8540d5"
}
```

## Remaining validation

Root must add target/build integration and run the combined actual-header and full core/Desktop matrix after Task1 freezes. Isolated tests deliberately avoid moving engine implementation files; pointer-level in-place/permutation validation passed, real core processing through the mapper is unverified here. No TSan, JUCE host/format, real DAW, or audio device validation in this subtask. No third-party dependency used by these contract tests.
