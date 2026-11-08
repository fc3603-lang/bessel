#include "bessel/engine/engine.hpp"
#include "support/test_harness.hpp"

#include <array>
#include <limits>

using namespace bessel;

namespace {
RigDocument identity() {
    RigDocument rig{};
    rig.rigId = "smoke-identity";
    rig.nodes = {{"input", "utility.input"}, {"output", "utility.output"}};
    rig.connections = {{"input", "out", "output", "in"}};
    return rig;
}
}

BESSEL_TEST(identity_preserves_real_samples, "smoke") {
    Engine engine;
    engine.prepare({48000, 2, 4});
    CHECK(engine.loadRig(identity(), {}).empty());
    const std::array<float, 4> input{0, 1, -1, 0.25f};
    std::array<float, 4> output{9, 9, 9, 9};
    const float* in[] = {input.data()}; float* out[] = {output.data()};
    engine.process({in, out, 4});
    CHECK(output == input);
    CHECK(engine.stats().processedFrames == 4);
}

BESSEL_TEST(unconnected_outputs_are_silent, "smoke") {
    Engine engine;
    engine.prepare({});
    auto rig = identity(); rig.connections.clear();
    CHECK(engine.loadRig(rig, {}).empty());
    std::array<float, 4> input{0, 1, -1, 0.25f}, output{9, 9, 9, 9};
    const float* in[] = {input.data()}; float* out[] = {output.data()};
    engine.process({in, out, 4});
    for (auto value : output) CHECK(value == 0);
}

BESSEL_TEST(nonfinite_input_is_sanitized_and_counted, "smoke") {
    Engine engine;
    engine.prepare({});
    CHECK(engine.loadRig(identity(), {}).empty());
    std::array<float, 4> input{std::numeric_limits<float>::quiet_NaN(), 1,
                              std::numeric_limits<float>::infinity(), -0.25f}, output{};
    const float* in[] = {input.data()}; float* out[] = {output.data()};
    engine.process({in, out, 4});
    CHECK(output == (std::array<float, 4>{0, 1, 0, -0.25f}));
    CHECK(engine.stats().sanitizedInputSamples == 2);
    CHECK(engine.stats().nonFiniteOutputSamples == 0);
}

BESSEL_TEST(unprepared_engine_silences_without_crashing, "smoke") {
    Engine engine;
    std::array<float, 4> output{9, 9, 9, 9};
    float* out[] = {output.data()};
    engine.process({{}, out, 4});
    CHECK(output == (std::array<float, 4>{0, 0, 0, 0}));
    CHECK(engine.stats().invalidBlocks == 1);
}
