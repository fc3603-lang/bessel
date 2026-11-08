#include "bessel/desktop/host_contract.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_modules.hpp"
#include <array>

using namespace bessel;
using namespace bessel::desktop;
using namespace bessel::test;

BESSEL_TEST(host_contract_aux_mapping_and_permuted_inplace_actual_core, "host_contract") {
    Engine engine;
    engine.prepare({48000, 16, 4});
    RigDocument rig;
    rig.rigId = "host-aux-mapping";
    auto mix = node("mix", "merge", 2);
    mix.mixGains = {2, -1};
    rig.nodes = {node("main", "input", 2, 0), node("aux", "input", 2, 2), mix,
                 node("out", "output", 2, 0)};
    rig.connections = {wire("main", "mix", "out", "a"), wire("aux", "mix", "out", "b"),
                       wire("mix", "out")};
    CHECK(engine.loadRig(rig, {}).empty());
    std::array<float, 129> left{}, right{}, auxLeft{}, auxRight{};
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = static_cast<float>(i) / 200;
        right[i] = -static_cast<float>(i) / 300;
        auxLeft[i] = .1f;
        auxRight[i] = -.2f;
    }
    const auto originalLeft = left, originalRight = right;
    const float *main[] = {left.data(), right.data()};
    const float *aux[] = {auxLeft.data(), auxRight.data()};
    float *out[] = {right.data(), left.data()};
    {
        AllocationProbe probe;
        const auto mapped = mapBuses({2, 2, 2}, main, aux, out, 129);
        CHECK(mapped.valid);
        engine.process(mapped.block());
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    for (std::size_t i = 0; i < left.size(); ++i) {
        CHECK_NEAR(right[i], 2 * originalLeft[i] - auxLeft[i], 1e-6);
        CHECK_NEAR(left[i], 2 * originalRight[i] - auxRight[i], 1e-6);
    }
}

BESSEL_TEST(host_contract_mono_stereo_explicit_rig_conversion_actual_core, "host_contract") {
    Engine engine;
    engine.prepare({48000, 16, 4});
    auto gain = node("gain", "gain");
    gain.gain = .5f;
    RigDocument rig{
        "host-mono-stereo",
        {node("in", "input"), gain, node("convert", "mono_to_stereo"), node("out", "output", 2)},
        {wire("in", "gain"), wire("gain", "convert"), wire("convert", "out")}};
    CHECK(engine.loadRig(rig, {}).empty());
    std::array<float, 129> mono{}, right{};
    for (std::size_t i = 0; i < mono.size(); ++i)
        mono[i] = static_cast<float>(i) / 200;
    const auto original = mono;
    const float *main[] = {mono.data()};
    float *out[] = {mono.data(), right.data()};
    {
        AllocationProbe probe;
        const auto mapped = mapBuses({1, 2, 0}, main, {}, out, 129);
        CHECK(mapped.valid);
        engine.process(mapped.block());
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    for (std::size_t i = 0; i < mono.size(); ++i) {
        CHECK_NEAR(mono[i], original[i] * .5f, 1e-6);
        CHECK_NEAR(right[i], original[i] * .5f, 1e-6);
    }
}
