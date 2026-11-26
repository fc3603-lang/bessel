#include "bessel/desktop/host_contract.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"

#include <limits>

using namespace bessel::desktop;

// Rejecting or accepting any layout outside the explicit matrix is a contract break.
BESSEL_TEST(host_contract_layout_matrix, "host_contract") {
    for (std::uint32_t in = 0; in <= 4; ++in)
        for (std::uint32_t out = 0; out <= 4; ++out)
            for (std::uint32_t aux = 0; aux <= 4; ++aux) {
                const bool expected = aux <= 2 && ((in == 1 && out == 1) || (in == 1 && out == 2) ||
                                                   (in == 2 && out == 2));
                CHECK(isSupported({in, out, aux}) == expected);
            }
    CHECK(!isSupported({std::numeric_limits<std::uint32_t>::max(), 2, 0}));
}

// Catches wrong logical aux offsets, mono duplication, and accidental output clearing.
BESSEL_TEST(host_contract_maps_values_and_missing_inputs, "host_contract") {
    float mainL[]{1, 2}, mainR[]{3, 4}, auxL[]{5, 6}, auxR[]{7, 8};
    float outL[]{9, 10}, outR[]{11, 12};
    const float *main[]{mainL, mainR};
    const float *aux[]{auxL, auxR};
    float *outputs[]{outL, outR};
    for (BusLayout layout : {BusLayout{1, 1, 0},
                             {1, 2, 0},
                             {2, 2, 0},
                             {1, 1, 1},
                             {1, 2, 1},
                             {2, 2, 1},
                             {1, 1, 2},
                             {1, 2, 2},
                             {2, 2, 2}}) {
        auto mapped = mapBuses(layout, {main, layout.mainInputs}, {aux, layout.auxInputs},
                               {outputs, layout.mainOutputs}, 2);
        CHECK(mapped.valid);
        auto block = mapped.block();
        CHECK(block.inputs.size() == (layout.auxInputs ? 4 : 2));
        CHECK(block.outputs.size() == layout.mainOutputs);
        CHECK(block.frames == 2);
        CHECK(block.inputs[0][1] == 2);
        CHECK(block.inputs[1] == (layout.mainInputs == 2 ? mainR : nullptr));
        if (layout.auxInputs) {
            CHECK(block.inputs[2][0] == 5);
            CHECK(block.inputs[3] == (layout.auxInputs == 2 ? auxR : nullptr));
        }
        CHECK(block.outputs[0] == outL);
        CHECK(outL[0] == 9 && outR[1] == 12);
    }
    const float *nullInput[]{nullptr};
    auto missing = mapBuses({2, 2, 2}, {}, nullInput, outputs, 2);
    CHECK(missing.valid && missing.inputCount == 4);
    for (const auto *input : missing.block().inputs)
        CHECK(input == nullptr);
    auto zero = mapBuses({2, 2, 0}, main, {}, outputs, 0);
    CHECK(zero.valid && zero.block().frames == 0 && zero.block().outputs.size() == 2);
}

// Catches exposing invalid spans and mutating outputs during rejected mapping.
BESSEL_TEST(host_contract_rejects_bad_spans_without_output_writes, "host_contract") {
    float data[]{17, 19};
    const float *inputs[]{data, data, data};
    float *outputs[]{data, data, data};
    float *nullOutput[]{data, nullptr};
    const auto empty = [&](MappedBuses mapped) {
        CHECK(!mapped.valid);
        CHECK(mapped.block().inputs.empty());
        CHECK(mapped.block().outputs.empty());
        CHECK(mapped.block().frames == 0);
        CHECK(data[0] == 17 && data[1] == 19);
    };
    empty(mapBuses({2, 1, 0}, {}, {}, {outputs, 1}, 2));
    empty(mapBuses({1, 2, 0}, {inputs, 2}, {}, {outputs, 2}, 2));
    empty(mapBuses({2, 2, 1}, {}, {inputs, 2}, {outputs, 2}, 2));
    empty(mapBuses({2, 2, 0}, {}, {inputs, 1}, {outputs, 2}, 2));
    empty(mapBuses({2, 2, 0}, {}, {}, {outputs, 1}, 2));
    empty(mapBuses({2, 2, 0}, {}, {}, outputs, 2));
    empty(mapBuses({2, 2, 0}, {}, {}, nullOutput, 2));
    empty(mapBuses({1, 1, 0}, {}, {}, {}, 0));
}

