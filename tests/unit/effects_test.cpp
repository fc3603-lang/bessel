#include "bessel/control/control_runtime.hpp"
#include "bessel/modules/effects.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_modules.hpp"

#include <cmath>
#include <numbers>

using namespace bessel;
using namespace bessel::test;

namespace {
RigDocument effectRig(const std::string &type, std::uint32_t channels = 1) {
    auto rig = identity(channels);
    auto fx = node("fx", "gain", channels);
    fx.typeId = type;
    rig.nodes.insert(rig.nodes.begin() + 1, fx);
    rig.connections = {wire("i", "fx"), wire("fx", "o")};
    return rig;
}
struct Rendered {
    Engine engine;
    explicit Rendered(const std::string &type, std::uint32_t channels = 1, double rate = 48000) {
        engine.prepare({rate, 128, 8});
        CHECK(engine.loadRig(effectRig(type, channels), {}).empty());
    }
    std::vector<std::vector<float>> run(const std::vector<std::vector<float>> &input,
                                        std::vector<ParameterEvent> events = {}) {
        return bessel::test::run(engine, input, static_cast<std::uint32_t>(input.size()), events);
    }
};
ParameterEvent set(std::string_view id, float value) { return {"fx", id, value, 0, 0}; }
std::vector<float> sine(double hz, double rate, std::size_t frames, float amplitude = .25f) {
    std::vector<float> out(frames);
    for (std::size_t n = 0; n < frames; ++n)
        out[n] = amplitude * static_cast<float>(std::sin(2 * std::numbers::pi * hz * n / rate));
    return out;
}
// Steady-state gain in dB, measured over the final whole periods.
double gainDb(Rendered &r, double hz, double rate, std::vector<ParameterEvent> events) {
    const auto period = rate / hz;
    const auto frames = static_cast<std::size_t>(std::max(rate, 40 * period));
    const auto input = sine(hz, rate, frames);
    const auto output = r.run({input}, std::move(events))[0];
    const auto window = static_cast<std::size_t>(std::floor(std::floor(frames / 4 / period) * period));
    double in = 0, out = 0;
    for (std::size_t n = frames - window; n < frames; ++n) {
        in += static_cast<double>(input[n]) * input[n];
        out += static_cast<double>(output[n]) * output[n];
    }
    return 10 * std::log10(out / in);
}
} // namespace

// The descriptor, the static definitions and the builtin catalog must agree,
// or an editor would show ranges the audio module does not accept.
BESSEL_TEST(effects_catalog_matches_compiled_descriptors, "effects") {
    CHECK(effectTypes().size() == 3);
    CHECK(effectParameters("utility.gain").empty() && effectParameters("unknown").empty());
    for (const auto &type : effectTypes()) {
        RigPreset preset;
        preset.graph = effectRig(std::string(type.typeId), 2);
        const auto compiled = compileRig(preset.graph, {}, {});
        CHECK(compiled);
        const auto catalog = compiled.plan->parameterCatalog();
        const auto definitions = effectParameters(type.typeId);
        CHECK(!definitions.empty() && catalog.size() == definitions.size());
        CHECK(definitions.back().id == "bypass" && definitions.back().discrete);
        for (std::size_t i = 0; i < catalog.size(); ++i) {
            CHECK(catalog[i].address == ParameterAddress{"fx", definitions[i].id});
            CHECK(catalog[i].definition == definitions[i]);
            CHECK(catalog[i].initialValue == definitions[i].defaultValue);
        }
        CHECK(compiled.plan->matchesParameterCatalog(makeBuiltinCatalog(preset)));
        CHECK(compiled.plan->latencyFrames() == 0);
        CHECK(compileControl(preset, catalog));
    }
}

// out = in + mix * delayed, line = in + feedback * delayed: exact taps only.
BESSEL_TEST(effects_delay_impulse_taps_feedback_and_channel_isolation, "effects") {
    Rendered r("delay.digital", 2);
    std::vector<float> impulse(2000, 0.f), silence(2000, 0.f);
    impulse[0] = 1;
    const auto out = r.run({impulse, silence},
                           {set("time", 10), set("feedback", .5f), set("mix", .25f)});
    for (std::size_t n = 0; n < impulse.size(); ++n) {
        const float expected = n == 0 ? 1 : n == 480 ? .25f : n == 960 ? .125f : n == 1440 ? .0625f
                             : n == 1920 ? .03125f : 0;
        CHECK_NEAR(out[0][n], expected, 1e-7);
        CHECK(out[1][n] == 0); // The other channel has its own line.
    }
    r.engine.reset();
    const auto afterReset = r.run({silence, silence});
    for (auto sample : afterReset[0]) CHECK(sample == 0);
    CHECK(r.engine.tailFrames() == 480000);
    // Default time is 350 ms; out-of-range values are refused, not clamped.
    Rendered defaults("delay.digital");
    std::vector<float> longImpulse(17000, 0.f);
    longImpulse[0] = 1;
    const auto stats = defaults.engine.stats().invalidEvents;
    const auto plain = defaults.run({longImpulse}, {set("time", 2500), set("mix", 1.5f), set("feedback", .96f)});
    CHECK(defaults.engine.stats().invalidEvents == stats + 3);
    CHECK_NEAR(plain[0][16800], .3f, 1e-7);
    CHECK(plain[0][16799] == 0 && plain[0][480] == 0);
}

