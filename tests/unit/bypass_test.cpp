#include "bessel/engine/bypass.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <array>
#include <cmath>
#include <vector>
using namespace bessel;
using namespace bessel::test;
namespace {
// Triples the signal and, optionally, delays it by its declared latency.
struct Triple final : Processor {
    std::vector<float> line; std::size_t at{}; float scale{3};
    explicit Triple(std::size_t delay) : line(delay) {}
    void process(std::span<const ConstAudioPort> in, std::span<const AudioPort> out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            float x = in[0].channels[0][f];
            if (!line.empty()) { std::swap(x, line[at]); at = (at + 1) % line.size(); }
            out[0].channels[0][f] = scale * x;
        }
    }
    void reset() noexcept override { std::fill(line.begin(), line.end(), 0.f); at = 0; }
    bool setParameter(std::string_view id, float value) noexcept override {
        if (id != "scale") return false;
        scale = value; return true;
    }
};
ModuleDefinition triple(std::uint32_t latency) {
    ModuleDescriptor d;
    d.inputs = {{"in", 1, PortKind::audio}}; d.outputs = {{"out", 1, PortKind::audio}};
    d.latencyFrames = latency;
    return {std::move(d), std::make_unique<Triple>(latency)};
}
std::vector<float> run(Processor &p, std::vector<float> signal, std::uint32_t block) {
    for (std::size_t at = 0; at < signal.size(); at += block) { // In place.
        const float *ip = signal.data() + at; float *op = signal.data() + at;
        ConstAudioPort in{std::span<const float *const>(&ip, 1)}; AudioPort out{std::span<float *const>(&op, 1)};
        p.process({&in, 1}, {&out, 1}, static_cast<std::uint32_t>(std::min<std::size_t>(block, signal.size() - at)));
    }
    return signal;
}
}
BESSEL_TEST(bypass_crossfades_to_the_time_aligned_input_and_back, "bypass") {
    for (const std::uint32_t latency : {0u, 37u}) {
        auto module = makeBypassable(1, {48000, 128, 2}, triple(latency));
        CHECK(module.descriptor.latencyFrames == latency);
        CHECK(module.descriptor.parameters.size() == 1 && module.descriptor.parameters[0].id == "bypass");
        auto &p = *module.processor;
        // A ramp makes every sample identify its own time.
        std::vector<float> x(1024);
        for (std::size_t n = 0; n < x.size(); ++n) x[n] = static_cast<float>(n + 1);
        const auto dry = [&](std::size_t n) { return n < latency ? 0.f : x[n - latency]; };
        auto y = run(p, x, 128);
        for (std::size_t n = 0; n < x.size(); ++n) CHECK(y[n] == 3 * dry(n)); // Engaged: the module alone.
        p.reset();
        CHECK(p.setParameterSmooth("bypass", 1, 0));
        y = run(p, x, 100);
        // 64 frames of linear crossfade, then exactly the delayed input.
        for (std::size_t n = 0; n < x.size(); ++n) {
            const float wet = n + 1 >= bypassFadeFrames ? 0.f : 1 - static_cast<float>(n + 1) / bypassFadeFrames;
            CHECK_NEAR(y[n], dry(n) * (1 + 2 * wet), 1e-3f * (1 + std::abs(dry(n))));
            if (n >= bypassFadeFrames) CHECK(y[n] == dry(n));
        }
        // Back in: the module was kept running, so it is aligned at once.
        CHECK(p.setParameter("bypass", 0));
        y = run(p, x, 128);
        for (std::size_t n = bypassFadeFrames; n < x.size(); ++n) CHECK(y[n] == 3 * (n < latency ? x[x.size() - latency + n] : x[n - latency]));
        // reset() keeps the chosen state and clears the delay.
        CHECK(p.setParameter("bypass", 1)); p.reset();
        y = run(p, x, 128);
        for (std::size_t n = 0; n < x.size(); ++n) CHECK(y[n] == dry(n));
        // Other parameters reach the module; bad bypass values are refused.
        CHECK(p.setParameter("scale", 5) && !p.setParameter("bypass", .5f) && !p.setParameter("missing", 1));
        CHECK(p.setParameter("bypass", 0)); p.reset();
        y = run(p, x, 128);
        CHECK(y[latency + 10] == 5 * x[10]);
    }
}
BESSEL_TEST(bypass_rejects_unsuitable_modules_and_does_not_allocate, "bypass") {
    bool rejected = false;
    try { (void)makeBypassable(2, {}, triple(0)); } catch (const std::invalid_argument &) { rejected = true; }
    CHECK(rejected);
    rejected = false;
    try { (void)makeBypassable(1, {}, makeBypassable(1, {}, triple(0))); } catch (const std::invalid_argument &) { rejected = true; }
    CHECK(rejected);
    CHECK(bypassStateSamples(2, {48000, 128, 2}, 37) == 2 * (128 + 37));
    auto module = makeBypassable(1, {48000, 128, 2}, triple(37));
    std::array<float, 1000> buffer{};
    const float *ip = buffer.data(); float *op = buffer.data();
    ConstAudioPort in{std::span<const float *const>(&ip, 1)}; AudioPort out{std::span<float *const>(&op, 1)};
    std::size_t allocations, deallocations;
    {
        AllocationProbe probe;
        module.processor->process({&in, 1}, {&out, 1}, 1000);
        module.processor->setParameterSmooth("bypass", 1, 0);
        module.processor->process({&in, 1}, {&out, 1}, 1000);
        module.processor->reset();
        module.processor->process({&in, 1}, {&out, 1}, 0);
        allocations = allocationCount; deallocations = deallocationCount;
    }
    CHECK(allocations == 0); CHECK(deallocations == 0);
}