// Pointer snapshots must survive mutation of the caller's arrays before processing.
BESSEL_TEST(host_contract_snapshots_inplace_permuted_pointers, "host_contract") {
    float left[]{1, 2}, right[]{3, 4};
    const float *inputs[]{left, right};
    float *outputs[]{right, left};
    auto mapped = mapBuses({2, 2, 0}, inputs, {}, outputs, 2);
    inputs[0] = nullptr;
    outputs[0] = nullptr;
    const auto block = mapped.block();
    CHECK(mapped.valid);
    CHECK(block.inputs[0] == left && block.inputs[1] == right);
    CHECK(block.outputs[0] == right && block.outputs[1] == left);
    CHECK(block.inputs[0][0] == 1 && block.inputs[1][1] == 4);
    auto copied = mapped;
    mapped.inputs[0] = nullptr;
    CHECK(copied.block().inputs[0] == left);
}

// Catches ignoring authoritative stopped/rewound host transport or accepting invalid BPM.
BESSEL_TEST(host_contract_external_clock_retains_valid_metadata, "host_contract") {
    HostClock clock;
    auto context = clock.resolve({150.0, 100, true, true}, 32);
    CHECK(context.tempo == 150 && context.samplePosition == 100 && context.playing);
    context = clock.resolve({{}, {}, {}, true}, 8);
    CHECK(context.samplePosition == 132 && context.tempo == 150 && context.playing);
    for (double invalid : {0.0, -1.0, 1000.1, std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()}) {
        context = clock.resolve({invalid, 7, false, true}, 16);
        CHECK(context.tempo == 150 && context.samplePosition == 7 && !context.playing);
        CHECK(!clock.tap(99));
    }
    context = clock.resolve({1000.0, -99, {}, true}, 0);
    CHECK(context.tempo == 1000 && context.samplePosition == 0 && !context.playing);
    context = clock.resolve({{}, {}, {}, true}, 16);
    CHECK(context.samplePosition == 0 && !context.playing);
    clock.reset();
    context = clock.resolve({{}, {}, {}, true}, 8);
    CHECK(context.tempo == 120 && context.samplePosition == 0 && !context.playing);
    CHECK(!clock.tap(90));
}

// Catches offline metadata leakage, wrong block-start positions, overflow and tap validation.
BESSEL_TEST(host_contract_internal_clock_tap_zero_and_saturation, "host_contract") {
    HostClock clock;
    CHECK(clock.tap(88));
    auto context = clock.resolve({999.0, 999, false, false}, 16);
    CHECK(context.tempo == 88 && context.samplePosition == 0 && context.playing);
    for (double invalid : {0.0, -5.0, 1001.0, std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()})
        CHECK(!clock.tap(invalid));
    context = clock.resolve({}, 0);
    CHECK(context.tempo == 88 && context.samplePosition == 16 && context.playing);
    context = clock.resolve({}, 1);
    CHECK(context.samplePosition == 16);
    clock.reset(std::numeric_limits<std::uint64_t>::max() - 2);
    CHECK(clock.tap(0.25));
    context = clock.resolve({}, 8);
    CHECK(context.samplePosition == std::numeric_limits<std::uint64_t>::max() - 2);
    CHECK(context.tempo == 0.25 && context.playing);
    context = clock.resolve({}, 8);
    CHECK(context.samplePosition == std::numeric_limits<std::uint64_t>::max());
    clock.reset(55);
    CHECK(clock.tap(90));
    context = clock.resolve({}, 1);
    CHECK(context.samplePosition == 55 && context.tempo == 90);
    clock.resolve({123.0, 300, false, true}, 4);
    context = clock.resolve({900.0, 900, false, false}, 4);
    CHECK(context.samplePosition == 300 && context.tempo == 123 && context.playing);
    CHECK(clock.tap(93));
}

