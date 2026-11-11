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
    CHECK(effectTypes().size() == 7);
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

namespace {
// Amplitude of one frequency over the final `window` frames (single-bin DFT).
double component(const std::vector<float> &signal, double hz, double rate, std::size_t window) {
    double re = 0, im = 0;
    for (std::size_t n = signal.size() - window; n < signal.size(); ++n) {
        const double phase = 2 * std::numbers::pi * hz * static_cast<double>(n) / rate;
        re += signal[n] * std::cos(phase);
        im += signal[n] * std::sin(phase);
    }
    return 2 * std::hypot(re, im) / static_cast<double>(window);
}
double db(double ratio) { return 20 * std::log10(ratio); }
double rms(const std::vector<float> &signal, std::size_t begin, std::size_t count) {
    double sum = 0;
    for (std::size_t n = begin; n < begin + count; ++n) sum += static_cast<double>(signal[n]) * signal[n];
    return std::sqrt(sum / static_cast<double>(count));
}
// Deterministic noise confined to low frequencies (two one-pole low-passes).
std::vector<float> lowNoise(std::size_t frames, std::size_t active, double rate, double hz) {
    std::vector<float> out(frames, 0.f);
    std::uint32_t seed = 12345;
    const double k = 1 - std::exp(-2 * std::numbers::pi * hz / rate);
    double a = 0, b = 0;
    for (std::size_t n = 0; n < active; ++n) {
        seed = seed * 1664525u + 1013904223u;
        a += k * ((static_cast<double>(seed >> 8) / 8388608.0 - 1.0) - a);
        b += k * (a - b);
        out[n] = static_cast<float>(b);
    }
    return out;
}
} // namespace

// A quiet signal stays linear (gain = drive + level), a loud one is limited to
// the level, the clipper is symmetric (odd harmonics only) and oversampling
// keeps folded-back harmonics out of the audible band.
BESSEL_TEST(effects_drive_gain_ceiling_symmetry_and_aliasing, "effects") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const auto span = static_cast<std::size_t>(rate / 10); // Whole periods at every rate.
        Rendered quiet("drive.overdrive", 1, rate);
        const auto small = sine(1000, rate, static_cast<std::size_t>(rate), 1e-4f);
        const auto linear = quiet.run({small}, {set("drive", 20), set("level", -6), set("tone", 12000)});
        // 1 kHz sits between the 120 Hz bass cut (-0.06 dB) and the tone filter.
        CHECK_NEAR(db(component(linear[0], 1000, rate, span) / 1e-4), 14, .25);

        Rendered loud("drive.overdrive", 1, rate);
        const auto clipped = loud.run({sine(1000, rate, static_cast<std::size_t>(rate), .5f)},
                                      {set("drive", 36), set("level", -6), set("tone", 12000)});
        float peak = 0;
        for (auto sample : clipped[0]) peak = std::max(peak, std::abs(sample));
        const double ceiling = std::pow(10.0, -6.0 / 20);
        CHECK(peak < ceiling * 1.35 && peak > ceiling * .8); // Bounded by the level, filter ripple aside.
        const double first = component(clipped[0], 1000, rate, span);
        CHECK(component(clipped[0], 3000, rate, span) > first * .2);  // Square-like: strong third.
        CHECK(component(clipped[0], 2000, rate, span) < first * 1e-4); // No even harmonics.
        CHECK(std::abs(component(clipped[0], 0, rate, span)) < 1e-4);  // No DC.
    }
    // 5 kHz driven hard at 48 kHz: without oversampling the 9th harmonic
    // (45 kHz) would fold to 3 kHz at roughly -25 dB; it must be far below.
    Rendered alias("drive.overdrive");
    const auto out = alias.run({sine(5000, 48000, 48000, .5f)}, {set("drive", 20), set("tone", 12000)});
    const double first = component(out[0], 5000, 48000, 4800);
    CHECK(component(out[0], 15000, 48000, 4800) > first * .05); // Real harmonics are kept.
    CHECK(db(component(out[0], 3000, 48000, 4800) / first) < -60);
    CHECK(db(component(out[0], 13000, 48000, 4800) / first) < -45); // 7th (35 kHz) folded.
    // The bass cut removes lows before clipping; tone removes highs after it.
    Rendered bass("drive.overdrive");
    const auto low = bass.run({sine(30, 48000, 48000, 1e-4f)}, {set("drive", 20), set("level", -6), set("tone", 12000)});
    CHECK_NEAR(db(component(low[0], 30, 48000, 9600) / 1e-4), 14 - 12.3, .3);
    Rendered dark("drive.overdrive");
    const auto high = dark.run({sine(4000, 48000, 48000, 1e-4f)}, {set("drive", 20), set("level", -6), set("tone", 1000)});
    CHECK(db(component(high[0], 4000, 48000, 4800) / 1e-4) < 14 - 10);
    const auto stats = dark.engine.stats().invalidEvents;
    dark.run({{0, 0}}, {set("drive", 37), set("tone", 100), set("level", 7)});
    CHECK(dark.engine.stats().invalidEvents == stats + 3);
}

