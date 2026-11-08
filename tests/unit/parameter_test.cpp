#include "support/test_modules.hpp"
#include <limits>
using namespace bessel;
using namespace bessel::test;
static RigDocument gainRig() {
    auto r = identity();
    r.nodes.push_back(node("g", "gain"));
    r.connections = {wire("i", "g"), wire("g", "o")};
    return r;
}
BESSEL_TEST(parameter_events_exact_across_segments, "parameters") {
    Engine e;
    e.prepare({48000, 31, 8});
    CHECK(e.loadRig(gainRig(), {}).empty());
    std::vector<ParameterEvent> events = {{"g", "gain", 2, 0},
                                          {"g", "gain", -1, 30},
                                          {"g", "gain", 0.25f, 31},
                                          {"g", "gain", 3, 128},
                                          {"g", "gain", 0.5f, 4096}};
    auto out = run(e, {std::vector<float>(4097, 1)}, 1, events)[0];
    for (unsigned i = 0; i < 4097; ++i)
        CHECK_NEAR(out[i], i < 30 ? 2 : i < 31 ? -1 : i < 128 ? 0.25f : i < 4096 ? 3 : 0.5f, 1e-6);
    CHECK(e.stats().invalidEvents == 0);
}
BESSEL_TEST(parameter_invalid_event_policy_and_zero_frames, "parameters") {
    Engine e;
    e.prepare({48000, 2, 8});
    CHECK(e.loadRig(gainRig(), {}).empty());
    std::vector<ParameterEvent> zero = {{"g", "gain", 9, 0}};
    run(e, {{}}, 1, zero);
    CHECK(e.stats().invalidEvents == 0);
    CHECK(e.stats().processedFrames == 0);
    checkSignal(run(e, {{1}})[0], {1});
    std::vector<ParameterEvent> events = {{"missing", "gain", 2, 0},
                                          {"g", "bad", 2, 0},
                                          {"g", "gain", std::numeric_limits<float>::infinity(), 0},
                                          {"g", "gain", 2, 1},
                                          {"g", "gain", 3, 0},
                                          {"g", "gain", 4, 4}};
    checkSignal(run(e, {{1, 1, 1, 1}}, 1, events)[0], {1, 2, 2, 2});
    CHECK(e.stats().invalidEvents == 5);
    checkSignal(run(e, {{1}})[0], {2});
}
BESSEL_TEST(parameter_descriptors_and_sample_offset_gain_ramp, "parameters") {
    const auto module = makeBuiltinRegistry().create(node("g", "gain"), {});
    CHECK(module.descriptor.parameters.size() == 2);
    CHECK(module.descriptor.parameters[0].id == "gain");
    CHECK(module.descriptor.parameters[0].unit == "linear");
    CHECK(module.descriptor.parameters[0].minimum == -16);
    CHECK(module.descriptor.parameters[0].maximum == 16);
    CHECK(module.descriptor.parameters[0].schemaVersion == 1);
    auto rig = gainRig();
    rig.nodes.back().gain = 0;
    Engine e;
    e.prepare({48000, 2, 8});
    CHECK(e.loadRig(rig, {}).empty());
    const ParameterEvent event[] = {{"g", "gain", 1, 2, 4}};
    checkSignal(run(e, {{1, 1, 1, 1, 1, 1, 1}}, 1, event)[0], {0, 0, .25f, .5f, .75f, 1, 1});
}
BESSEL_TEST(parameter_bypass_and_range_rejection_use_declared_targets, "parameters") {
    Engine e;
    e.prepare({});
    auto rig = gainRig();
    rig.nodes.back().gain = .25f;
    CHECK(e.loadRig(rig, {}).empty());
    const ParameterEvent events[] = {{"g", "bypass", 1, 1},
                                     {"g", "bypass", 0, 3},
                                     {"g", "gain", 17, 4},
                                     {"g", "bypass", .5f, 4}};
    checkSignal(run(e, {{1, 1, 1, 1, 1}}, 1, events)[0], {.25f, 1, 1, .25f, .25f});
    CHECK(e.stats().invalidEvents == 2);
}