// Linked global new/delete probe catches allocations and frees across all RT contract operations.
BESSEL_TEST(host_contract_operations_allocate_and_free_nothing, "host_contract") {
    float samples[]{1, 2};
    const float *inputs[]{samples};
    float *outputs[]{samples};
    HostClock clock;
    bool valid = true;
    std::size_t allocations{}, deallocations{};
    {
        bessel::test::AllocationProbe probe;
        for (unsigned i = 0; i < 1000; ++i) {
            auto mapped = mapBuses({1, 1, 0}, inputs, {}, outputs, 2);
            valid &= mapped.valid && mapped.block().inputs[0] == samples;
            clock.resolve({}, 2);
            valid &= clock.tap(91);
            clock.resolve({120.0, 0, false, true}, 0);
            valid &= !clock.tap(91);
            clock.reset();
            valid &= !mapBuses({2, 1, 0}, {}, {}, {}, 2).valid;
        }
        allocations = bessel::test::allocationCount;
        deallocations = bessel::test::deallocationCount;
    }
    CHECK(valid);
    CHECK(allocations == 0 && deallocations == 0);
}

// The Standalone's extra pairs: IN3-IN4 need a stereo IN2, OUT2-OUT4 follow
// the main pair at core channels 2-7.
BESSEL_TEST(host_contract_extra_pairs_layout_and_mapping, "host_contract") {
    CHECK(isSupported({2, 2, 2, 2, 3}) && isSupported({1, 1, 2, 2, 3}) && isSupported({1, 2, 0, 0, 3}));
    CHECK(!isSupported({2, 2, 1, 1, 0}) && !isSupported({2, 2, 0, 1, 0}));
    CHECK(!isSupported({2, 2, 2, 3, 0}) && !isSupported({2, 2, 2, 0, 4}));
    CHECK(interfaceAvailable(true, 1, {2, 2, 0}) && !interfaceAvailable(true, 2, {2, 2, 2}));
    CHECK(interfaceAvailable(true, 3, {2, 2, 2, 2, 0}) && !interfaceAvailable(false, 1, {2, 2, 2, 2, 0}));
    CHECK(!interfaceAvailable(true, -1, {2, 2, 2, 2, 3}));
    float a[]{1}, b[]{2}, c[]{3}, d[]{4}, e[]{5}, f[]{6};
    float o[8][1]{};
    const float *main[]{a, b}, *aux[]{c, d}, *extra[]{e, f, nullptr, nullptr};
    float *outs[]{o[0], o[1]}, *extraOuts[]{o[2], o[3], o[4], o[5], o[6], o[7]};
    auto mapped = mapBuses({2, 2, 2, 2, 3}, main, aux, extra, outs, extraOuts, nullptr, 1);
    CHECK(mapped.valid && mapped.inputCount == 8 && mapped.outputCount == 8);
    CHECK(mapped.inputs[4] == e && mapped.inputs[5] == f && mapped.inputs[6] == nullptr);
    CHECK(mapped.outputs[2] == o[2] && mapped.outputs[7] == o[7]);
    // Mono main output: core channel 1 is the spare.
    float *mono[]{o[0]};
    CHECK(!mapBuses({1, 1, 2, 2, 3}, {main, 1}, aux, extra, mono, extraOuts, nullptr, 1).valid);
    auto narrow = mapBuses({1, 1, 2, 2, 3}, {main, 1}, aux, extra, mono, extraOuts, o[0], 1);
    CHECK(narrow.valid && narrow.outputs[1] == o[0] && narrow.outputs[2] == o[2]);
    // The extra outputs must all be there; the plug-in overload refuses extras.
    float *gap[]{o[2], nullptr, o[4], o[5], o[6], o[7]};
    CHECK(!mapBuses({2, 2, 2, 2, 3}, main, aux, extra, outs, gap, nullptr, 1).valid);
    CHECK(!mapBuses({2, 2, 2, 0, 3}, main, aux, outs, 1).valid);
}