// A time change while audio is running crossfades between taps: a settled DC
// signal must stay settled instead of dropping out or repeating old material.
BESSEL_TEST(effects_delay_time_change_crossfades_and_bypass_is_click_free, "effects") {
    Rendered r("delay.digital");
    const std::vector<float> dc(4800, .5f);
    auto out = r.run({dc}, {set("time", 5), set("feedback", 0), set("mix", 1)});
    CHECK_NEAR(out[0][239], .5f, 1e-7);
    CHECK_NEAR(out[0][240], 1, 1e-7);
    out = r.run({dc}, {set("time", 50)}); // Old tap 240, new tap 2400: both already carry DC.
    for (auto sample : out[0]) CHECK_NEAR(sample, 1, 1e-6);
    out = r.run({dc}, {set("bypass", 1)});
    for (std::size_t n = 1; n < out[0].size(); ++n) {
        CHECK(out[0][n] <= out[0][n - 1] + 1e-7f); // Monotonic 64-frame fade to dry.
        if (n >= 64) CHECK(out[0][n] == .5f);
    }
    CHECK(out[0][0] < 1 && out[0][0] > .98f);
    out = r.run({dc}, {set("bypass", 0)});
    CHECK_NEAR(out[0][100], 1, 1e-6); // The line kept running while bypassed.
}

// Checked against the design intent, not the coefficient formulas: a peaking
// band has exactly its gain at the centre, shelves reach theirs away from it.
BESSEL_TEST(effects_eq_flat_identity_and_band_gains_at_three_sample_rates, "effects") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        Rendered flat("eq.three_band", 1, rate);
        std::vector<float> input(4096);
        for (std::size_t n = 0; n < input.size(); ++n)
            input[n] = static_cast<float>(std::sin(n * .37) * .4 + std::sin(n * .011) * .3);
        const auto same = flat.run({input});
        for (std::size_t n = 0; n < input.size(); ++n) CHECK_NEAR(same[0][n], input[n], 2e-6);

        Rendered mid("eq.three_band", 1, rate);
        CHECK_NEAR(gainDb(mid, 1000, rate, {set("mid", 6), set("mid_freq", 1000)}), 6, .02);
        Rendered cut("eq.three_band", 1, rate);
        CHECK_NEAR(gainDb(cut, 2500, rate, {set("mid", -12), set("mid_freq", 2500)}), -12, .02);
        Rendered farFromMid("eq.three_band", 1, rate);
        CHECK(std::abs(gainDb(farFromMid, 60, rate, {set("mid", 6), set("mid_freq", 1000)})) < .1);

        Rendered low("eq.three_band", 1, rate);
        CHECK_NEAR(gainDb(low, 25, rate, {set("low", 6)}), 6, .3);
        Rendered lowHigh("eq.three_band", 1, rate);
        CHECK(std::abs(gainDb(lowHigh, 6000, rate, {set("low", 6)})) < .1);
        Rendered lowCorner("eq.three_band", 1, rate);
        CHECK_NEAR(gainDb(lowCorner, eqLowShelfHz, rate, {set("low", 6)}), 3, .1); // Half gain at the corner.

        Rendered high("eq.three_band", 1, rate);
        CHECK_NEAR(gainDb(high, 16000, rate, {set("high", -9)}), -9, .4);
        Rendered highLow("eq.three_band", 1, rate);
        CHECK(std::abs(gainDb(highLow, 100, rate, {set("high", -9)})) < .1);
    }
    // Smoothed changes must land exactly on the requested response.
    Rendered ramped("eq.three_band");
    ParameterEvent event{"fx", "mid", 6, 0, 64};
    const auto warm = ramped.run({sine(800, 48000, 4800)}, {event});
    CHECK(std::isfinite(warm[0].back()));
    CHECK_NEAR(gainDb(ramped, 800, 48000, {}), 6, .02);
    const auto stats = ramped.engine.stats().invalidEvents;
    ramped.run({{0, 0}}, {set("low", 16), set("mid_freq", 100)});
    CHECK(ramped.engine.stats().invalidEvents == stats + 2);
}

