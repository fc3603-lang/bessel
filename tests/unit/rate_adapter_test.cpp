#include "bessel/engine/rate_adapter.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
using namespace bessel;
using namespace bessel::test;
namespace {
constexpr double tau = 6.28318530717958647692;
// Inner test modules, each defined directly by what it does to the samples.
struct Through final : Processor {
    unsigned channels;
    explicit Through(unsigned c) : channels(c) {}
    void process(std::span<const ConstAudioPort> in, std::span<const AudioPort> out, std::uint32_t frames) noexcept override {
        for (unsigned c = 0; c < channels; ++c) std::copy_n(in[0].channels[c], frames, out[0].channels[c]);
    }
    void reset() noexcept override {}
};
struct Clip final : Processor { // Memoryless: any timing error shows as a wrong waveform.
    void process(std::span<const ConstAudioPort> in, std::span<const AudioPort> out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) out[0].channels[0][f] = std::tanh(3 * in[0].channels[0][f]);
    }
    void reset() noexcept override {}
};
struct Hold final : Processor { // Delays by a fixed number of its own frames.
    std::vector<float> line; std::size_t at{};
    explicit Hold(std::size_t frames) : line(frames) {}
    void process(std::span<const ConstAudioPort> in, std::span<const AudioPort> out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float x = in[0].channels[0][f];
            out[0].channels[0][f] = line[at]; line[at] = x; at = (at + 1) % line.size();
        }
    }
    void reset() noexcept override { std::fill(line.begin(), line.end(), 0.f); at = 0; }
};
ModuleDefinition definition(std::unique_ptr<Processor> processor, unsigned channels = 1) {
    ModuleDescriptor d;
    d.inputs = {{"in", channels, PortKind::audio}};
    d.outputs = {{"out", channels, PortKind::audio}};
    return {std::move(d), std::move(processor)};
}
std::vector<float> run(Processor &p, const std::vector<float> &input, const std::vector<unsigned> &blocks) {
    std::vector<float> output(input.size());
    std::size_t offset = 0, call = 0;
    while (offset < input.size()) {
        const auto frames = std::min<std::size_t>(blocks[call++ % blocks.size()], input.size() - offset);
        const float *ip = input.data() + offset; float *op = output.data() + offset;
        ConstAudioPort in{std::span<const float *const>(&ip, 1)}; AudioPort out{std::span<float *const>(&op, 1)};
        p.process({&in, 1}, {&out, 1}, static_cast<std::uint32_t>(frames));
        offset += frames;
    }
    return output;
}
std::vector<float> tone(double hz, double rate, std::size_t frames, double level = .5) {
    std::vector<float> x(frames);
    for (std::size_t n = 0; n < frames; ++n) x[n] = static_cast<float>(level * std::sin(tau * hz * static_cast<double>(n) / rate));
    return x;
}
double rmsDb(const std::vector<float> &x, std::size_t from) {
    double sum = 0;
    for (std::size_t n = from; n < x.size(); ++n) sum += double(x[n]) * x[n];
    return 10 * std::log10(sum / static_cast<double>(x.size() - from) + 1e-30);
}
}
BESSEL_TEST(rate_adapter_same_rate_returns_the_module_and_bad_rates_are_rejected, "rate_adapter") {
    ProcessSpec host{48000, 128, 2};
    CHECK(!needsRateAdapter(host, 48000) && rateAdapterLatencyFrames(host, 48000) == 0 &&
          rateAdapterStateSamples(2, host, 48000) == 0);
    CHECK(rateAdaptedSpec(host, 48000).maxBlockFrames == 128);
    auto raw = std::make_unique<Through>(1);
    auto *address = raw.get();
    auto same = makeRateAdaptedModule(1, host, 48000, [&](const ProcessSpec &inner) {
        CHECK(inner.sampleRate == 48000); return definition(std::move(raw)); });
    CHECK(same.processor.get() == address && same.descriptor.latencyFrames == 0);
    for (const double bad : {44100.5, 0., 2000., 800000.}) {
        bool rejected = false;
        try { (void)needsRateAdapter(host, bad); } catch (const std::invalid_argument &) { rejected = true; }
        CHECK(rejected);
    }
    bool rejected = false; // Width must match on both sides.
    try { (void)makeRateAdaptedModule(2, ProcessSpec{44100, 128, 2}, 48000,
              [](const ProcessSpec &) { return definition(std::make_unique<Through>(1), 1); });
    } catch (const std::invalid_argument &) { rejected = true; }
    CHECK(rejected);
}
BESSEL_TEST(rate_adapter_is_a_pure_reported_delay_across_the_audio_band, "rate_adapter") {
    for (const double rate : {44100., 88200., 96000., 192000., 32000.}) {
        ProcessSpec host{rate, 128, 2};
        ProcessSpec seen;
        auto module = makeRateAdaptedModule(1, host, 48000, [&](const ProcessSpec &inner) {
            seen = inner; return definition(std::make_unique<Through>(1)); });
        CHECK(seen.sampleRate == 48000 && seen.maxBlockFrames >= std::ceil(128 * 48000 / rate));
        const auto latency = module.descriptor.latencyFrames;
        CHECK(latency == rateAdapterLatencyFrames(host, 48000) && latency > 0);
        CHECK(latency / rate < .004); // Under 4 ms at every rate.
        // Passband: up to 0.8 of the lower Nyquist the output is the input,
        // delayed by exactly the reported latency.
        const double edge = .8 * std::min(rate, 48000.) / 2;
        for (const double hz : {82.4, 440., 2000., 6000., 12000., edge}) {
            if (hz > edge) continue;
            const auto frames = static_cast<std::size_t>(rate / 4);
            module.processor->reset();
            const auto out = run(*module.processor, tone(hz, rate, frames), {128});
            double worst = 0;
            for (std::size_t n = 4 * latency; n < frames; ++n)
                worst = std::max(worst, std::abs(out[n] - .5 * std::sin(tau * hz * (static_cast<double>(n) - latency) / rate)));
            CHECK(worst < .5 * 2e-3); // Within 0.02 dB and 0.1 degree.
        }
        // Nothing comes out before the delay has passed.
        module.processor->reset();
        std::vector<float> click(1024); click[0] = 1;
        const auto response = run(*module.processor, click, {128});
        double early = 0, peak = 0; std::size_t peakAt = 0;
        for (std::size_t n = 0; n < response.size(); ++n) {
            if (n + 3 * latency / 4 < latency && n < latency / 4) early = std::max(early, std::abs(double(response[n])));
            if (std::abs(response[n]) > peak) { peak = std::abs(response[n]); peakAt = n; }
        }
        CHECK(peakAt == latency && early < 1e-3);
    }
}
BESSEL_TEST(rate_adapter_rejects_what_the_other_rate_cannot_carry, "rate_adapter") {
    // 96 kHz host, 48 kHz model: 30 kHz does not exist at 48 kHz and must not
    // fold back as 18 kHz.
    auto down = makeRateAdaptedModule(1, ProcessSpec{96000, 128, 1}, 48000,
        [](const ProcessSpec &) { return definition(std::make_unique<Through>(1)); });
    CHECK(rmsDb(run(*down.processor, tone(30000, 96000, 48000), {128}), 2000) < -6 - 3 - 60);
    CHECK(rmsDb(run(*down.processor, tone(26000, 96000, 48000), {128}), 2000) < -6 - 3 - 55);
    // 44.1 kHz host, 48 kHz model: what the model adds above 22.05 kHz is
    // removed on the way back. The inner module here emits a 23 kHz tone.
    struct Whistle final : Processor {
        std::uint64_t n{};
        void process(std::span<const ConstAudioPort>, std::span<const AudioPort> out, std::uint32_t frames) noexcept override {
            for (std::uint32_t f = 0; f < frames; ++f) out[0].channels[0][f] = static_cast<float>(.5 * std::sin(tau * 23000 * static_cast<double>(n++) / 48000));
        }
        void reset() noexcept override { n = 0; }
    };
    auto up = makeRateAdaptedModule(1, ProcessSpec{44100, 128, 1}, 48000,
        [](const ProcessSpec &) { return definition(std::make_unique<Whistle>()); });
    CHECK(rmsDb(run(*up.processor, std::vector<float>(44100), {128}), 2000) < -6 - 3 - 55);
}
BESSEL_TEST(rate_adapter_runs_the_module_in_its_own_time_and_level, "rate_adapter") {
    // A 10 ms delay is 480 frames for the model and 441 for a 44.1 kHz host.
    ProcessSpec host{44100, 128, 1};
    auto held = makeRateAdaptedModule(1, host, 48000,
        [](const ProcessSpec &) { return definition(std::make_unique<Hold>(480)); });
    const auto latency = held.descriptor.latencyFrames;
    const auto out = run(*held.processor, tone(1000, 44100, 8820), {128});
    double worst = 0;
    for (std::size_t n = 441 + 4 * latency; n < out.size(); ++n)
        worst = std::max(worst, std::abs(out[n] - .5 * std::sin(tau * 1000 * (static_cast<double>(n) - latency - 441) / 44100)));
    CHECK(worst < 1e-3);
    // A memoryless clipper gives the waveform it would give at any rate:
    // tanh(3 x) of the delayed input. Its harmonics beyond the passband are
    // excluded by comparing only the first three odd partials of a 500 Hz tone.
    auto clipped = makeRateAdaptedModule(1, host, 48000,
        [](const ProcessSpec &) { return definition(std::make_unique<Clip>()); });
    const auto shift = clipped.descriptor.latencyFrames;
    const auto y = run(*clipped.processor, tone(500, 44100, 44100), {128});
    for (const int partial : {1, 3, 5}) {
        double re = 0, im = 0, expectedRe = 0, expectedIm = 0;
        for (std::size_t n = 22050; n < 44100; ++n) { // 250 whole periods.
            const double phase = tau * 500 * partial * static_cast<double>(n) / 44100;
            const double ideal = std::tanh(3 * .5 * std::sin(tau * 500 * (static_cast<double>(n) - shift) / 44100));
            re += y[n] * std::cos(phase); im += y[n] * std::sin(phase);
            expectedRe += ideal * std::cos(phase); expectedIm += ideal * std::sin(phase);
        }
        const double scale = std::hypot(expectedRe, expectedIm);
        CHECK(std::hypot(re - expectedRe, im - expectedIm) < scale * 2e-3);
    }
}
BESSEL_TEST(rate_adapter_block_size_reset_stereo_and_in_place_do_not_change_the_result, "rate_adapter") {
    ProcessSpec host{44100, 128, 2};
    auto module = makeRateAdaptedModule(1, host, 48000,
        [](const ProcessSpec &) { return definition(std::make_unique<Hold>(7)); });
    std::vector<float> input(6000);
    std::uint32_t seed = 12345;
    for (auto &x : input) { seed = seed * 1664525u + 1013904223u; x = static_cast<float>(seed >> 8) / 8388608.f - 1; }
    const auto whole = run(*module.processor, input, {128});
    module.processor->reset();
    const auto ragged = run(*module.processor, input, {1, 7, 128, 33, 2, 64, 500});
    module.processor->reset();
    const auto again = run(*module.processor, input, {128});
    CHECK(whole == again);
    for (std::size_t n = 0; n < input.size(); ++n) CHECK_NEAR(ragged[n], whole[n], 1e-6);
    // Two channels are independent, and exact in-place processing is supported.
    auto stereo = makeRateAdaptedModule(2, host, 48000,
        [](const ProcessSpec &) { return definition(std::make_unique<Through>(2), 2); });
    std::vector<float> left = tone(700, 44100, 4096), right = tone(1900, 44100, 4096, .25);
    const auto leftIn = left, rightIn = right;
    for (std::size_t at = 0; at < left.size(); at += 128) {
        std::array<const float *, 2> ip{left.data() + at, right.data() + at};
        std::array<float *, 2> op{left.data() + at, right.data() + at};
        ConstAudioPort in{ip}; AudioPort out{op};
        stereo.processor->process({&in, 1}, {&out, 1}, 128);
    }
    const auto latency = stereo.descriptor.latencyFrames;
    for (std::size_t n = 4 * latency; n < left.size(); ++n) {
        CHECK_NEAR(left[n], leftIn[n - latency], 1e-3);
        CHECK_NEAR(right[n], rightIn[n - latency], 1e-3);
    }
}
BESSEL_TEST(rate_adapter_process_and_reset_do_not_allocate_or_deallocate, "rate_adapter") {
    for (const double rate : {44100., 96000.}) {
        auto module = makeRateAdaptedModule(2, ProcessSpec{rate, 512, 2}, 48000,
            [](const ProcessSpec &) { return definition(std::make_unique<Through>(2), 2); });
        std::array<float, 4097> left{}, right{}; left[0] = 1;
        std::array<const float *, 2> ip{left.data(), right.data()}; std::array<float *, 2> op{left.data(), right.data()};
        ConstAudioPort in{ip}; AudioPort out{op};
        std::size_t allocations, deallocations;
        {
            AllocationProbe probe;
            module.processor->process({&in, 1}, {&out, 1}, 0);
            module.processor->process({&in, 1}, {&out, 1}, 4097);
            module.processor->reset();
            module.processor->process({&in, 1}, {&out, 1}, 1);
            module.processor->process({&in, 1}, {&out, 1}, 4097);
            allocations = allocationCount; deallocations = deallocationCount;
        }
        CHECK(allocations == 0); CHECK(deallocations == 0);
    }
}
