#include "JuceDeviceBackend.hpp"
#include "StandaloneBridge.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <array>
#include <limits>

using namespace bessel::desktop;
using namespace bessel::test;

BESSEL_TEST(standalone_real_backend_construction_and_configuration_leave_device_closed,
            "standalone") {
    BesselProcessor processor;
    JuceDeviceBackend backend(processor);
    {
        DeviceSession session(backend);
        CHECK(session.state() == DeviceSessionState::closed);
        CHECK(!backend.hasDevice());
        CHECK(!backend.isOpen());
        CHECK(!backend.isStreaming());
        CHECK(session.configure({}));
        CHECK(!backend.hasDevice());
        CHECK(!backend.isOpen());
        CHECK(!backend.isStreaming());
        session.disable();
        CHECK(!backend.hasDevice());
    }
    CHECK(!backend.hasDevice());
}

BESSEL_TEST(standalone_callback_actual_audio_permuted_inplace_and_oversize_without_allocation,
            "standalone") {
    BesselProcessor processor;
    StandaloneBridge bridge(processor);
    CHECK(bridge.prepare(48000, 16, 2, 2));
    CHECK(bridge.ready());
    CHECK(bridge.error().empty());
    std::array<float, 129> left{}, right{};
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = static_cast<float>(i) / 200;
        right[i] = -left[i];
    }
    const auto originalLeft = left, originalRight = right;
    const float *in[] = {left.data(), right.data()};
    float *out[] = {right.data(), left.data()};
    {
        AllocationProbe probe;
        bridge.audioDeviceIOCallbackWithContext(in, 2, out, 2, 129, {});
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    for (std::size_t i = 0; i < left.size(); ++i) {
        CHECK_NEAR(right[i], originalLeft[i], 1e-6);
        CHECK_NEAR(left[i], originalRight[i], 1e-6);
    }
    bridge.stop();
    CHECK(!bridge.ready());
    bridge.audioDeviceIOCallbackWithContext(in, 2, out, 2, 129, {});
    for (float v : left)
        CHECK(v == 0);
    for (float v : right)
        CHECK(v == 0);
}

BESSEL_TEST(standalone_callback_mono_stereo_missing_input_and_zero_frame, "standalone") {
    BesselProcessor processor;
    StandaloneBridge bridge(processor);
    CHECK(bridge.prepare(96000, 31, 1, 2));
    std::array<float, 129> mono{}, right{};
    mono.fill(.25f);
    const float *in[] = {mono.data()};
    float *out[] = {mono.data(), right.data()};
    {
        AllocationProbe probe;
        bridge.audioDeviceIOCallbackWithContext(in, 1, out, 2, 129, {});
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    for (std::size_t i = 0; i < mono.size(); ++i) {
        CHECK_NEAR(mono[i], .25f, 1e-6);
        CHECK_NEAR(right[i], .25f, 1e-6);
    }
    bridge.audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 129, {});
    for (float v : mono)
        CHECK(v == 0);
    for (float v : right)
        CHECK(v == 0);
    mono.fill(.8f);
    right.fill(.7f);
    bridge.audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 0, {});
    CHECK(mono[0] == .8f);
    CHECK(right[0] == .7f);
    bridge.stop();
}

BESSEL_TEST(standalone_bridge_invalid_prepare_and_wrong_channel_callback_are_safe, "standalone") {
    BesselProcessor processor;
    StandaloneBridge bridge(processor);
    CHECK(!bridge.prepare(std::numeric_limits<double>::quiet_NaN(), 128, 2, 2));
    CHECK(!bridge.prepare(48000, 0, 2, 2));
    CHECK(!bridge.prepare(48000, 128, 2, 1));
    CHECK(bridge.prepare(48000, 16, 2, 2));
    std::array<float, 8> data{};
    data.fill(1);
    float *output[] = {data.data()};
    bridge.audioDeviceIOCallbackWithContext(nullptr, 0, output, 1, 8, {});
    for (float v : data)
        CHECK(v == 0);
    bridge.stop();
    bridge.stop();
    CHECK(!bridge.ready());
}