BESSEL_TEST(effects_gate_opens_holds_releases_and_links_channels, "effects") {
    const auto rate = 48000.0;
    const auto ms = [&](double value) { return static_cast<std::size_t>(value * rate / 1000); };
    Rendered r("dynamics.gate");
    std::vector<float> input(ms(1100), .001f); // -60 dB after the first 100 ms.
    std::fill_n(input.begin(), ms(100), .1f);  // -20 dB, above the -40 dB threshold.
    const auto out = r.run({input}, {set("threshold", -40), set("attack", 1), set("hold", 50),
                                     set("release", 120)});
    CHECK(out[0][0] < .01f);                        // Starts closed, opens smoothly.
    CHECK_NEAR(out[0][ms(20)], .1f, 1e-5);          // Fully open well after the 1 ms attack.
    CHECK_NEAR(out[0][ms(100) + ms(60)], .001f, 2e-5); // Detector decay plus hold keep it open.
    CHECK(out[0][ms(100) + ms(250)] < .0005f);      // Releasing.
    CHECK(out[0].back() < 2e-6f);                   // Closed.
    for (std::size_t n = ms(101); n + 1 < out[0].size(); ++n)
        CHECK(out[0][n + 1] <= out[0][n] + 1e-9f);  // No reopening or chatter.

    // A signal that never reaches the threshold is never let through.
    Rendered quiet("dynamics.gate");
    const auto closed = quiet.run({std::vector<float>(4800, .001f)}, {set("threshold", -40)});
    for (auto sample : closed[0]) CHECK(sample == 0);
    // One loud channel opens both: the stereo image is not gated apart.
    Rendered stereo("dynamics.gate", 2);
    const auto linked = stereo.run({std::vector<float>(4800, .1f), std::vector<float>(4800, .0005f)},
                                   {set("threshold", -40)});
    CHECK_NEAR(linked[1].back(), .0005f, 1e-7);
    // Bypass passes the quiet signal untouched after its 64-frame fade.
    const auto bypassed = quiet.run({std::vector<float>(4800, .001f)}, {set("bypass", 1)});
    CHECK(bypassed[0][63] == .001f && bypassed[0].back() == .001f);
    const auto stats = quiet.engine.stats().invalidEvents;
    quiet.run({{0, 0}}, {set("threshold", 1), set("release", 1), set("bypass", .5f), set("nope", 0)});
    CHECK(quiet.engine.stats().invalidEvents == stats + 4);
}

// Catch any allocation or release on the audio path, including parameter
// changes, bypass, reset and blocks larger than the prepared size.
BESSEL_TEST(effects_process_parameters_and_reset_do_not_allocate, "effects") {
    for (const auto &type : effectTypes()) {
        NodeSpec spec = node("fx", "gain", 2);
        spec.typeId = std::string(type.typeId);
        auto module = makeBuiltinRegistry().create(spec, {48000, 128, 8});
        std::vector<float> left(4097, .1f), right(4097, -.1f), outLeft(4097), outRight(4097);
        const float *inputs[] = {left.data(), right.data()};
        float *outputs[] = {outLeft.data(), outRight.data()};
        const ConstAudioPort in{inputs};
        const AudioPort out{outputs};
        const auto definitions = effectParameters(type.typeId);
        std::size_t allocations, deallocations;
        {
            AllocationProbe probe;
            module.processor->process({&in, 1}, {&out, 1}, 0);
            module.processor->process({&in, 1}, {&out, 1}, 4097);
            for (const auto &definition : definitions) {
                CHECK(module.processor->setParameterSmooth(definition.id, definition.maximum, 64));
                CHECK(module.processor->setParameter(definition.id, definition.minimum));
                CHECK(!module.processor->setParameter(definition.id, definition.maximum + 1));
            }
            module.processor->process({&in, 1}, {&out, 1}, 4097);
            module.processor->reset();
            // In-place use: the engine may pass the same buffers both ways.
            float *inPlace[] = {left.data(), right.data()};
            const AudioPort alias{inPlace};
            module.processor->process({&in, 1}, {&alias, 1}, 4097);
            allocations = allocationCount;
            deallocations = deallocationCount;
        }
        CHECK(allocations == 0);
        CHECK(deallocations == 0);
        for (auto sample : left) CHECK(std::isfinite(sample));
    }
}
