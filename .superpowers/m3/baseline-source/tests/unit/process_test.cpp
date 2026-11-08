#include "bessel/engine/engine.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"

#include <array>
#include <cstdlib>
#include <new>
#include <vector>

// Test executable only: intercept allocation AND destruction while process runs.
// This does not intercept third-party private allocators or prove lock freedom.
void* operator new(std::size_t bytes) {
    if (bessel::test::rejectAllocationsAtOrAbove && bytes >= bessel::test::rejectAllocationsAtOrAbove)
        throw std::bad_alloc();
    bessel::realtime::noteForbidden(bessel::realtime::Operation::allocation);
    if (bessel::test::probeEnabled) ++bessel::test::allocationCount;
    if (auto* p = std::malloc(bytes == 0 ? 1 : bytes)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void* p) noexcept {
    if (p) bessel::realtime::noteForbidden(bessel::realtime::Operation::deallocation);
    if (p && bessel::test::probeEnabled) ++bessel::test::deallocationCount;
    std::free(p);
}
void operator delete[](void* p) noexcept { ::operator delete(p); }
void* operator new(std::size_t bytes, std::align_val_t alignment) {
    if (bessel::test::rejectAllocationsAtOrAbove && bytes >= bessel::test::rejectAllocationsAtOrAbove)
        throw std::bad_alloc();
    bessel::realtime::noteForbidden(bessel::realtime::Operation::allocation);
    if (bessel::test::probeEnabled) ++bessel::test::allocationCount;
    void* p{};
    if (posix_memalign(&p, static_cast<std::size_t>(alignment), bytes == 0 ? 1 : bytes) != 0) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t bytes, std::align_val_t alignment) { return ::operator new(bytes, alignment); }
void operator delete(void* p, std::align_val_t) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::align_val_t) noexcept { ::operator delete(p); }
void* operator new(std::size_t bytes, const std::nothrow_t&) noexcept { try { return ::operator new(bytes); } catch (...) { return nullptr; } }
void* operator new[](std::size_t bytes, const std::nothrow_t&) noexcept { try { return ::operator new[](bytes); } catch (...) { return nullptr; } }
void operator delete(void* p, const std::nothrow_t&) noexcept { ::operator delete(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { ::operator delete[](p); }
#if defined(__cpp_sized_deallocation)
void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { ::operator delete(p); }
#endif

using namespace bessel;

BESSEL_TEST(process_does_not_allocate_or_deallocate_across_chunks_and_events, "process") {
    Engine engine; engine.prepare({48000, 31, 4});
    RigDocument rig{};
    rig.rigId = "allocation-probe";
    rig.nodes = {{"i", "utility.input"}, {"lat", "utility.latency"},
                 {"g", "utility.gain"}, {"o", "utility.output"}};
    rig.nodes[1].algorithmLatencyFrames = 17;
    rig.nodes[2].gain = 0.5f;
    rig.connections = {{"i", "out", "lat", "in"}, {"lat", "out", "g", "in"},
                       {"g", "out", "o", "in"}};
    CHECK(engine.loadRig(rig, {}).empty());
    std::vector<float> input(4097), output(4097, 9);
    for (std::size_t i = 0; i < input.size(); ++i) input[i] = static_cast<float>(i % 29) / 29.0f;
    const float* in[] = {input.data()}; float* out[] = {output.data()};
    const ParameterEvent events[] = {{"g", "gain", 2.0f, 2050}};
    {
        bessel::test::AllocationProbe probe;
        engine.process({in, out, 4097}, events);
    }
    CHECK(bessel::test::allocationCount == 0);
    CHECK(bessel::test::deallocationCount == 0);
    for (std::size_t i = 0; i < output.size(); ++i)
        CHECK_NEAR(output[i], i < 17 ? 0 : input[i - 17] * (i < 2050 ? 0.5f : 2.0f), 1e-6);
}

BESSEL_TEST(in_place_cross_channel_mapping_preloads_all_inputs, "process") {
    Engine engine; engine.prepare({48000, 31, 4});
    RigDocument rig{};
    rig.rigId = "swap-channels";
    rig.nodes = {{"i0", "utility.input"}, {"i1", "utility.input"},
                 {"o0", "utility.output"}, {"o1", "utility.output"}};
    rig.nodes[1].interfaceChannel = 1; rig.nodes[3].interfaceChannel = 1;
    rig.connections = {{"i0", "out", "o1", "in"}, {"i1", "out", "o0", "in"}};
    CHECK(engine.loadRig(rig, {}).empty());
    std::vector<float> a(257), b(257);
    for (std::size_t i = 0; i < a.size(); ++i) { a[i] = static_cast<float>(i); b[i] = -static_cast<float>(i) - 1; }
    const auto oldA = a, oldB = b;
    const float* in[] = {a.data(), b.data()}; float* out[] = {a.data(), b.data()};
    engine.process({in, out, 257});
    CHECK(a == oldB); CHECK(b == oldA);
}

BESSEL_TEST(null_or_absent_inputs_and_unmapped_outputs_are_silent, "process") {
    Engine engine; engine.prepare({});
    RigDocument rig{};
    rig.rigId = "null-input";
    rig.nodes = {{"i", "utility.input"}, {"o", "utility.output"}};
    rig.connections = {{"i", "out", "o", "in"}};
    CHECK(engine.loadRig(rig, {}).empty());
    std::array<float, 4> a{9, 9, 9, 9}, b{9, 9, 9, 9};
    const float* in[] = {nullptr}; float* out[] = {a.data(), b.data()};
    engine.process({in, out, 4});
    CHECK(a == (std::array<float, 4>{})); CHECK(b == (std::array<float, 4>{}));
}