// Static curve: out = threshold + (in - threshold) / ratio above the
// threshold, untouched below. Attack and release are 63 % time constants.
BESSEL_TEST(effects_compressor_static_curve_timing_and_linking, "effects") {
    const double rate = 48000;
    const std::vector<ParameterEvent> setup{set("threshold", -20), set("ratio", 4), set("attack", 5),
                                            set("release", 100)};
    Rendered r("dynamics.compressor");
    // Steady -8 dB level: 12 dB over -> 3 dB over after 4:1, i.e. -17 dB.
    const float level = std::pow(10.f, -8.f / 20);
    auto out = r.run({std::vector<float>(48000, level)}, setup);
    CHECK_NEAR(db(out[0].back()), -17, .01);
    // Attack: after 5 ms the reduction has covered 63.2 % of its 9 dB.
    CHECK_NEAR(db(out[0][239] / level), -9 * (1 - std::exp(-1.0)), .1);
    CHECK(out[0][0] > level * .99f); // Starts from no reduction: nothing is cut in advance.
    // Release: 100 ms after the level falls below the threshold, about 37 % remains.
    const float under = std::pow(10.f, -30.f / 20);
    out = r.run({std::vector<float>(144000, under)});
    CHECK_NEAR(db(out[0][4800] / under), -9 * std::exp(-1.0), .35);
    CHECK(out[0].back() == under); // Fully recovered: exactly unity gain again.
    for (std::size_t n = 1; n < out[0].size(); ++n) CHECK(out[0][n] >= out[0][n - 1]);

    // A sine settles close to the same curve (its peak drives the detector).
    Rendered tone("dynamics.compressor");
    const auto sineOut = tone.run({sine(1000, rate, 48000, level)}, setup);
    float peak = 0;
    for (std::size_t n = 43200; n < 48000; ++n) peak = std::max(peak, std::abs(sineOut[0][n]));
    CHECK_NEAR(db(peak), -17, .3);
    // Below the threshold and at ratio 1 the signal is untouched, bit for bit.
    Rendered below("dynamics.compressor");
    const auto quietIn = sine(440, rate, 4800, .05f);
    const auto quietOut = below.run({quietIn}, setup);
    for (std::size_t n = 0; n < quietIn.size(); ++n) CHECK(quietOut[0][n] == quietIn[n]);
    Rendered unity("dynamics.compressor");
    const auto loudIn = sine(440, rate, 4800, .9f);
    const auto unityOut = unity.run({loudIn}, {set("threshold", -40), set("ratio", 1)});
    for (std::size_t n = 0; n < loudIn.size(); ++n) CHECK(unityOut[0][n] == loudIn[n]);
    // Make-up gain is plain gain; the loud channel sets the reduction of both.
    Rendered stereo("dynamics.compressor", 2);
    auto events = setup;
    events.push_back({"fx", "makeup", 6, 0, 0});
    const auto linked = stereo.run({std::vector<float>(48000, level), std::vector<float>(48000, .01f)}, events);
    CHECK_NEAR(db(linked[0].back()), -11, .01);
    CHECK_NEAR(db(linked[1].back() / .01), -3, .01);
    const auto stats = stereo.engine.stats().invalidEvents;
    stereo.run({{0, 0}, {0, 0}}, {set("ratio", .5f), set("threshold", 1), set("makeup", 25), set("attack", 0)});
    CHECK(stereo.engine.stats().invalidEvents == stats + 4);
}

// With no depth the wet path is a plain 7 ms delay. With depth the pitch
// swings by exactly f * 2 * pi * rate * depth, the derivative of the delay.
BESSEL_TEST(effects_chorus_centre_delay_pitch_swing_and_stereo, "effects") {
    const double rate = 48000;
    Rendered still("modulation.chorus", 2);
    std::vector<float> input(4800);
    for (std::size_t n = 0; n < input.size(); ++n) input[n] = static_cast<float>(std::sin(n * .21) * .4);
    auto out = still.run({input, input}, {set("depth", 0), set("mix", 1)});
    for (std::size_t n = 0; n < input.size(); ++n) {
        CHECK(out[0][n] == (n < 336 ? 0.f : input[n - 336]));
        CHECK(out[1][n] == out[0][n]);
    }
    Rendered dry("modulation.chorus");
    out = dry.run({input}, {set("mix", 0)});
    for (std::size_t n = 0; n < input.size(); ++n) CHECK(out[0][n] == input[n]);

    // Vibrato: measure the period between rising zero crossings of a 1 kHz tone.
    Rendered vibrato("modulation.chorus", 2);
    const auto carrier = sine(1000, rate, 96000, .5f);
    out = vibrato.run({carrier, carrier}, {set("rate", 2), set("depth", 2), set("mix", 1)});
    const double swing = 1000 * 2 * std::numbers::pi * 2 * .002; // 25.13 Hz
    for (std::size_t channel = 0; channel < 2; ++channel) {
        std::vector<double> crossings;
        for (std::size_t n = 4800; n + 1 < out[channel].size(); ++n)
            if (out[channel][n] < 0 && out[channel][n + 1] >= 0)
                crossings.push_back(static_cast<double>(n) + out[channel][n] / (out[channel][n] - out[channel][n + 1]));
        double lowest = 1e9, highest = 0;
        for (std::size_t i = 1; i < crossings.size(); ++i) {
            const double hz = rate / (crossings[i] - crossings[i - 1]);
            lowest = std::min(lowest, hz);
            highest = std::max(highest, hz);
        }
        CHECK_NEAR(highest, 1000 + swing, 1.0);
        CHECK_NEAR(lowest, 1000 - swing, 1.0);
        // Over whole LFO cycles (24000 frames each) the average pitch is unchanged.
        std::size_t from = 0, to = 0;
        while (crossings[from] < 24000) ++from;
        while (crossings[to] < 72000) ++to;
        CHECK_NEAR((crossings[to] - crossings[from]) / static_cast<double>(to - from), 48.0, .001);
    }
    bool differs = false; // Quarter-cycle LFO offset widens identical inputs.
    for (std::size_t n = 4800; n < out[0].size(); ++n) differs |= std::abs(out[0][n] - out[1][n]) > .05f;
    CHECK(differs);
    const auto stats = vibrato.engine.stats().invalidEvents;
    vibrato.run({{0, 0}, {0, 0}}, {set("rate", 11), set("depth", 5.5f), set("mix", -.1f)});
    CHECK(vibrato.engine.stats().invalidEvents == stats + 3);
}

// The decay parameter is the 60 dB decay time: level measured half a decay
// time apart must differ by 30 dB. Checked on the wet signal alone.
BESSEL_TEST(effects_reverb_decay_time_damping_predelay_and_dry_path, "effects") {
    const double rate = 48000;
    const auto window = static_cast<std::size_t>(rate * .2);
    for (const float decay : {1.f, 3.f}) {
        const auto frames = static_cast<std::size_t>(rate * (decay * .5 + 1));
        Rendered r("reverb.room", 2);
        const auto burst = lowNoise(frames, 2400, rate, 600);
        const auto out = r.run({burst, burst}, {set("decay", decay), set("damping", 16000), set("mix", 1),
                                               set("predelay", 0)});
        const auto early = static_cast<std::size_t>(rate * .4);
        const auto late = early + static_cast<std::size_t>(rate * decay * .5);
        for (std::size_t channel = 0; channel < 2; ++channel) // The burst is over: output is wet only.
            CHECK_NEAR(db(rms(out[channel], late, window) / rms(out[channel], early, window)), -30, 2.5);
        bool differs = false; // Left and right are decorrelated.
        for (std::size_t n = early; n < early + window; ++n) differs |= out[0][n] != out[1][n];
        CHECK(differs);
    }
    // Damping: high frequencies die away faster than low ones.
    Rendered damped("reverb.room");
    std::vector<float> click(96000, 0.f);
    click[0] = 1;
    auto out = damped.run({click}, {set("decay", 3), set("damping", 1500), set("mix", 1), set("predelay", 0)});
    const auto brightness = [&](std::size_t begin) {
        double high = 0, all = 0;
        for (std::size_t n = begin + 1; n < begin + 9600; ++n) {
            high += std::pow(static_cast<double>(out[0][n]) - out[0][n - 1], 2);
            all += std::pow(static_cast<double>(out[0][n]), 2);
        }
        return high / all;
    };
    CHECK(brightness(72000) < brightness(4800) * .25);
    for (std::size_t n = 48000; n < out[0].size(); n += 4800) // Still decaying, never growing.
        CHECK(rms(out[0], n, 4800) < rms(out[0], n - 4800, 4800));

    // Pre-delay: nothing wet arrives before it, something does soon after.
    Rendered late("reverb.room");
    out = late.run({click}, {set("predelay", 50), set("mix", 1)});
    CHECK(out[0][0] == 1);
    for (std::size_t n = 1; n < 2400; ++n) CHECK(out[0][n] == 0);
    bool arrived = false;
    for (std::size_t n = 2400; n < 2400 + 4800; ++n) arrived |= out[0][n] != 0;
    CHECK(arrived);
    // mix 0 leaves the dry signal bit-exact; the longest decay stays bounded.
    Rendered dry("reverb.room", 2);
    const auto input = sine(220, rate, 9600, .5f);
    out = dry.run({input, input}, {set("mix", 0)});
    for (std::size_t n = 0; n < input.size(); ++n) CHECK(out[0][n] == input[n] && out[1][n] == input[n]);
    Rendered longest("reverb.room", 2);
    const auto noise = lowNoise(480000, 480000, rate, 4000);
    out = longest.run({noise, noise}, {set("decay", 10), set("damping", 16000), set("mix", 1)});
    for (auto sample : out[0]) CHECK(std::abs(sample) < 8);
    CHECK(longest.engine.tailFrames() == 480000);
    const auto stats = longest.engine.stats().invalidEvents;
    longest.run({{0, 0}, {0, 0}}, {set("decay", .1f), set("damping", 500), set("predelay", 201), set("mix", 2)});
    CHECK(longest.engine.stats().invalidEvents == stats + 4);
}
