#include "bessel/control/control_runtime.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/modules/amp_topologies.hpp"
#include "bessel/modules/drive_topologies.hpp"
#include "bessel/modules/effect_topologies.hpp"
#include "bessel/modules/cab_models.hpp"
#include "bessel/engine/signal_tap.hpp"
#include "bessel/engine/pitch.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "../../src/persistence/parameter_migration.hpp"
#include "../../src/modules/effects/effect_core.hpp" // Biquads, to measure with.
#include "support/allocation_probe.hpp"
#include "support/test_modules.hpp"

#include <algorithm>
#include <complex>
#include <filesystem>
#include <fstream>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <map>
#include <set>
#include <tuple>

using namespace bessel;
using namespace bessel::test;

namespace {
double db(double ratio); // Defined with the other measuring helpers below.
float defaultOf(const char *type, std::string_view id);

// The catalogue selection (2026-12-01, 208 models): per module, the catalogue number each model
// keeps in its type ID, in title order (titles number 01, 02, ... with no gaps).
const std::map<std::string_view, std::vector<int>> &catalogueSelection() {
    static const std::map<std::string_view, std::vector<int>> selection{
    {"head", {12,109,124,226,274,105,187,1,107,3,9,277,117,95,100,99,198,201,176,56,14,58,93,48,335,65,204,205,281,289,67,69,112,329,130,254,156,162,262,177,239,245,240,299,313,227,234,20,133,119,128,279,223,92,291,178,288}},
    {"drive", {19,80,37,8,76,74,71,34,83,15,59,13,72,21,53,48,7,45,75,6}},
    {"reverb", {49,57,53,3,1,27,17,29,46,42,71,77,5,36,9}},
    {"delay", {1,2,20,6,27,28,8,11,12,21,25,19,22,18}},
    {"modulation.chorus", {2,4,8,10,12,14,15,17,18,22,24,27}},
    {"modulation.flanger", {1,2,11,31,26,25,3,8,12,19,24}},
    {"modulation.phaser", {1,2,3,4,5,7,6,17,8}},
    {"filter.wah", {3,2,4,5,6,7,9}},
    {"dynamics.compressor", {1,6,8,14,16,17,9,15,19,5}},
    {"modulation.tremolo", {1,2,3,4,5,6,7}},
    {"delay.multitap", {1,2,3,5,20,25,22,4,32,21,12,34}},
    {"delay.matrix", {1,12,16,37,2,14,4,6,3,5,44,28}},
    {"delay.dense", {1,6,18,22,3,9,12,10,15}},
    {"pitch.shifter", {1,4,7,12,15,16}},
    {"dynamics.gate", {1,2,3,4}},
    {"stereo.enhancer", {1,2,3}},
    };
    return selection;
}
// The type ID of a module's model i (title number i + 1).
std::string selectedId(std::string_view module, std::size_t i) {
    char id[48];
    std::snprintf(id, sizeof id, "%.*s.m%03d", static_cast<int>(module.size()), module.data(), catalogueSelection().at(module).at(i));
    return id;
}
// Real brand words stay out of the repository: a name's words are checked against FNV-1a hashes
// of them (the word list is private).
bool hasBrandWord(std::string_view name) {
    static constexpr std::uint64_t brands[] = {0x0192e9d72bc22ef0ull, 0x05603d4b3c8f6c27ull, 0x07ba45191724cb96ull, 0x08ebfbd72f8c640bull, 0x0f637c4a3f23479aull, 0x143a6de9a1b2a7c4ull, 0x161edcf0ef8bee2dull, 0x1a1bbe0e1d5bdb10ull, 0x1b8f7bcd401a1275ull, 0x1cc45f77b9126ab2ull, 0x21ca5e911e11109aull, 0x267f3cc6f88f1efbull, 0x28f4303dd9e67ac3ull, 0x2a7485b389bc17c2ull, 0x2d1cc85a3f65032full, 0x3b4b8cc9a2ae1250ull, 0x3be079b66f7f37f0ull, 0x3ed937cd87818fe5ull, 0x3fb7da00d69d9f8cull, 0x40592f128f560e73ull, 0x432411a2e3312607ull, 0x437dfce0bb5bb680ull, 0x456c7d193a63b694ull, 0x4859e74fa6068f55ull, 0x48b1c28c92c8fda9ull, 0x4b94a513b362893eull, 0x4bffd21c2f0c12f1ull, 0x4cc05f1fbfbd1b2cull, 0x4d6024f7487c855aull, 0x54d535e2803e40abull, 0x5ea52f2f9225a10full, 0x63fdc4ac3ac22ccfull, 0x68fd12194ecb345eull, 0x6a43ab98bc900b17ull, 0x6e9770a71e20e373ull, 0x721d66e3fc080dd0ull, 0x73cbf40d0387e110ull, 0x7917ba0baf161d65ull, 0x7adf54516c4ef54eull, 0x80120f6d842b2582ull, 0x8146e7ea2e4902b2ull, 0x826a9d195d09a447ull, 0x82e8e2dfbba4d289ull, 0x8f7630c24ad02d76ull, 0x9121cb605d8dee41ull, 0x96c959d1f59a6050ull, 0x9d023b4868d2acaeull, 0xa86af8da6fc0e9d6ull, 0xaa060950166d70e2ull, 0xaab816240df633e0ull, 0xaf13dd7e41b984f6ull, 0xb1dc9a2cde155268ull, 0xb55f312dd581cd4bull, 0xb6de6d1921d3b45dull, 0xb6e5791921d9e76full, 0xb87413c3764a84e4ull, 0xbad5a109edc4bc23ull, 0xbddab3dda9527b94ull, 0xc2db0318f040f400ull, 0xc30af718f06a035eull, 0xc46ae461929e8b5cull, 0xc476cda70c6f320bull, 0xc4ba9f762ee5b550ull, 0xc5bac379a0079f20ull, 0xc5d2d333c16d6dabull, 0xc6c3366c06ff0789ull, 0xc9669845e9b2e07bull, 0xcd21dd9bc6a3e6acull, 0xd0aa0db40e6e90c8ull, 0xd14823ec544a2582ull, 0xd371c92faaacd6bcull, 0xd9230f5c10e1ee31ull, 0xdae5f27bec7144a2ull, 0xdc224a8d103a1b4cull, 0xdee188d27109bbefull, 0xe4cd885fd66658f8ull, 0xeb2231c20515c2e9ull, 0xedc7a20b26d5c9f7ull, 0xf12ea0e81955e6efull, 0xf680b83414c33f09ull, 0xf6c1ff4d9b7dad5cull, 0xf7c79180e91a8bceull, 0xf97987246db48bcaull, 0xfcbc36bd48e012b3ull, 0xff2261257855fb99ull};
    std::uint64_t h = 0xcbf29ce484222325ull;
    bool inWord = false;
    for (std::size_t k = 0; k <= name.size(); ++k) {
        const char c = k < name.size() ? name[k] : ' ';
        if (std::isalnum(static_cast<unsigned char>(c))) {
            if (!inWord) { h = 0xcbf29ce484222325ull; inWord = true; }
            h = (h ^ static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(c)))) * 0x100000001b3ull;
        } else if (inWord) {
            inWord = false;
            if (std::find(std::begin(brands), std::end(brands), h) != std::end(brands)) return true;
        }
    }
    return false;
}
// Model i of a module: the selected type ID, title number i + 1 (two digits), a name new among
// names, ASCII, at most 23 characters, free of brand words.
void checkSelected(std::string_view module, std::size_t i, std::string_view typeId, std::string_view title,
                   std::set<std::string> &names) {
    CHECK(typeId == selectedId(module, i));
    CHECK(modelNumber(title) == static_cast<int>(i) + 1 && title.size() > 3 && title[2] == ' ');
    const auto name = modelName(title);
    if (hasBrandWord(name)) std::printf("  brand word in %s\n", std::string(title).c_str());
    CHECK(!name.empty() && name.size() <= 23 && !hasBrandWord(name));
    for (const char c : name) CHECK(static_cast<unsigned char>(c) < 128);
    CHECK(names.insert(std::string(name)).second);
}
float dbToGainForTest(float db) { return std::pow(10.f, db / 20.f); }
RigDocument effectRig(const std::string &type, std::uint32_t channels = 1) {
    auto rig = identity(channels);
    auto fx = node("fx", "gain", channels);
    fx.typeId = type;
    rig.nodes.insert(rig.nodes.begin() + 1, fx);
    // A module with several ports: its first input and first output.
    const auto ports = effectPorts(type);
    rig.connections = {{"i", "out", "fx", std::string(ports.inputs.front()), PortKind::audio},
                       {"fx", std::string(ports.outputs.front()), "o", "in", PortKind::audio}};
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
    CHECK(effectTypes().size() == 42 + cabModels().size() + headModels().size() + driveModels().size() + reverbModels().size() + delayModels().size() +
                                  chorusModels().size() + flangerModels().size() + phaserModels().size() + presetModels().size());
    CHECK(effectParameters("eq.three_band").empty()); // Became eq.parametric (schema 5).
    CHECK(effectParameters("utility.gain").empty() && effectParameters("unknown").empty());
    for (const auto &type : effectTypes()) {
        RigPreset preset;
        preset.graph = effectRig(std::string(type.typeId), 2);
        const auto compiled = compileRig(preset.graph, {}, {});
        CHECK(compiled);
        auto catalog = compiled.plan->parameterCatalog();
        // The input endpoint has its own (channel, threshold); this is the effect's.
        std::erase_if(catalog, [](const ParameterSpec &spec) { return spec.address.instanceId != "fx"; });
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
                           {set("time", 10), set("feedback", 50), set("mix", 25), set("high_cut", 20000)});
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
    // Default time is 375 ms and mix 20 %; out-of-range values are refused, not clamped.
    Rendered defaults("delay.digital");
    std::vector<float> longImpulse(19000, 0.f);
    longImpulse[0] = 1;
    const auto stats = defaults.engine.stats().invalidEvents;
    const auto plain = defaults.run({longImpulse}, {set("time", 4001), set("mix", 101), set("feedback", 99),
                                                    set("high_cut", 199), set("high_cut", 20001)});
    CHECK(defaults.engine.stats().invalidEvents == stats + 5);
    CHECK_NEAR(plain[0][18000], .2f, 1e-7);
    CHECK(plain[0][17999] == 0 && plain[0][480] == 0);
}

// The repeat high cut sits in the feedback path: the first echo is untouched,
// every later one has passed the low-pass once more. A one-pole low-pass at
// 1 kHz and 48 kHz passes 1 kHz at 1/sqrt(2) (-3 dB) per pass.
BESSEL_TEST(effects_delay_high_cut_darkens_each_repeat, "effects") {
    const double rate = 48000;
    auto repeatsDb = [&](float cut) {
        Rendered r("delay.digital", 1, rate);
        const auto tone = sine(1000, rate, 48000 * 3 / 10, .5f);
        std::vector<float> input(48000, 0.f);
        std::copy(tone.begin(), tone.begin() + 4800, input.begin()); // 100 ms of 1 kHz
        const auto out = r.run({input}, {set("time", 200), set("feedback", 50), set("mix", 100),
                                         set("high_cut", cut)});
        auto peak = [&](std::size_t from) {
            float p = 0;
            for (std::size_t n = from + 960; n < from + 3840; ++n) p = std::max(p, std::abs(out[0][n]));
            return p;
        };
        return std::array<double, 2>{db(peak(9600) / .5f), db(peak(19200) / .5f)};
    };
    const auto open = repeatsDb(20000), dark = repeatsDb(1000);
    CHECK_NEAR(open[0], 0, .05);          // first echo at full level
    CHECK_NEAR(open[1], -6.02, .05);      // feedback 50 %
    CHECK_NEAR(dark[0], 0, .05);          // the first echo has not been fed back
    CHECK_NEAR(dark[1], -6.02 - 3, .4);   // one pass through the low-pass
}

// Tempo sync: the echo lands on the note value at the host tempo. Expected
// frames are beats * 60 / tempo * 48000, worked out by hand:
// 120 BPM: 1/16 = 6000, 1/8 = 12000, dotted 1/8 = 18000, 1/4 = 24000,
// 1/2 = 48000, 1/8 triplet = 8000. 150 BPM: 1/4 = 19200. 20 BPM: 1/2 would be
// 6 s, limited to the 4 s line = 192000.
namespace {
std::vector<float> withTempo(Engine &engine, double tempo, std::size_t frames, bool impulse,
                             std::vector<ParameterEvent> events = {}) {
    std::vector<float> out(frames);
    std::array<float, 128> in{};
    for (std::size_t done = 0; done < frames; done += 128) {
        const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(128, frames - done));
        in.fill(0);
        if (impulse && done == 0) in[0] = 1;
        const float *inputs[] = {in.data()};
        float *outputs[] = {out.data() + done};
        engine.process({inputs, outputs, count}, done == 0 ? std::span<const ParameterEvent>(events)
                                                             : std::span<const ParameterEvent>{},
                       {done, tempo, true});
    }
    return out;
}
std::size_t echoAt(const std::vector<float> &out) {
    for (std::size_t n = 1; n < out.size(); ++n) if (out[n] != 0) return n;
    return 0;
}
}
BESSEL_TEST(effects_delay_sync_follows_the_host_tempo, "effects") {
    const std::array<std::size_t, 6> at120{6000, 12000, 18000, 24000, 48000, 8000};
    for (std::size_t choice = 0; choice < at120.size(); ++choice) {
        Rendered r("delay.digital");
        const auto out = withTempo(r.engine, 120, 50000, true,
            {set("mode", 1), set("division", static_cast<float>(choice)), set("feedback", 0),
             set("mix", 50), set("time", 10)});
        CHECK(echoAt(out) == at120[choice]);
        CHECK_NEAR(out[at120[choice]], .5f, 1e-7);
    }
    {
        Rendered r("delay.digital");
        CHECK(echoAt(withTempo(r.engine, 150, 30000, true,
                               {set("mode", 1), set("division", 3), set("feedback", 0), set("mix", 50)})) == 19200);
    }
    {
        Rendered r("delay.digital");
        CHECK(echoAt(withTempo(r.engine, 20, 200000, true,
                               {set("mode", 1), set("division", 4), set("feedback", 0), set("mix", 50)})) == 192000);
    }
    {
        // Free: "time" decides whatever the tempo; switching back to Free returns to it.
        Rendered r("delay.digital");
        CHECK(echoAt(withTempo(r.engine, 90, 2000, true, {set("mode", 0), set("feedback", 0), set("mix", 50), set("time", 10)})) == 480);
        r.engine.reset();
        CHECK(echoAt(withTempo(r.engine, 90, 40000, true, {set("mode", 1), set("division", 1)})) == 16000); // 1/8 at 90 BPM.
        r.engine.reset();
        CHECK(echoAt(withTempo(r.engine, 90, 2000, true, {set("mode", 0)})) == 480);
    }
    {
        // A tempo change while audio runs moves the tap without an event and
        // without a dropout: settled DC stays settled across the crossfade.
        Rendered r("delay.digital");
        const std::vector<ParameterEvent> setup{set("mode", 1), set("division", 0), set("feedback", 0), set("mix", 100)};
        std::vector<float> out(48000);
        std::array<float, 128> in; in.fill(.5f);
        double tempo = 120;
        for (std::size_t done = 0; done < out.size(); done += 128) {
            if (done >= 24000 - 64) tempo = 60; // 1/16: 6000 -> 12000 frames.
            const float *inputs[] = {in.data()};
            float *outputs[] = {out.data() + done};
            r.engine.process({inputs, outputs, 128}, done == 0 ? std::span<const ParameterEvent>(setup)
                                                               : std::span<const ParameterEvent>{},
                             {done, tempo, true});
        }
        CHECK_NEAR(out[5999], .5f, 1e-7);
        for (std::size_t n = 6000; n < out.size(); ++n) CHECK_NEAR(out[n], 1, 1e-6);
        r.engine.reset();
        CHECK(echoAt(withTempo(r.engine, 60, 20000, true)) == 12000);
    }
    // Refused, not rounded or clamped.
    Rendered r("delay.digital");
    const auto before = r.engine.stats().invalidEvents;
    r.run({std::vector<float>(128, 0.f)}, {set("division", 6), set("division", 1.5f), set("division", -1), set("mode", 2)});
    CHECK(r.engine.stats().invalidEvents == before + 4);
    CHECK(effectParameterChoices("delay.digital", "division").size() == delayDivisionBeats.size());
    CHECK(effectParameterChoices("delay.digital", "mode").size() == 2);
    CHECK(effectParameterChoices("delay.digital", "time").empty());
}

// A time change while audio is running crossfades between taps: a settled DC
// signal must stay settled instead of dropping out or repeating old material.
BESSEL_TEST(effects_delay_time_change_crossfades_and_bypass_is_click_free, "effects") {
    Rendered r("delay.digital");
    const std::vector<float> dc(4800, .5f);
    auto out = r.run({dc}, {set("time", 5), set("feedback", 0), set("mix", 100)});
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

// eq.parametric, checked against the design intent rather than the
// coefficient formulas: at 0 dB every band is flat; a peak has exactly its
// gain at its centre; a shelf reaches its gain far from its corner and half of
// it (in dB) at the corner; a Butterworth pass filter is -3 dB at its corner
// and falls 12 or 24 dB per octave well inside the stop band; a band that is
// off does nothing.
BESSEL_TEST(effects_parametric_eq_bands_at_three_sample_rates, "effects") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        Rendered flat("eq.parametric", 1, rate);
        std::vector<float> input(4096);
        for (std::size_t n = 0; n < input.size(); ++n)
            input[n] = static_cast<float>(std::sin(n * .37) * .4 + std::sin(n * .011) * .3);
        const auto same = flat.run({input});
        for (std::size_t n = 0; n < input.size(); ++n) CHECK_NEAR(same[0][n], input[n], 2e-6);
        const auto peq = [&](std::vector<ParameterEvent> events, double hz) {
            Rendered r("eq.parametric", 1, rate);
            return gainDb(r, hz, rate, std::move(events));
        };
        CHECK_NEAR(peq({set("b3_gain", 6), set("b3_freq", 1000)}, 1000), 6, .02);
        CHECK_NEAR(peq({set("b2_gain", -12), set("b2_freq", 2500), set("b2_q", 4)}, 2500), -12, .02);
        CHECK(std::abs(peq({set("b3_gain", 6), set("b3_freq", 1000)}, 60)) < .1);
        // Low shelf at 150 Hz.
        const std::vector<ParameterEvent> lowShelf{set("b1_type", 1), set("b1_freq", 150), set("b1_gain", 6)};
        CHECK_NEAR(peq(lowShelf, 25), 6, .3);
        CHECK(std::abs(peq(lowShelf, 6000)) < .1);
        CHECK_NEAR(peq(lowShelf, 150), 3, .1);
        // High shelf at 4 kHz.
        const std::vector<ParameterEvent> highShelf{set("b5_type", 2), set("b5_freq", 4000), set("b5_gain", -9)};
        CHECK_NEAR(peq(highShelf, 16000), -9, .4);
        CHECK(std::abs(peq(highShelf, 100)) < .1);
        // High-pass at 400 Hz: -3 dB there, 12 or 24 dB per octave from 100 down to 50 Hz.
        for (const float slope : {0.f, 1.f}) {
            const std::vector<ParameterEvent> hp{set("b1_type", 3), set("b1_freq", 400), set("b1_slope", slope)};
            CHECK_NEAR(peq(hp, 400), -3.01, .05);
            const double perOctave = peq(hp, 100) - peq(hp, 50);
            CHECK_NEAR(perOctave, slope ? 24 : 12, .6);
            CHECK(std::abs(peq(hp, 6000)) < .05);
            const std::vector<ParameterEvent> lp{set("b5_type", 4), set("b5_freq", 2000), set("b5_slope", slope)};
            CHECK_NEAR(peq(lp, 2000), -3.01, .05);
            CHECK(std::abs(peq(lp, 100)) < .05);
        }
        // Off: a +12 dB peak that is switched off leaves the signal alone.
        CHECK(std::abs(peq({set("b2_gain", 12), set("b2_freq", 1000), set("b2_on", 0)}, 1000)) < .01);
    }
    // Smoothed changes must land exactly on the requested response.
    Rendered ramped("eq.parametric");
    ParameterEvent event{"fx", "b3_gain", 6, 0, 64};
    const auto warm = ramped.run({sine(800, 48000, 4800)}, {event});
    CHECK(std::isfinite(warm[0].back()));
    CHECK_NEAR(gainDb(ramped, 800, 48000, {}), 6, .02);
    const auto stats = ramped.engine.stats().invalidEvents;
    ramped.run({{0, 0}}, {set("b1_gain", 19), set("b6_freq", 100)});
    CHECK(ramped.engine.stats().invalidEvents == stats + 2);
}

// filter.basic (11), from the filter definitions: a Butterworth-Q low- or
// high-pass is -3 dB at its corner and flat far inside its pass band; a
// band-pass is 0 dB at its centre and falls away from it, more with a higher
// Q; a shelf reaches its gain far from its corner and half of it there.
BESSEL_TEST(effects_filter_types_at_three_sample_rates, "effects") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const auto at = [&](std::vector<ParameterEvent> events, double hz) {
            Rendered r("filter.basic", 1, rate);
            return gainDb(r, hz, rate, std::move(events));
        };
        CHECK_NEAR(at({}, 1000), -3.01, .05); // Default: low-pass at 1 kHz, Q 0.707.
        CHECK(std::abs(at({}, 60)) < .05);
        CHECK_NEAR(at({set("type", 1), set("freq", 300)}, 300), -3.01, .05);
        CHECK(std::abs(at({set("type", 1), set("freq", 300)}, 8000)) < .05);
        CHECK_NEAR(at({set("type", 2), set("freq", 800), set("q", 4)}, 800), 0, .02);
        const double wide = at({set("type", 2), set("freq", 800), set("q", 1)}, 200);
        const double narrow = at({set("type", 2), set("freq", 800), set("q", 8)}, 200);
        CHECK(wide < -6 && narrow < wide - 12);
        CHECK_NEAR(at({set("type", 3), set("freq", 200), set("gain", -12)}, 25), -12, .5);
        CHECK_NEAR(at({set("type", 3), set("freq", 200), set("gain", -12)}, 200), -6, .1);
        CHECK(std::abs(at({set("type", 4), set("freq", 3000), set("gain", 8)}, 100)) < .1);
        CHECK_NEAR(at({set("type", 4), set("freq", 3000), set("gain", 8)}, 3000), 4, .1);
        // Q does nothing to a shelf, gain nothing to a pass filter.
        CHECK_NEAR(at({set("type", 3), set("freq", 200), set("gain", -12), set("q", 9)}, 200), -6, .1);
        CHECK_NEAR(at({set("gain", 12)}, 1000), -3.01, .05);
    }
}

// eq.graphic (15): flat at 0 dB; a band boosts exactly its gain at its own
// centre; the level moves everything; a band past 0.45 x the sample rate is
// left out rather than piled onto another frequency.
BESSEL_TEST(effects_graphic_eq_bands_and_level, "effects") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        Rendered flat("eq.graphic", 1, rate);
        std::vector<float> input(4096);
        for (std::size_t n = 0; n < input.size(); ++n)
            input[n] = static_cast<float>(std::sin(n * .37) * .4 + std::sin(n * .011) * .3);
        const auto same = flat.run({input});
        for (std::size_t n = 0; n < input.size(); ++n) CHECK_NEAR(same[0][n], input[n], 2e-6);
        const auto at = [&](std::vector<ParameterEvent> events, double hz) {
            Rendered r("eq.graphic", 1, rate);
            return gainDb(r, hz, rate, std::move(events));
        };
        for (std::size_t b = 0; b < geqBands; ++b)
            CHECK_NEAR(at({set(geqIds[b], b % 2 ? 6.f : -9.f)}, geqCentresHz[b]), b % 2 ? 6 : -9, .05);
        // One octave away a full boost is half (in dB) or less, two octaves away small.
        const double octave = at({set("band_1k", 12)}, 2000), two = at({set("band_1k", 12)}, 4000);
        CHECK(octave < 6.5 && octave > 2 && two < 1.5);
        CHECK_NEAR(at({set("level", -6)}, 300), -6, .01);
        CHECK_NEAR(at({set("level", 12), set("band_250", -12)}, 250), 0, .05);
    }
    // At 32 kHz the 16 kHz band (past 14.4 kHz) has no effect anywhere.
    Rendered low("eq.graphic", 1, 32000);
    CHECK(std::abs(gainDb(low, 12000, 32000, {set("band_16k", 12)})) < .01);
}

// filter.wah (41): the peak is at the heel frequency at 0 %, the toe frequency
// at 100 % and their geometric mean at 50 % (a log sweep), 0 dB there; a
// higher Q narrows it.
BESSEL_TEST(effects_wah_sweeps_from_heel_to_toe, "effects") {
    const double rate = 48000;
    const auto at = [&](std::vector<ParameterEvent> events, double hz) {
        Rendered r("filter.wah", 1, rate);
        return gainDb(r, hz, rate, std::move(events));
    };
    CHECK_NEAR(at({set("position", 0)}, 350), 0, .05);
    CHECK_NEAR(at({set("position", 100)}, 2200), 0, .05);
    CHECK_NEAR(at({set("position", 50)}, std::sqrt(350.0 * 2200.0)), 0, .05);
    CHECK(at({set("position", 0)}, 2200) < -12);
    CHECK(at({set("position", 100)}, 350) < -12);
    CHECK(at({set("position", 50), set("q", 10)}, 400) < at({set("position", 50), set("q", 1)}, 400) - 10);
    CHECK_NEAR(at({set("position", 100), set("heel", 500), set("toe", 3000)}, 3000), 0, .05);
}

// Auto-engage, from the manual: Heel switches the wah off once the pedal has
// been back at or below the threshold for the wait time, and on again as soon
// as it leaves; Motion switches it on when the pedal moves and off after the
// wait without movement. Off: the input passes unchanged (a 3 kHz tone far
// from the 350 Hz heel peak keeps its level).
BESSEL_TEST(effects_wah_auto_engage, "effects") {
    const double rate = 48000;
    Rendered r("filter.wah", 1, rate);
    const auto tone = sine(3000, rate, 4800); // 100 ms.
    const auto level = [&](std::vector<ParameterEvent> events) {
        const auto out = r.run({tone}, std::move(events))[0];
        double sum = 0;
        for (std::size_t n = out.size() - 960; n < out.size(); ++n) sum += out[n] * out[n];
        return 10 * std::log10(sum / 960 / (.25 * .25 / 2));
    };
    // Heel: 300 ms wait. At the heel (0 %) it stays on through the wait...
    CHECK(level({set("auto", 1), set("wait", 300), set("threshold", 5), set("position", 0)}) < -12);
    CHECK(level({}) < -12); // 200 ms.
    CHECK(level({}) < -12); // 300 ms: the wait is just over.
    CHECK_NEAR(level({}), 0, .1); // Off: the tone as it is.
    CHECK(level({set("position", 40)}) < -6); // Leaving the heel: on at once.
    // Motion: no movement for the wait, off; a move, on.
    CHECK(level({set("auto", 2), set("position", 40)}) > -1); // Same position: no movement, off.
    CHECK(level({set("position", 0)}) < -12);                 // Moved: on.
    for (int i = 0; i < 3; ++i) level({});
    CHECK_NEAR(level({}), 0, .1); // 400 ms still: off again.
    // A longer wait set while it is off keeps it off (no blip back on).
    CHECK_NEAR(level({set("wait", 2000)}), 0, .1);
    CHECK_NEAR(level({}), 0, .1);
    // Heel likewise: off at the heel, then a longer wait, still off.
    CHECK(level({set("auto", 1), set("wait", 50), set("position", 0)}) > -1); // 100 ms > 50 ms wait.
    CHECK_NEAR(level({set("wait", 2000)}), 0, .1);
    CHECK_NEAR(level({}), 0, .1);
}

// filter.formant (13): with the mix at 0 the input passes as it is; at vowel A
// the response stands out at its first two formants (600 and 1040 Hz) against
// I's second formant (1750 Hz, 30 dB down); moving to vowel I (position 100)
// moves the first formant down to 250 Hz and takes A's second away.
BESSEL_TEST(effects_formant_vowels, "effects") {
    const double rate = 48000;
    const auto at = [&](std::vector<ParameterEvent> events, double hz) {
        Rendered r("filter.formant", 1, rate);
        return gainDb(r, hz, rate, std::move(events));
    };
    CHECK(std::abs(at({set("mix", 0)}, 700)) < .01);
    CHECK(at({set("mix", 100)}, 600) > at({set("mix", 100)}, 1750) + 15);
    // A's second formant (1040 Hz, -7 dB) is there at A and gone at I (whose own is 30 dB down).
    CHECK(at({set("mix", 100)}, 1040) > at({set("mix", 100), set("position", 100)}, 1040) + 6);
    CHECK(at({set("mix", 100), set("position", 100)}, 250) > at({set("mix", 100), set("position", 100)}, 600) + 6);
    // The first formant moves on a log scale: halfway from A (600) to I (250) peaks near 387 Hz.
    const double mid = std::sqrt(600.0 * 250.0);
    CHECK(at({set("mix", 100), set("position", 50)}, mid) > at({set("mix", 100), set("position", 50)}, 600) + 3);
}

// dynamics.multiband (20): at 1:1 the three bands add back to the input's
// level at every frequency (Linkwitz-Riley); a band compresses only what lies
// in it: a loud low tone above the low band's threshold comes down by
// (over) x (1 - 1/ratio), a tone in another band is untouched.
BESSEL_TEST(effects_multiband_compressor_bands, "effects") {
    const double rate = 48000;
    for (const double hz : {50.0, 140.0, 600.0, 2500.0, 8000.0}) {
        Rendered flat("dynamics.multiband", 1, rate);
        CHECK(std::abs(gainDb(flat, hz, rate, {})) < .05);
    }
    // A 30 Hz sine of amplitude 0.25 (peak -12 dBFS), well inside the low band (at 60 Hz some
    // 3 % of it would still pass the mid band): 12 dB over a -24 dB threshold at 4:1 comes down
    // by 9 dB once settled; a 6 kHz tone with the same setting is untouched.
    const auto settledDb = [&](double hz, std::vector<ParameterEvent> events) {
        Rendered r("dynamics.multiband", 1, rate);
        return gainDb(r, hz, rate, std::move(events));
    };
    // A long release holds the detector at the tone's peak (a short one dips between peaks).
    const std::vector<ParameterEvent> low{set("l_threshold", -24), set("l_ratio", 4), set("l_attack", 1),
                                          set("l_release", 2000)};
    CHECK_NEAR(settledDb(30, low), -9, .3);
    CHECK(std::abs(settledDb(6000, low)) < .1);
    const std::vector<ParameterEvent> high{set("h_threshold", -24), set("h_ratio", 20), set("h_attack", 1)};
    CHECK(settledDb(8000, high) < -10);
    CHECK(std::abs(settledDb(100, high)) < .1);
    // The low crossover is kept at most 0.8 x the high one: with it set to 1500 Hz over a 300 Hz
    // high crossover, the low band ends near 240 Hz, so a 1000 Hz tone is no longer in it and a
    // strongly compressed low band leaves it alone (it would be in the low band at 1500 Hz).
    std::vector<ParameterEvent> clamped{set("low_x", 1500), set("high_x", 300)};
    for (auto &e : low) clamped.push_back(e);
    for (auto &e : clamped) if (e.parameterId == "l_ratio") e.value = 20;
    CHECK(std::abs(settledDb(1000, clamped)) < .3);
    CHECK(settledDb(60, clamped) < -6);
}

// Changes to these modules glide: no step much larger than the signal's own sample-to-sample
// change (an 8 x margin) when a crossover, threshold, drive or response changes at once (as a
// Scene switch or a typed value does).
BESSEL_TEST(effects_dynamics_parameter_changes_do_not_click, "effects") {
    const double rate = 48000;
    const auto largestStep = [](const std::vector<float> &x, std::size_t from) {
        float worst = 0;
        for (std::size_t n = from + 1; n < x.size(); ++n) worst = std::max(worst, std::abs(x[n] - x[n - 1]));
        return worst;
    };
    const auto check = [&](const char *type, double hz, float amplitude, std::vector<ParameterEvent> before,
                           std::vector<ParameterEvent> change) {
        Rendered r(type, 1, rate);
        const auto settle = r.run({sine(hz, rate, 24000, amplitude)}, std::move(before))[0];
        const float baseline = largestStep(settle, 12000);
        float settledPeak = 0;
        for (std::size_t n = 12000; n < settle.size(); ++n) settledPeak = std::max(settledPeak, std::abs(settle[n]));
        const auto after = r.run({sine(hz, rate, 4800, amplitude)}, std::move(change))[0];
        if (!(largestStep(after, 0) < baseline * 8 + 1e-4f))
            std::fprintf(stderr, "%s: step %g baseline %g\n", type, largestStep(after, 0), baseline);
        CHECK(largestStep(after, 0) < baseline * 8 + 1e-4f);
        float peak = 0;
        for (const float v : after) peak = std::max(peak, std::abs(v));
        // No burst: at most twice the input, or half again the module's own level before.
        const float limit = std::max(amplitude * 2, settledPeak * 1.5f);
        if (!(peak < limit)) std::fprintf(stderr, "%s %g Hz: peak %g\n", type, hz, peak);
        CHECK(peak < limit);
    };
    check("dynamics.multiband", 50, .9f, {set("low_x", 1500)}, {set("low_x", 40)});
    check("dynamics.multiband", 400, .9f, {set("high_x", 12000)}, {set("high_x", 300)});
    check("dynamics.multiband", 60, .5f, {set("l_ratio", 20), set("l_threshold", 0)}, {set("l_threshold", -40)});
    check("distortion.dynamic", 220, .3f, {set("drive", 0)}, {set("drive", 10)});
    check("distortion.dynamic", 220, .01f, {set("response", 0)}, {set("response", 100)});
    // Delay times glide (a jump of a read position would click).
    check("delay.multitap", 220, .3f, {set("mix", 50)}, {set("t1_time", 1800)});
    check("delay.dense", 220, .3f, {set("mix", 50)}, {set("span", 3000)});
    check("delay.tentap", 220, .3f, {set("mix", 50)}, {set("spacing", 400)});
    check("delay.matrix", 220, .3f, {set("mix", 50)}, {set("time", 1200)});
    // The tap layout crossfades too: count, spacing shape, levels and width.
    check("delay.tentap", 220, .3f, {set("mix", 50), set("distribution", 1)}, {set("taps", 8)});
    check("delay.tentap", 220, .3f, {set("mix", 50)}, {set("distribution", 2)});
    check("delay.tentap", 220, .3f, {set("mix", 50), set("first", 0)}, {set("first", -30)});
    check("delay.tentap", 220, .3f, {set("mix", 50)}, {set("decay", 12)});
    check("delay.dense", 220, .3f, {set("mix", 50)}, {set("taps", 64)});
    check("delay.dense", 220, .3f, {set("mix", 50)}, {set("spacing", 1)});
    check("delay.dense", 220, .3f, {set("mix", 50)}, {set("last", -60)});
    check("delay.dense", 220, .3f, {set("mix", 50)}, {set("width", 100)});
    // Step 7: rotary crossover, resonator pitch and decay, ring carrier, reverb type.
    check("modulation.rotary", 600, .5f, {set("crossover", 1500)}, {set("crossover", 300)});
    check("modulation.rotary", 600, .5f, {set("crossover", 300)}, {set("crossover", 1500)});
    check("filter.resonator", 3520, .25f, {set("v1_note", 72), set("v1_level", 0), set("mix", 100)}, {set("v1_note", 0)});
    check("filter.resonator", 440, .25f, {set("v1_note", 36), set("v1_level", 0), set("mix", 100)}, {set("v1_note", 24)});
    check("filter.resonator", 220, .25f, {set("v1_level", 0), set("mix", 50)}, {set("decay", 8)});
    check("modulation.ring", 440, .3f, {set("freq", 2)}, {set("freq", 2000)});
    check("reverb.room", 220, .3f, {set("mix", 50)}, {set("type", 1)});
}

// distortion.dynamic (09): with no dynamic response, soft and hard playing are clipped by the
// same drive; with full response the louder note is driven harder, so its waveform's crest
// factor (peak / RMS) drops further toward a square wave's 1. Level moves the output in dB.
BESSEL_TEST(effects_dynamic_distortion_follows_playing, "effects") {
    const double rate = 48000;
    const auto crest = [&](float amplitude, float response) {
        Rendered r("distortion.dynamic", 1, rate);
        const auto out = r.run({sine(220, rate, 24000, amplitude)},
                               {set("drive", 0), set("response", response)})[0];
        double peak = 0, sum = 0;
        for (std::size_t n = 12000; n < out.size(); ++n) {
            peak = std::max(peak, std::abs(static_cast<double>(out[n])));
            sum += static_cast<double>(out[n]) * out[n];
        }
        return peak / std::sqrt(sum / 12000);
    };
    const double softNone = crest(.01f, 0), hardNone = crest(.1f, 0);
    const double softFull = crest(.01f, 100), hardFull = crest(.1f, 100);
    CHECK(hardFull < hardNone - .02); // Full response: the loud note more square.
    CHECK(softFull > softNone - .005);  // The soft one is no harder for it (below -30 dBFS).
    CHECK(softNone > hardNone);       // A louder note clips more anyway.
    Rendered a("distortion.dynamic", 1, rate), b("distortion.dynamic", 1, rate);
    const double base = gainDb(a, 1000, rate, {set("response", 0)});
    CHECK_NEAR(gainDb(b, 1000, rate, {set("response", 0), set("level", -9)}), base - 9, .01);
}

// stereo.enhancer (10): mid / side width, balance and mix on a left-only input (L 1, R 0:
// mid 0.5, side 0.5). Width 0: both 0.5; 200: L 1.5, R -0.5. Identical channels have no side.
BESSEL_TEST(effects_stereo_enhancer_width_balance_mix, "effects") {
    const auto out = [](std::vector<ParameterEvent> events, float l, float r) {
        Rendered x("stereo.enhancer", 2);
        const auto y = x.run({std::vector<float>(256, l), std::vector<float>(256, r)}, std::move(events));
        return std::pair{y[0].back(), y[1].back()};
    };
    auto [l, r] = out({}, 1, 0);
    CHECK_NEAR(l, 1, 1e-6); CHECK_NEAR(r, 0, 1e-6);
    std::tie(l, r) = out({set("width", 0)}, 1, 0);
    CHECK_NEAR(l, .5f, 1e-5); CHECK_NEAR(r, .5f, 1e-5);
    std::tie(l, r) = out({set("width", 200)}, 1, 0);
    CHECK_NEAR(l, 1.5f, 1e-5); CHECK_NEAR(r, -.5f, 1e-5);
    std::tie(l, r) = out({set("width", 200)}, .4f, .4f);
    CHECK_NEAR(l, .4f, 1e-6); CHECK_NEAR(r, .4f, 1e-6);
    std::tie(l, r) = out({set("balance", 100)}, .4f, .4f);
    CHECK_NEAR(l, 0, 1e-6); CHECK_NEAR(r, .4f, 1e-6);
    std::tie(l, r) = out({set("balance", -50)}, .4f, .4f);
    CHECK_NEAR(l, .4f, 1e-6); CHECK_NEAR(r, .2f, 1e-5);
    std::tie(l, r) = out({set("width", 0), set("mix", 0)}, 1, 0);
    CHECK_NEAR(l, 1, 1e-6); CHECK_NEAR(r, 0, 1e-6);
}

// volume.pan (40): volume in dB with silence at its bottom; the pedal from heel to toe (log
// curve: along dB; linear: along gain), with silence possible at either end; pan.
BESSEL_TEST(effects_volume_pan_pedal_and_pan, "effects") {
    const auto level = [](std::vector<ParameterEvent> events, std::uint32_t channels = 1) {
        Rendered x("volume.pan", channels);
        const auto y = x.run({std::vector<float>(512, .5f), std::vector<float>(512, .5f)}, std::move(events));
        return std::pair{y[0].back() / .5f, channels > 1 ? y[1].back() / .5f : 0.f};
    };
    CHECK_NEAR(level({}).first, 1, 1e-6); // Pedal 100 % at a 0 dB toe: as it is.
    CHECK_NEAR(20 * std::log10(level({set("volume", -6)}).first), -6, 1e-3);
    CHECK(level({set("volume", volumeMuteDb)}).first == 0);
    CHECK(level({set("pedal", 0)}).first == 0); // Heel: silence by default.
    // Along the way a silent heel counts as -60 dB: half way to a 0 dB toe is -30 dB.
    CHECK_NEAR(20 * std::log10(level({set("pedal", 50)}).first), -30, 1e-3);
    CHECK_NEAR(20 * std::log10(level({set("pedal", 25)}).first), -45, 1e-3);
    CHECK_NEAR(20 * std::log10(level({set("pedal", 50), set("heel", -40)}).first), -20, 1e-3);
    CHECK_NEAR(level({set("pedal", 50), set("curve", 0)}).first, .5f, 1e-5); // Linear, mute to 0 dB.
    CHECK_NEAR(level({set("pedal", 25), set("heel", -12), set("toe", -12)}).first, dbToGainForTest(-12), 1e-5);
    // Swapped ends reverse the pedal.
    CHECK(level({set("pedal", 100), set("heel", 0), set("toe", volumeMuteDb)}).first == 0);
    auto [l, r] = level({set("pan", 100)}, 2);
    CHECK_NEAR(l, 0, 1e-6); CHECK_NEAR(r, 1, 1e-6);
    std::tie(l, r) = level({set("pan", -50)}, 2);
    CHECK_NEAR(l, 1, 1e-6); CHECK_NEAR(r, .5f, 1e-5);
}

// The multi-tap delays, from the manual's own checks ("设置与核对"). An impulse goes in; the
// echo at a time is the energy within two samples of it (taps read between samples).
namespace {
std::vector<std::vector<float>> impulseThrough(const char *type, std::uint32_t channels, std::size_t frames,
                                               std::vector<ParameterEvent> events) {
    Rendered r(type, channels);
    std::vector<std::vector<float>> in(channels, std::vector<float>(frames));
    for (auto &c : in) c[0] = 1;
    return r.run(in, std::move(events));
}
float echoAround(const std::vector<float> &x, double at) {
    float sum = 0;
    const auto centre = static_cast<std::size_t>(std::lround(at));
    for (std::size_t n = centre - 2; n <= centre + 2 && n < x.size(); ++n) sum += x[n];
    return sum;
}
float energyAfter(const std::vector<float> &x, std::size_t from) {
    float sum = 0;
    for (std::size_t n = from; n < x.size(); ++n) sum += x[n] * x[n];
    return sum;
}
}
// delay.multitap (22): taps 1 and 2 at 250 and 375 ms, left and right: the left first, the
// right after, each at -6 dB. Tap 1's feedback at 50 % repeats every 250 ms, half as loud each
// time; the right still sounds once. Sync: a quarter note at 120 BPM is 500 ms.
BESSEL_TEST(effects_multitap_delay_taps_pan_feedback_sync, "effects") {
    const float level = std::pow(10.f, -6.f / 20);
    auto out = impulseThrough("delay.multitap", 2, 48000,
                              {set("t2_on", 1), set("t1_pan", -100), set("t2_pan", 100), set("mix", 100)});
    CHECK_NEAR(echoAround(out[0], 12000), level, 1e-5); CHECK_NEAR(echoAround(out[1], 12000), 0, 1e-6);
    CHECK_NEAR(echoAround(out[1], 18000), level, 1e-5); CHECK_NEAR(echoAround(out[0], 18000), 0, 1e-6);
    CHECK(energyAfter(out[0], 12010) < 1e-9 && energyAfter(out[1], 18010) < 1e-9); // Once each.
    out = impulseThrough("delay.multitap", 2, 48000,
                         {set("t2_on", 1), set("t1_pan", -100), set("t2_pan", 100), set("t1_feedback", 50), set("mix", 100)});
    CHECK_NEAR(echoAround(out[0], 24000), level * .5f, 1e-5);
    CHECK_NEAR(echoAround(out[0], 36000), level * .25f, 1e-5);
    CHECK(energyAfter(out[1], 18010) < 1e-9);
    // Mix 0 is the dry input only; a muted tap is silent.
    out = impulseThrough("delay.multitap", 1, 20000, {set("mix", 0)});
    CHECK(out[0][0] == 1 && energyAfter(out[0], 1) == 0);
    out = impulseThrough("delay.multitap", 1, 20000, {set("t1_level", volumeMuteDb), set("mix", 100)});
    CHECK(energyAfter(out[0], 0) == 0);
    Rendered r("delay.multitap");
    const auto synced = withTempo(r.engine, 120, 30000, true, {set("sync", 1), set("t1_division", 3), set("mix", 100)});
    CHECK_NEAR(echoAround(synced, 24000), level, 1e-5);
    CHECK(energyAfter(synced, 24010) < 1e-9 && echoAround(synced, 12000) == 0);
}

// delay.tentap (36): five taps 100 ms apart: echoes at 100 ... 500 ms, the first at its -3 dB
// and each next 2 dB lower, so the last is 8 dB below the first. Accelerating keeps the last at
// 500 ms and shortens the later gaps. Alternate pan: the first tap left, the second right.
BESSEL_TEST(effects_tentap_delay_spacing_levels_distribution, "effects") {
    auto out = impulseThrough("delay.tentap", 1, 30000, {set("spacing", 100), set("mix", 100), set("pan_mode", 0)});
    for (int n = 1; n <= 5; ++n)
        CHECK_NEAR(echoAround(out[0], 4800.0 * n), std::pow(10.f, (-3.f - 2.f * (n - 1)) / 20), 1e-4);
    CHECK_NEAR(20 * std::log10(echoAround(out[0], 24000) / echoAround(out[0], 4800)), -8, .01);
    CHECK(energyAfter(out[0], 24010) < 1e-9);
    out = impulseThrough("delay.tentap", 1, 30000,
                         {set("spacing", 100), set("mix", 100), set("pan_mode", 0), set("distribution", 1)});
    std::vector<double> times;
    for (std::size_t n = 1; n + 1 < out[0].size(); ++n)
        if (out[0][n] > 1e-4f && out[0][n] >= out[0][n - 1] && out[0][n] >= out[0][n + 1]) times.push_back(static_cast<double>(n));
    CHECK(times.size() == 5);
    CHECK(std::abs(times.back() - 24000) <= 1);
    for (std::size_t i = 2; i < times.size(); ++i) CHECK(times[i] - times[i - 1] < times[i - 1] - times[i - 2]);
    out = impulseThrough("delay.tentap", 2, 15000, {set("spacing", 100), set("mix", 100), set("taps", 2)});
    CHECK(echoAround(out[0], 4800) > .5f && echoAround(out[1], 4800) == 0);
    CHECK(echoAround(out[1], 9600) > .5f && echoAround(out[0], 9600) == 0);
}

// delay.dense (18): four taps over 400 ms, even: echoes at 100, 200, 300 and 400 ms, the
// first at 0 dB and the last 18 dB down, in dB along the taps, all scaled by 1 / sqrt(taps).
BESSEL_TEST(effects_dense_delay_taps_and_envelope, "effects") {
    const auto out = impulseThrough("delay.dense", 1, 25000, {set("taps", 4), set("span", 400), set("mix", 100)});
    for (int n = 1; n <= 4; ++n)
        CHECK_NEAR(echoAround(out[0], 4800.0 * n), .5f * std::pow(10.f, -18.f * (n - 1) / 3 / 20), 1e-4);
    CHECK(energyAfter(out[0], 19210) < 1e-9);
    // Spacing: "Dense first" (前密后疏) puts the narrow gaps at the start, "Dense last" at the end.
    const auto times = [&](float spacing) {
        const auto y = impulseThrough("delay.dense", 1, 30000, {set("taps", 5), set("span", 500), set("mix", 100),
                                                                set("last", 0), set("spacing", spacing)});
        std::vector<double> t;
        for (std::size_t n = 1; n + 1 < y[0].size(); ++n)
            if (y[0][n] > 1e-4f && y[0][n] >= y[0][n - 1] && y[0][n] > y[0][n + 1]) t.push_back(static_cast<double>(n));
        return t;
    };
    const auto first = times(1), last = times(2);
    CHECK(first.size() == 5 && last.size() == 5);
    CHECK(first[1] - first[0] < first[4] - first[3]);
    CHECK(last[1] - last[0] > last[4] - last[3]);
    CHECK(std::abs(first[4] - 24000) <= 1 && std::abs(last[4] - 24000) <= 1);
}

// delay.matrix (27): with no feedback and no diffusion, the four lines give one echo each at
// 300 ms and its 75 / 90 / 110 % (225, 270, 330 ms), each a quarter of the input on a mono
// node; with feedback the echoes go on. With +12 st on the recirculation, the tail of a 440 Hz
// note is mostly an octave up (880 Hz); at 0 st it stays at 440 Hz.
BESSEL_TEST(effects_matrix_delay_lines_feedback_pitch, "effects") {
    const std::vector<ParameterEvent> plain{set("feedback", 0), set("diffusion", 0), set("mix", 100), set("high_cut", 20000)};
    auto out = impulseThrough("delay.matrix", 1, 30000, plain);
    for (const double ms : {300.0, 225.0, 270.0, 330.0}) {
        float sum = 0;
        const auto at = static_cast<std::size_t>(ms * 48);
        for (std::size_t n = at - 2; n < at + 40; ++n) sum += out[0][n]; // The high cut's tail.
        CHECK_NEAR(sum, .25f, .01);
    }
    CHECK(energyAfter(out[0], 16500) < 1e-9);
    auto more = impulseThrough("delay.matrix", 1, 60000, {set("feedback", 50), set("diffusion", 0), set("mix", 100)});
    CHECK(energyAfter(more[0], 30000) > 1e-4);
    const auto tail = [&](float pitch) {
        Rendered r("delay.matrix", 1);
        auto tone = sine(440, 48000, 96000, .25f);
        std::fill(tone.begin() + 2400, tone.end(), 0.f); // A 50 ms note.
        const auto y = r.run({tone}, {set("feedback", 70), set("pitch", pitch), set("mix", 100), set("diffusion", 0)})[0];
        const auto power = [&](double hz) { // Goertzel over 0.9-2 s.
            double s1 = 0, s2 = 0;
            const double k = 2 * std::cos(2 * std::numbers::pi * hz / 48000);
            for (std::size_t n = 43200; n < y.size(); ++n) { const double s0 = y[n] + k * s1 - s2; s2 = s1; s1 = s0; }
            return s1 * s1 + s2 * s2 - k * s1 * s2;
        };
        return std::pair{power(440), power(880)};
    };
    const auto [up440, up880] = tail(12);
    CHECK(up880 > up440 * 4);
    const auto [flat440, flat880] = tail(0);
    CHECK(flat440 > flat880 * 4);
    // Only the recirculation is shifted: with no feedback the single round of echoes keeps
    // the note (440 Hz), pitch or not.
    Rendered once("delay.matrix", 1);
    auto note = sine(440, 48000, 24000, .25f);
    std::fill(note.begin() + 2400, note.end(), 0.f);
    const auto y = once.run({note}, {set("feedback", 0), set("pitch", 12), set("mix", 100), set("diffusion", 0)})[0];
    const auto power = [&](double hz) {
        double s1 = 0, s2 = 0;
        const double k = 2 * std::cos(2 * std::numbers::pi * hz / 48000);
        for (std::size_t n = 9600; n < 19200; ++n) { const double s0 = y[n] + k * s1 - s2; s2 = s1; s1 = s0; }
        return s1 * s1 + s2 * s2 - k * s1 * s2;
    };
    CHECK(power(440) > power(880) * 100);
}

// Frequencies are on a log scale: the middle of a knob, host slot or MIDI
// control is the geometric mean of the ends (20 Hz - 20 kHz: 632 Hz).
BESSEL_TEST(effects_log_frequency_mapping, "effects") {
    ParameterDefinition freq;
    for (const auto &d : effectParameters("eq.parametric"))
        if (d.id == "b1_freq") freq = d;
    CHECK(freq.logarithmic && freq.minimum == 20 && freq.maximum == 20000);
    CHECK_NEAR(*denormalizeParameter(freq, .5f), std::sqrt(20.f * 20000.f), .05);
    CHECK_NEAR(*denormalizeParameter(freq, 0), 20, 1e-4);
    CHECK_NEAR(*denormalizeParameter(freq, 1), 20000, 1e-2);
    CHECK_NEAR(*normalizeParameter(freq, 200), 1.f / 3, 1e-5); // A decade of three.
    CHECK_NEAR(*denormalizeParameter(freq, *normalizeParameter(freq, 80)), 80, 1e-3);
}

BESSEL_TEST(effects_gate_opens_holds_releases_and_links_channels, "effects") {
    const auto rate = 48000.0;
    const auto ms = [&](double value) { return static_cast<std::size_t>(value * rate / 1000); };
    Rendered r("dynamics.gate");
    std::vector<float> input(ms(1100), .001f); // -60 dB after the first 100 ms.
    std::fill_n(input.begin(), ms(100), .1f);  // -20 dB, above the -40 dB threshold.
    const auto out = r.run({input}, {set("mode", 0), set("threshold", -40), set("attack", 1),
                                     set("hold", 50), set("release", 120)});
    CHECK(out[0][0] < .01f);                        // Starts closed, opens smoothly.
    CHECK_NEAR(out[0][ms(20)], .1f, 1e-5);          // Fully open well after the 1 ms attack.
    CHECK_NEAR(out[0][ms(100) + ms(60)], .001f, 2e-5); // Detector decay plus hold keep it open.
    CHECK(out[0][ms(100) + ms(250)] < .0005f);      // Releasing.
    CHECK(out[0].back() < 2e-6f);                   // Closed.
    for (std::size_t n = ms(101); n + 1 < out[0].size(); ++n)
        CHECK(out[0][n + 1] <= out[0][n] + 1e-9f);  // No reopening or chatter.

    // A signal that never reaches the threshold is never let through.
    Rendered quiet("dynamics.gate");
    const auto closed = quiet.run({std::vector<float>(4800, .001f)}, {set("mode", 0), set("threshold", -40)});
    for (auto sample : closed[0]) CHECK(sample == 0);
    // One loud channel opens both: the stereo image is not gated apart.
    Rendered stereo("dynamics.gate", 2);
    const auto linked = stereo.run({std::vector<float>(4800, .1f), std::vector<float>(4800, .0005f)},
                                   {set("mode", 0), set("threshold", -40)});
    CHECK_NEAR(linked[1].back(), .0005f, 1e-7);
    // Expander (the default mode): 20 dB under the threshold at ratio 2 comes out 40 dB under,
    // at ratio 1 untouched; it never closes completely.
    for (auto [ratio, expectedDb] : {std::pair{2.f, -80.f}, std::pair{1.f, -60.f}, std::pair{4.f, -120.f}}) {
        Rendered expander("dynamics.gate");
        const auto soft = expander.run({std::vector<float>(48000, .001f)},
                                       {set("threshold", -40), set("ratio", ratio)});
        CHECK_NEAR(db(soft[0].back()), expectedDb, .05);
    }
    // Bypass passes the quiet signal untouched after its 64-frame fade.
    const auto bypassed = quiet.run({std::vector<float>(4800, .001f)}, {set("bypass", 1)});
    CHECK(bypassed[0][63] == .001f && bypassed[0].back() == .001f);
    const auto stats = quiet.engine.stats().invalidEvents;
    quiet.run({{0, 0}}, {set("threshold", 1), set("release", .5f), set("bypass", .5f), set("nope", 0),
                         set("mode", 2), set("ratio", .5f), set("hold", 1001)});
    CHECK(quiet.engine.stats().invalidEvents == stats + 7);
}

// Catch any allocation or release on the audio path, including parameter
// changes, bypass, reset and blocks larger than the prepared size.
BESSEL_TEST(effects_process_parameters_and_reset_do_not_allocate, "effects") {
    // Every type, each catalogue model too: since the 12-01 selection (208 models) all of them run;
    // and the track Split and Merge (their parameters, 12-01).
    std::vector<std::string> types;
    for (const auto &type : effectTypes()) types.emplace_back(type.typeId);
    types.emplace_back("utility.split");
    types.emplace_back("utility.merge");
    for (const auto &typeId : types) {
        struct { std::string_view typeId; } type{typeId};
        NodeSpec spec = node("fx", "gain", 2);
        spec.typeId = std::string(type.typeId);
        auto module = makeBuiltinRegistry().create(spec, {48000, 128, 8});
        std::vector<float> left(4097, .1f), right(4097, -.1f), outLeft(4097), outRight(4097), spareLeft(4097),
            spareRight(4097);
        const float *inputs[] = {left.data(), right.data()};
        float *outputs[] = {outLeft.data(), outRight.data()};
        float *spares[] = {spareLeft.data(), spareRight.data()};
        // Every declared port, as the engine passes them: modules with several (routing) too.
        const std::vector<ConstAudioPort> ins(module.descriptor.inputs.size(), ConstAudioPort{inputs});
        std::vector<AudioPort> outs{AudioPort{outputs}};
        for (std::size_t o = 1; o < module.descriptor.outputs.size(); ++o) outs.push_back(AudioPort{spares});
        const ConstAudioPort in{inputs};
        const AudioPort out{outputs};
        const auto definitions = effectParameters(type.typeId);
        std::size_t allocations, deallocations;
        {
            AllocationProbe probe;
            module.processor->process(ins, outs, 0);
            module.processor->process(ins, outs, 4097);
            for (const auto &definition : definitions) {
                CHECK(module.processor->setParameterSmooth(definition.id, definition.maximum, 64));
                CHECK(module.processor->setParameter(definition.id, definition.minimum));
                CHECK(!module.processor->setParameter(definition.id, definition.maximum + 1));
            }
            module.processor->process(ins, outs, 4097);
            module.processor->reset();
            // In-place use: the engine may pass the same buffers both ways.
            float *inPlace[] = {left.data(), right.data()};
            outs[0] = AudioPort{inPlace};
            module.processor->process(ins, outs, 4097);
            allocations = allocationCount;
            deallocations = deallocationCount;
        }
        CHECK(allocations == 0);
        CHECK(deallocations == 0);
        for (auto sample : left) CHECK(std::isfinite(sample));
        for (auto sample : spareLeft) CHECK(std::isfinite(sample));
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

// A quiet signal stays linear, a loud one is bounded, the clipper is symmetric
// (odd harmonics only) and oversampling keeps folded-back harmonics out of the
// audible band. Small-signal gain = input gain 20 + drive + level + output
// scaling, where the scaling is 0.05 / tanh(0.05 * total drive gain): at drive
// 20 dB that is 0.05 / tanh(5) = -26.02 dB, so 20 + 20 - 6 - 26.02 = 7.98 dB.
// The knob is 0-10 at 3.6 dB a step and tone 0-100 % from 500 Hz to 12 kHz
// (log), so these are written as the dB and Hz they stand for.
namespace {
// Reverb damping in percent for a corner frequency (20 kHz at 0 %, 1 kHz at 100 %, log).
ParameterEvent damping(double hz) {
    return set("damping", static_cast<float>(100 * std::log(hz / 20000) / std::log(1000.0 / 20000)));
}
ParameterEvent overdriveDb(float db) { return set("drive", db / overdriveDbPerStep); }
ParameterEvent overdriveTone(double hz) {
    return set("tone", static_cast<float>(100 * std::log(hz / 500) / std::log(24.0)));
}
} // namespace
BESSEL_TEST(effects_drive_gain_ceiling_symmetry_and_aliasing, "effects") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const auto span = static_cast<std::size_t>(rate / 10); // Whole periods at every rate.
        Rendered quiet("drive.overdrive", 1, rate);
        const auto small = sine(1000, rate, static_cast<std::size_t>(rate), 1e-4f);
        const auto linear = quiet.run({small}, {overdriveDb(20), set("level", -6), overdriveTone(12000)});
        // 1 kHz sits between the 120 Hz bass cut (-0.06 dB) and the tone filter.
        CHECK_NEAR(db(component(linear[0], 1000, rate, span) / 1e-4), 7.98, .25);

        Rendered loud("drive.overdrive", 1, rate);
        const auto clipped = loud.run({sine(1000, rate, static_cast<std::size_t>(rate), .5f)},
                                      {overdriveDb(36), set("level", -6), overdriveTone(12000)});
        float peak = 0;
        for (auto sample : clipped[0]) peak = std::max(peak, std::abs(sample));
        // Bounded by level x scaling: -6 dB x 0.05 / tanh(0.05 x 631) = 0.02506, filter ripple aside.
        const double ceiling = .02506;
        CHECK(peak < ceiling * 1.35 && peak > ceiling * .8);
        const double first = component(clipped[0], 1000, rate, span);
        CHECK(component(clipped[0], 3000, rate, span) > first * .2);  // Square-like: strong third.
        CHECK(component(clipped[0], 2000, rate, span) < first * 1e-4); // No even harmonics.
        CHECK(std::abs(component(clipped[0], 0, rate, span)) < 1e-4);  // No DC.
    }
    // 5 kHz driven hard at 48 kHz: without oversampling the 9th harmonic
    // (45 kHz) would fold to 3 kHz at roughly -25 dB; it must be far below.
    // Drive 0 is 20 dB of gain into the clipper (the fixed input gain).
    Rendered alias("drive.overdrive");
    const auto out = alias.run({sine(5000, 48000, 48000, .5f)}, {set("drive", 0), overdriveTone(12000)});
    const double first = component(out[0], 5000, 48000, 4800);
    CHECK(component(out[0], 15000, 48000, 4800) > first * .05); // Real harmonics are kept.
    CHECK(db(component(out[0], 3000, 48000, 4800) / first) < -60);
    CHECK(db(component(out[0], 13000, 48000, 4800) / first) < -45); // 7th (35 kHz) folded.
    // The bass cut removes lows before clipping; tone removes highs after it.
    Rendered bass("drive.overdrive");
    const auto low = bass.run({sine(30, 48000, 48000, 1e-4f)}, {overdriveDb(20), set("level", -6), overdriveTone(12000)});
    CHECK_NEAR(db(component(low[0], 30, 48000, 9600) / 1e-4), 7.98 - 12.3, .3);
    Rendered dark("drive.overdrive");
    const auto high = dark.run({sine(4000, 48000, 48000, 1e-4f)}, {overdriveDb(20), set("level", -6), overdriveTone(1000)});
    CHECK(db(component(high[0], 4000, 48000, 4800) / 1e-4) < 7.98 - 10);
    const auto stats = dark.engine.stats().invalidEvents;
    dark.run({{0, 0}}, {set("drive", 10.5f), set("tone", 101), set("level", 25), set("level", -61),
                        set("low_cut", 19), set("low_cut", 1001)});
    CHECK(dark.engine.stats().invalidEvents == stats + 6);
    // Low cut ahead of the clipper: at 1 kHz a one-pole high-pass leaves 100 Hz at
    // 100 / sqrt(100^2 + 1000^2) = -20.04 dB against the same chain with it off.
    Rendered open("drive.overdrive"), cut("drive.overdrive");
    const auto lowTone = sine(100, 48000, 48000, 1e-4f);
    const auto a = open.run({lowTone}, {overdriveDb(20), overdriveTone(12000)});
    const auto b = cut.run({lowTone}, {overdriveDb(20), overdriveTone(12000), set("low_cut", 1000)});
    CHECK_NEAR(db(component(b[0], 100, 48000, 9600) / component(a[0], 100, 48000, 9600)), -20.04, .3);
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

    // Parameter index ranges: threshold to -80 dB, attack to 200 ms, release 5-2000 ms and
    // make-up down to -24 dB. Below the threshold a negative make-up is plain attenuation.
    Rendered wide("dynamics.compressor");
    const auto wideOut = wide.run({std::vector<float>(4800, .0001f)},
                                  {set("threshold", -70), set("attack", 200), set("release", 5),
                                   set("makeup", -6)});
    CHECK(wide.engine.stats().invalidEvents == 0);
    CHECK_NEAR(db(wideOut[0].back() / .0001f), -6, .01); // -80 dB stays under -70 dB
    wide.run({{0}}, {set("threshold", -81), set("release", 4), set("release", 2001), set("makeup", -25)});
    CHECK(wide.engine.stats().invalidEvents == 4);
    auto defaults = effectParameters("dynamics.compressor");
    CHECK(defaults[0].defaultValue == -18 && defaults[1].defaultValue == 3 &&
          defaults[2].defaultValue == 20 && defaults[3].defaultValue == 100 &&
          defaults[4].defaultValue == 0);
}

// With no depth the wet path is a plain 7 ms delay. With depth the pitch
// swings by exactly f * 2 * pi * rate * depth, the derivative of the delay.
BESSEL_TEST(effects_chorus_centre_delay_pitch_swing_and_stereo, "effects") {
    const double rate = 48000;
    Rendered still("modulation.chorus", 2);
    std::vector<float> input(4800);
    for (std::size_t n = 0; n < input.size(); ++n) input[n] = static_cast<float>(std::sin(n * .21) * .4);
    auto out = still.run({input, input}, {set("depth", 0), set("mix", 100)});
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
    // One voice, depth 40 % of 5 ms = 2 ms.
    out = vibrato.run({carrier, carrier}, {set("voices", 1), set("rate", 2), set("depth", 40), set("mix", 100)});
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
    bool differs = false; // The default 90 degree LFO offset widens identical inputs.
    for (std::size_t n = 4800; n < out[0].size(); ++n) differs |= std::abs(out[0][n] - out[1][n]) > .05f;
    CHECK(differs);
    // At 0 degrees both channels move together.
    Rendered mono("modulation.chorus", 2);
    out = mono.run({carrier, carrier}, {set("phase", 0), set("depth", 40), set("mix", 100)});
    CHECK(out[0] == out[1]);
    // More voices: the same taps averaged, so with no depth nothing changes, and with depth the
    // voices' spread LFOs give a different, still bounded signal.
    Rendered one("modulation.chorus"), three("modulation.chorus");
    const auto a = one.run({carrier}, {set("voices", 1), set("depth", 40), set("mix", 100)});
    const auto b = three.run({carrier}, {set("voices", 3), set("depth", 40), set("mix", 100)});
    float apart = 0, peak = 0;
    for (std::size_t n = 4800; n < a[0].size(); ++n) {
        apart = std::max(apart, std::abs(a[0][n] - b[0][n]));
        peak = std::max(peak, std::abs(b[0][n]));
    }
    CHECK(apart > .05f && peak <= .5f + 1e-4f);
    const auto stats = vibrato.engine.stats().invalidEvents;
    vibrato.run({{0, 0}, {0, 0}}, {set("rate", 11), set("depth", 101), set("mix", -1), set("voices", 5),
                                   set("voices", 1.5f), set("phase", 181)});
    CHECK(vibrato.engine.stats().invalidEvents == stats + 6);
}

// Reverb types (30): every type keeps the decay as its 60 dB decay time (30 dB down half a
// decay time later); Hall, a bigger space, answers later than Room (its network's first
// reflection, with early reflections off); Spring is darker than Room. Room itself is the
// reverb of before (the legacy states render as they did).
BESSEL_TEST(effects_reverb_types, "effects") {
    const double rate = 48000;
    const auto window = static_cast<std::size_t>(rate * .2);
    for (const float type : {1.f, 2.f, 3.f}) {
        Rendered r("reverb.room", 2);
        const auto burst = lowNoise(static_cast<std::size_t>(rate * 2), 2400, rate, 600);
        const auto out = r.run({burst, burst}, {set("type", type), set("decay", 2), damping(16000), set("mix", 100),
                                               set("predelay", 0)});
        const auto early = static_cast<std::size_t>(rate * .4), late = early + static_cast<std::size_t>(rate);
        CHECK_NEAR(db(rms(out[0], late, window) / rms(out[0], early, window)), -30, 3);
    }
    std::vector<float> click(24000, 0.f);
    click[0] = 1;
    const auto firstWet = [&](float type) {
        Rendered r("reverb.room");
        const auto out = r.run({click}, {set("type", type), set("early", -60), set("predelay", 0), set("mix", 100)});
        for (std::size_t n = 1; n < out[0].size(); ++n) if (std::abs(out[0][n]) > 1e-6f) return n;
        return out[0].size();
    };
    CHECK(firstWet(1) > firstWet(0) * 3 / 2);
    const auto brightness = [&](float type) {
        Rendered r("reverb.room");
        const auto noise = lowNoise(48000, 24000, rate, 20000); // The tail after it is wet only.
        const auto out = r.run({noise}, {set("type", type), damping(16000), set("mix", 100)});
        double high = 0, all = 0;
        for (std::size_t n = 26401; n < out[0].size(); ++n) {
            high += std::pow(static_cast<double>(out[0][n]) - out[0][n - 1], 2);
            all += std::pow(static_cast<double>(out[0][n]), 2);
        }
        return high / all;
    };
    CHECK(brightness(3) < brightness(0) * .5);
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
        const auto out = r.run({burst, burst}, {set("decay", decay), damping(16000), set("mix", 100),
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
    auto out = damped.run({click}, {set("decay", 3), damping(1500), set("mix", 100), set("predelay", 0)});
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
    out = late.run({click}, {set("predelay", 50), set("mix", 100)});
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
    out = longest.run({noise, noise}, {set("decay", 10), damping(16000), set("mix", 100)});
    for (auto sample : out[0]) CHECK(std::abs(sample) < 8);
    CHECK(longest.engine.tailFrames() == 960000); // 20 s, the longest decay.
    const auto stats = longest.engine.stats().invalidEvents;
    longest.run({{0, 0}, {0, 0}}, {set("decay", .1f), set("decay", 21), set("damping", 101), set("predelay", 251),
                                   set("mix", 101), set("early", -61), set("early", .5f), set("low_cut", 19),
                                   set("low_cut", 501), set("type", 4), set("type", 1.5f)});
    CHECK(longest.engine.stats().invalidEvents == stats + 11);

    // Early reflections: the first tap, 7.3 ms (350 frames) after the pre-delay, arrives
    // long before the network's shortest line (29.7 ms); at the -60 dB bottom they are off.
    for (const float earlyDb : {0.f, -60.f}) {
        Rendered reflect("reverb.room");
        const auto hit = reflect.run({click}, {set("predelay", 0), set("early", earlyDb), set("mix", 100),
                                               set("low_cut", 20)})[0];
        for (std::size_t n = 1; n < 350; ++n) CHECK(hit[n] == 0);
        if (earlyDb == 0) CHECK_NEAR(hit[350], .5f, 1e-6); // tap gain .5 at 0 dB
        else CHECK(hit[350] == 0);
    }
    // Low cut on the wet signal: a one-pole high-pass at 500 Hz takes 50 Hz down about 20 dB
    // against the same reverb with it off.
    const auto hum = sine(50, rate, 96000, .5f);
    Rendered full("reverb.room"), thin("reverb.room");
    const auto wide = full.run({hum}, {set("mix", 100), set("low_cut", 20)})[0];
    const auto cut = thin.run({hum}, {set("mix", 100), set("low_cut", 500)})[0];
    std::vector<float> wetFull(wide.size()), wetCut(cut.size());
    for (std::size_t n = 0; n < hum.size(); ++n) { wetFull[n] = wide[n] - hum[n]; wetCut[n] = cut[n] - hum[n]; }
    CHECK(db(rms(wetCut, 48000, 48000) / rms(wetFull, 48000, 48000)) < -15);
}

// The three drive models. Expected small-signal figures come from the circuit
// values each model is described by (see effects.cpp), evaluated here by hand.
BESSEL_TEST(effects_mid_boost_lifts_mids_over_clean_lows_and_clips_evenly, "effects") {
    // drive 5: R = 301 k, gain 64.0 above 720 Hz, added to the clean signal;
    // tone 100 % is a 3.2 kHz low-pass. 60 Hz: |1 + 64.0 * 0.083 at 85 deg| = 14.8 dB.
    // 1 kHz: |1 + 64.0 * 0.811 * 0.995 at 30 deg| = 34.4 dB, less 0.4 dB of tone.
    // The output scaling, 0.05 / (0.05 + tanh(64.0 * 0.05)) = -26.42 dB, comes
    // off both: -11.62 and 7.58 dB.
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const auto frames = static_cast<std::size_t>(rate), span = static_cast<std::size_t>(rate / 10);
        const std::vector<ParameterEvent> clean{set("drive", 5), set("tone", 100), set("level", 0)};
        Rendered low("drive.mid_boost", 1, rate), mid("drive.mid_boost", 1, rate);
        const double lows = db(component(low.run({sine(60, rate, frames, 1e-5f)}, clean)[0], 60, rate, span) / 1e-5);
        const double mids = db(component(mid.run({sine(1000, rate, frames, 1e-5f)}, clean)[0], 1000, rate, span) / 1e-5);
        CHECK_NEAR(lows, -11.62, .5);
        CHECK_NEAR(mids, 7.58, .5);
        // Driven hard: the clipped part is bounded by 1 on top of the clean
        // signal, then scaled by 0.05 / (0.05 + tanh(117.2 * 0.05)) = 0.0476;
        // symmetric clipping adds no even harmonics and no DC.
        Rendered loud("drive.mid_boost", 1, rate);
        const auto out = loud.run({sine(1000, rate, frames, .5f)}, {set("drive", 10), set("tone", 100), set("level", 0)})[0];
        float peak = 0;
        for (std::size_t n = frames / 2; n < frames; ++n) peak = std::max(peak, std::abs(out[n]));
        CHECK(peak < 1.6f * .0476f && peak > .9f * .0476f);
        const double first = component(out, 1000, rate, span);
        CHECK(component(out, 3000, rate, span) > first * .1);
        CHECK(component(out, 2000, rate, span) < first * 1e-3);
        CHECK(std::abs(component(out, 0, rate, span)) < 1e-3);
    }
    // Tone: the low-pass moves from 720 Hz to 3.2 kHz.
    Rendered dark("drive.mid_boost"), bright("drive.mid_boost");
    const auto a = dark.run({sine(5000, 48000, 48000, 1e-5f)}, {set("drive", 5), set("tone", 0), set("level", 0)})[0];
    const auto b = bright.run({sine(5000, 48000, 48000, 1e-5f)}, {set("drive", 5), set("tone", 100), set("level", 0)})[0];
    // |LP 720 Hz| against |LP 3.2 kHz| at 5 kHz: -16.9 dB against -5.4 dB.
    CHECK_NEAR(db(component(a, 5000, 48000, 4800) / component(b, 5000, 48000, 4800)), -11.5, .8);
    const auto invalid = dark.engine.stats().invalidEvents;
    dark.run({{0, 0}}, {set("drive", 10.5f), set("tone", -1), set("level", 25)});
    CHECK(dark.engine.stats().invalidEvents == invalid + 3);
}
BESSEL_TEST(effects_hard_clip_gain_emphasis_filter_and_square_like_clipping, "effects") {
    const double rate = 96000; // The open filter (32 kHz) fits below Nyquist here.
    const auto frames = static_cast<std::size_t>(rate), span = static_cast<std::size_t>(rate / 10);
    const auto small = [&](double hz, float distortion, float filter) {
        Rendered r("drive.hard_clip", 1, rate);
        const auto out = r.run({sine(hz, rate, frames, 1e-6f)}, {set("drive", distortion), set("tone", 100 - filter * 10), set("level", 0)})[0];
        return db(component(out, hz, rate, span) / 1e-6);
    };
    // Distortion 0 is unity gain into the clipper: at 300 Hz only the 60 Hz cut
    // (-0.17 dB) and the start of the 1.5 kHz emphasis (|1 + 9 * 0.191 at
    // 79 deg| = +6.65 dB). The output scaling counts the emphasis at 1 kHz
    // (x 5.51) and is 0.05 / shape(0.05 x 5.51) = -14.81 dB: 6.5 - 14.81.
    CHECK_NEAR(small(300, 0, 0), -8.31, .4);
    // The knob spans 60 dB of gain ahead of the clipper: half way is 30 dB
    // more, less the change of output scaling, from -14.81 dB to
    // 0.05 / shape(31.6 x 0.05 x 5.51) = -26.02 dB: 30 - 11.21 = 18.79.
    CHECK_NEAR(small(300, 5, 0) - small(300, 0, 0), 18.79, .2);
    // Well above 1.5 kHz the emphasis reaches |1 + 9 * 0.969 at 14 deg| = 19.7 dB.
    CHECK_NEAR(small(6000, 0, 0) - small(300, 0, 0), 13.1, .6);
    // Tone runs dark to bright, the old filter knob turned round: 32 kHz at 100 %,
    // 475 Hz at 0 % (-18.6 dB at 4 kHz). The helper takes the old 0-10 filter value.
    CHECK_NEAR(small(4000, 0, 10) - small(4000, 0, 0), -18.5, .7);
    // Driven: a hard, symmetric clip - bounded, square-like, no even harmonics.
    Rendered loud("drive.hard_clip", 1, 48000);
    const auto out = loud.run({sine(500, 48000, 48000, .5f)}, {set("drive", 8), set("tone", 100), set("level", 0)})[0];
    float peak = 0;
    for (std::size_t n = 24000; n < 48000; ++n) peak = std::max(peak, std::abs(out[n]));
    CHECK(peak < 1.4f * .05f && peak > .8f * .05f); // Scaling 0.05 / shape(251 * 0.05) = 0.05.
    const double first = component(out, 500, 48000, 4800);
    CHECK(component(out, 1500, 48000, 4800) > first * .25); // A square has a third at 1/3.
    CHECK(component(out, 2500, 48000, 4800) > first * .12);
    CHECK(component(out, 1000, 48000, 4800) < first * 1e-3);
    // 5 kHz driven hard: the 9th harmonic would fold to 3 kHz without oversampling.
    Rendered alias("drive.hard_clip");
    const auto folded = alias.run({sine(5000, 48000, 48000, .5f)}, {set("drive", 6), set("tone", 100)})[0];
    // Eight times oversampling leaves the 153rd harmonic (765 kHz) as the first
    // to land there: about -41 dB for a clip this hard, against -31 dB at four
    // times. Not inaudible in principle; an antialiased clipper would do better.
    CHECK(db(component(folded, 3000, 48000, 4800) / component(folded, 5000, 48000, 4800)) < -38);
    const auto invalid = alias.engine.stats().invalidEvents;
    alias.run({{0, 0}}, {set("drive", 11), set("tone", 101), set("level", -61)});
    CHECK(alias.engine.stats().invalidEvents == invalid + 3);
}
BESSEL_TEST(effects_fuzz_clips_one_side_first_without_offset_or_noise_of_its_own, "effects") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const auto frames = static_cast<std::size_t>(rate), span = static_cast<std::size_t>(rate / 10);
        // Drive 0 is a gain of 10. At 0.06 in, the wave swings 0.6 either side of
        // the -0.2 resting point: the lower half runs into the -0.35 limit, the
        // upper half stays far from 1 - a lopsided wave with a strong second harmonic.
        Rendered fuzz("drive.fuzz", 1, rate);
        const auto out = fuzz.run({sine(220, rate, frames, .06f)}, {set("drive", 0), set("tone", 100), set("level", 0)})[0];
        const double first = component(out, 220, rate, span);
        CHECK(component(out, 440, rate, span) > first * .2);
        // Far below the limits it is nearly linear: gain 10 times the slope at
        // the resting point (0.73), 17.3 dB, with little second harmonic; the
        // output scaling 0.05 / (tanh(0.3) + 0.35 tanh(0.2 / 0.35)) = -19.50 dB
        // comes off: -2.20 dB.
        Rendered soft("drive.fuzz", 1, rate);
        const auto small = soft.run({sine(220, rate, frames, .002f)}, {set("drive", 0), set("tone", 100), set("level", 0)})[0];
        CHECK(component(small, 440, rate, span) < component(small, 220, rate, span) * .02);
        CHECK_NEAR(db(component(small, 220, rate, span) / .002), -2.20, .4);
        // Driven hard it stays bounded: the clipped swing (at most 1 up from the
        // -0.181 resting point) times the output scaling at drive 10,
        // 0.05 / (tanh(1000 x 0.05 - 0.2) + 0.181) = 0.0424, filter ripple aside.
        Rendered hard("drive.fuzz", 1, rate);
        const auto loud = hard.run({sine(220, rate, frames, .5f)}, {set("drive", 10), set("tone", 100), set("level", 0)})[0];
        for (std::size_t n = frames / 2; n < frames; ++n) CHECK(std::abs(loud[n]) < 1.18f * .0424f * 1.35f);
        // The bias offset is blocked.
        CHECK(std::abs(component(out, 0, rate, span)) < 2e-3);
    }
    // Silence in, silence out: the biased stage adds nothing by itself.
    Rendered idle("drive.fuzz");
    const auto quiet = idle.run({std::vector<float>(48000, 0.f)}, {set("drive", 10), set("level", 6)})[0];
    for (std::size_t n = 0; n < quiet.size(); ++n) CHECK(std::abs(quiet[n]) < 1e-6f);
    // Tone is a plain low-pass, 1 kHz at 0 % to 10 kHz at 100 % (log).
    Rendered dark("drive.fuzz"), open("drive.fuzz");
    const auto a = dark.run({sine(8000, 48000, 48000, 1e-6f)}, {set("drive", 0), set("tone", 0), set("level", 0)})[0];
    const auto b = open.run({sine(8000, 48000, 48000, 1e-6f)}, {set("drive", 0), set("tone", 100), set("level", 0)})[0];
    // |LP 1 kHz| against |LP 10 kHz| at 8 kHz: -18.1 dB against -2.1 dB.
    CHECK_NEAR(db(component(a, 8000, 48000, 4800) / component(b, 8000, 48000, 4800)), -16, 1.2);
    // 5 kHz driven: the 10th harmonic (50 kHz) would fold to 2 kHz.
    Rendered alias("drive.fuzz");
    const auto folded = alias.run({sine(5000, 48000, 48000, .2f)}, {set("drive", 5), set("tone", 100)})[0];
    CHECK(db(component(folded, 2000, 48000, 4800) / component(folded, 5000, 48000, 4800)) < -45);
    const auto invalid = alias.engine.stats().invalidEvents;
    alias.run({{0, 0}}, {set("drive", -1), set("tone", -1), set("level", 24.5f)});
    CHECK(alias.engine.stats().invalidEvents == invalid + 3);
}

// What the drive knob is for: at a guitar's own level it must change the
// distortion, not mainly the loudness. A 1 kHz sine at the reference peak
// (0.05, about -26 dBFS), tone open, level 0 dB: across the whole knob the
// loudness stays within 4 dB of the input (about as loud as bypassed; a
// clipped wave carries more power at the same peak) and moves less than 5 dB,
// and the distortion grows steadily. Before the output scaling the Overdrive rose 26 dB here while
// staying almost clean for most of its travel.
BESSEL_TEST(effects_drive_knobs_change_distortion_not_mainly_loudness, "effects") {
    struct Model { const char *type, *knob, *tone; float toneOpen, low, high; };
    for (const auto &m : {Model{"drive.overdrive", "drive", "tone", 100, 0, 10},
                          Model{"drive.mid_boost", "drive", "tone", 100, 0, 10},
                          Model{"drive.hard_clip", "drive", "tone", 100, 0, 10},
                          Model{"drive.fuzz", "drive", "tone", 100, 0, 10}}) {
        double quietest = 1e9, loudest = -1e9, previous = -1;
        for (int step = 0; step <= 4; ++step) {
            const float value = m.low + (m.high - m.low) * static_cast<float>(step) / 4;
            Rendered r(m.type, 1, 96000);
            const auto in = sine(1000, 96000, 96000, driveReferencePeak);
            const auto out = r.run({in}, {set(m.knob, value), set(m.tone, m.toneOpen), set("level", 0)})[0];
            const std::size_t span = 9600, from = out.size() - span;
            double power = 0;
            for (std::size_t n = from; n < out.size(); ++n) power += double(out[n]) * out[n];
            const double loudness = db(std::sqrt(power / span) / (driveReferencePeak / std::sqrt(2.0)));
            quietest = std::min(quietest, loudness); loudest = std::max(loudest, loudness);
            const std::vector<float> tail(out.begin() + static_cast<std::ptrdiff_t>(from), out.end());
            const double first = component(tail, 1000, 96000, span);
            double harmonics = 0;
            for (int k = 2; k <= 9; ++k) harmonics += std::pow(component(tail, 1000.0 * k, 96000, span), 2);
            const double thd = std::sqrt(harmonics) / first;
            CHECK(thd >= previous * .98); // Never less distorted further up the knob.
            previous = thd;
            // Fully up: plainly distorted. The mid boost keeps its clean path
            // in parallel and is the mildest, about 20 % here.
            if (step == 4) CHECK(thd > .15);
        }
        CHECK(loudest - quietest < 5);
        CHECK(loudest < 4 && quietest > -4);
    }
}

// The catalogue drives: the selected IDs, titles numbered 01-20 without gaps, distinct names and
// voicings, the model's own defaults, listed after the four original drives (21-24), right after the
// compressor. Every model, at a guitar's level (a 1 kHz sine at the reference peak, tone open):
// finite, about as loud as bypassed with its drive control at 0 and 10 (within 9 dB: the fixed peaks and tone
// filters are not counted in the output scaling; a boost is louder at 10, by more than 12 dB),
// and more distorted at 10 than at 0 (the octave fuzz: a strong octave at once). An uneven bias
// makes even harmonics.
BESSEL_TEST(drive_models_catalogue_is_complete_and_voiced, "effects") {
    const auto models = driveModels();
    CHECK(models.size() == 20 && catalogueSelection().at("drive").size() == 20);
    std::size_t first_ = 0;
    while (first_ < effectTypes().size() && effectTypes()[first_].typeId != "drive.overdrive") ++first_;
    CHECK(first_ > 0); // After the compressor and its preset models.
    const auto *before = findPresetModel(effectTypes()[first_ - 1].typeId);
    CHECK(before && before->base == "dynamics.compressor");
    std::set<std::string> names;
    for (std::size_t i = 0; i < legacyDriveModels().size(); ++i) {
        const auto &legacy = legacyDriveModels()[i];
        CHECK(effectTypes()[first_ + i].typeId == legacy.typeId && effectTypes()[first_ + i].title == legacy.title);
        CHECK(modelNumber(legacy.title) == 21 + static_cast<int>(i));
        CHECK(names.insert(std::string(modelName(legacy.title))).second);
    }
    std::set<std::tuple<int, float, float, float, float, float, float, float, float, float, float, float>> voicings;
    for (std::size_t i = 0; i < models.size(); ++i) {
        const auto &m = models[i];
        const auto selected = selectedId("drive", i);
        const char *id = selected.c_str();
        checkSelected("drive", i, m.typeId, m.title, names);
        CHECK(findDriveModel(id) == &m);
        CHECK(voicings.insert({m.clip, m.preHighpassHz, m.preMidHz, m.preMidDb, m.gainMinDb, m.gainMaxDb, m.bias, m.blend,
                               m.toneLowHz, m.toneHighHz, m.postMidHz, m.postMidDb}).second);
        CHECK(m.family < driveModelFamilies.size() && m.group < driveModelGroups.size() && m.clip <= 5);
        CHECK(m.toneLowHz > 100 && m.toneHighHz > m.toneLowHz && m.gainMaxDb >= m.gainMinDb);
        // Schema 10: each model's own panel (drive_topologies.hpp). Its drive control starts at the
        // model's Drive, its Tone (where it has one) at the model's Tone; the outputs at 0 dB.
        const auto params = effectParameters(id);
        const auto first = [&](std::initializer_list<const char *> ids) -> std::string {
            for (const auto *x : ids)
                for (const auto &d : params) if (d.id == x) return x;
            return {};
        };
        const auto amount = first({"gain", "drive", "distortion", "fuzz", "sustain", "boost"});
        const auto output = first({"level", "volume", "output"});
        const bool tone = !first({"tone"}).empty();
        CHECK(isTopologyDrive(id) && (amount.empty() || defaultOf(id, amount) == m.drive));
        CHECK(!tone || defaultOf(id, "tone") == m.tone);
        CHECK(output.empty() || defaultOf(id, output) == 0);
        const auto &type = effectTypes()[first_ + legacyDriveModels().size() + i];
        CHECK(type.typeId == m.typeId && type.title == m.title && type.category == "Drive");
        // Its sound: the drive control at 0 and 10 (the bit crusher: 16 and 3 bits), Tone open.
        const auto in = sine(1000, 48000, 12000, driveReferencePeak);
        double thd[2]{}, octave = 0;
        for (int k = 0; k < 2; ++k) {
            Rendered r(std::string(m.typeId), 1, 48000);
            std::vector<ParameterEvent> events;
            if (!amount.empty()) events.push_back(set(amount, k * 10.f));
            else events.push_back(set("bits", k ? 3.f : 16.f));
            if (tone) events.push_back(set("tone", 100));
            const auto out = r.run({in}, events)[0];
            const std::size_t span = 4800, from = out.size() - span;
            double power = 0;
            for (std::size_t n = from; n < out.size(); ++n) { CHECK(std::isfinite(out[n])); power += double(out[n]) * out[n]; }
            const double loudness = db(std::sqrt(power / span) / (driveReferencePeak / std::sqrt(2.0)));
            if (!(loudness > -9 && loudness < 9)) std::printf("  %s %s %d: %.1f dB\n", std::string(m.title).c_str(), amount.c_str(), k * 10, loudness);
            if (m.group == 0 && k == 1) CHECK(loudness > 12); // A boost is louder with its gain up.
            else CHECK(loudness > -9 && loudness < 9);
            const std::vector<float> tail(out.begin() + static_cast<std::ptrdiff_t>(from), out.end());
            double harmonics = 0;
            for (int h = 2; h <= 9; ++h) harmonics += std::pow(component(tail, 1000.0 * h, 48000, span), 2);
            thd[k] = std::sqrt(harmonics) / component(tail, 1000, 48000, span);
            if (k == 0) octave = component(tail, 2000, 48000, span) / component(tail, 1000, 48000, span);
        }
        if (m.clip == 4) { CHECK(octave > .3); continue; } // The octave is there from the start.
        if (m.bias >= .1f && m.clip != 5) { // Uneven: a second harmonic at its own Drive.
            Rendered r(std::string(m.typeId), 1, 48000);
            const auto out = r.run({in}, tone ? std::vector<ParameterEvent>{set("tone", 100)} : std::vector<ParameterEvent>{})[0];
            const std::vector<float> tail(out.end() - 4800, out.end());
            const double h2 = component(tail, 2000, 48000, 4800) / component(tail, 1000, 48000, 4800);
            if (!(h2 > .02)) std::printf("  %s: H2 %.4f\n", std::string(m.title).c_str(), h2);
            CHECK(h2 > .02);
        }
        if (!(thd[1] > thd[0])) std::printf("  %s: THD %.4f at 0, %.4f at 10\n", std::string(m.title).c_str(), thd[0], thd[1]);
        CHECK(thd[1] > thd[0]);
    }
}

// The catalogue reverbs: the selected IDs, titles numbered 01-15 without gaps, distinct names, the
// model's own defaults and no space switch, listed after reverb.room (16). Every model: an impulse leaves a
// finite tail that is there 50 ms after the pre-delay and then falls at least 60 % as fast as its
// decay time says (60 dB per decay time), judged up to 1.5 s or three decay times, whichever is
// sooner (a short window keeps the sanitizer runs within their time).
BESSEL_TEST(reverb_models_catalogue_is_complete_and_decays, "effects") {
    const auto models = reverbModels();
    CHECK(models.size() == 15 && catalogueSelection().at("reverb").size() == 15);
    std::size_t room = 0;
    while (room < effectTypes().size() && effectTypes()[room].typeId != "reverb.room") ++room;
    CHECK(effectTypes()[room].title == reverbRoomTitle && modelNumber(reverbRoomTitle) == 16);
    std::set<std::string> names;
    for (std::size_t i = 0; i < models.size(); ++i) {
        const auto &m = models[i];
        const auto selected = selectedId("reverb", i);
        const char *id = selected.c_str();
        checkSelected("reverb", i, m.typeId, m.title, names);
        CHECK(findReverbModel(id) == &m);
        CHECK(effectTypes()[room + 1 + i].typeId == m.typeId && effectTypes()[room + 1 + i].category == "Reverb");
        CHECK(m.group < reverbModelGroups.size() && m.base <= 3 && m.decay >= .2f && m.decay <= 20);
        CHECK(defaultOf(id, "decay") == m.decay && defaultOf(id, "mix") == m.mix && defaultOf(id, "type") == -1000);
        const double rate = 16000, until = std::min(3.0 * m.decay, 1.5) + m.predelay / 1000.0;
        const auto frames = static_cast<std::size_t>(rate * (until + .4));
        std::vector<float> impulse(frames, 0.f);
        impulse[0] = 1;
        Rendered r(std::string(m.typeId), 1, rate);
        const auto out = r.run({impulse}, {set("mix", 100)})[0];
        const auto level = [&](double from, double span) {
            double sum = 0;
            const auto a = static_cast<std::size_t>(from * rate), n = static_cast<std::size_t>(span * rate);
            for (std::size_t k = a; k < std::min(out.size(), a + n); ++k) { CHECK(std::isfinite(out[k])); sum += double(out[k]) * out[k]; }
            return 10 * std::log10(sum / static_cast<double>(n) + 1e-30);
        };
        const double start = m.predelay / 1000.0 + .05, early = level(start, .05), late = level(until, .3);
        const double wanted = .6 * 60 * (until + .15 - start - .025) / m.decay; // Window centres apart.
        if (!(early > -60 && late < early - wanted)) std::printf("  %s: %.1f dB, then %.1f dB (wanted %.1f lower)\n", std::string(m.title).c_str(), early, late, wanted);
        CHECK(early > -60 && late < early - wanted);
    }
}

// The catalogue delays: the selected IDs, titles numbered 01-14 without gaps, distinct names,
// their own defaults on delay.digital's controls, listed after delay.digital (15). Every model:
// an impulse (feedback 0, mix 100) first comes back at its time (a second tap's, when earlier),
// give or take its swing, finite, and nothing comes back before.
BESSEL_TEST(delay_models_catalogue_is_complete_and_repeats_on_time, "effects") {
    const auto models = delayModels();
    CHECK(models.size() == 14 && catalogueSelection().at("delay").size() == 14);
    std::size_t digital = 0;
    while (digital < effectTypes().size() && effectTypes()[digital].typeId != "delay.digital") ++digital;
    CHECK(effectTypes()[digital].title == digitalDelayTitle && modelNumber(digitalDelayTitle) == 15);
    std::set<std::string> names;
    for (std::size_t i = 0; i < models.size(); ++i) {
        const auto &m = models[i];
        const auto selected = selectedId("delay", i);
        const char *id = selected.c_str();
        checkSelected("delay", i, m.typeId, m.title, names);
        CHECK(findDelayModel(id) == &m);
        CHECK(effectTypes()[digital + 1 + i].typeId == m.typeId && effectTypes()[digital + 1 + i].category == "Delay");
        CHECK(m.group < delayModelGroups.size() && defaultOf(id, "time") == m.time && defaultOf(id, "mix") == m.mix);
        CHECK(effectParameterChoices(id, "division").size() == delayDivisionBeats.size());
        const double rate = 24000;
        std::vector<float> impulse(static_cast<std::size_t>(rate * .8), 0.f);
        impulse[0] = 1;
        Rendered r(std::string(m.typeId), 1, rate);
        const auto out = r.run({impulse}, {set("feedback", 0), set("mix", 100)})[0];
        std::size_t first = 0;
        for (std::size_t k = 2; k < out.size() && first == 0; ++k) {
            CHECK(std::isfinite(out[k]));
            if (std::abs(out[k]) > .01f) first = k;
        }
        const double expected = m.time / 1000.0 * (m.tap2Gain > 0 ? std::min(1.f, m.tap2Ratio) : 1.f);
        const double arrived = static_cast<double>(first) / rate;
        if (!(arrived > expected - .002 && arrived < expected + 2 * m.modDepthMs / 1000.0 + .003))
            std::printf("  %s: first at %.4f s, expected %.4f s\n", std::string(m.title).c_str(), arrived, expected);
        CHECK(arrived > expected - .002 && arrived < expected + 2 * m.modDepthMs / 1000.0 + .003);
    }
}

// The catalogue choruses, flangers and phasers: the selected IDs, titles numbered without gaps,
// distinct names, their own defaults on their module's controls, listed after the original type
// (13, 12, 10). Every
// model at its defaults, a 440 Hz sine in: finite, not the input unchanged, and its loudness
// between 18 dB below (a comb notch may sit on the tone) and 12 dB above it.
BESSEL_TEST(modulation_models_catalogue_is_complete_and_moves, "effects") {
    CHECK(chorusModels().size() == 12 && flangerModels().size() == 11 && phaserModels().size() == 9);
    const auto check = [](std::string_view original, std::string_view title, int number, std::string_view module, auto models) {
        CHECK(models.size() == catalogueSelection().at(module).size());
        std::size_t at = 0;
        while (at < effectTypes().size() && effectTypes()[at].typeId != original) ++at;
        CHECK(effectTypes()[at].title == title && modelNumber(title) == number);
        std::set<std::string> names;
        for (std::size_t i = 0; i < models.size(); ++i) {
            const auto &m = models[i];
            const auto selected = selectedId(module, i);
            const char *id = selected.c_str();
            checkSelected(module, i, m.typeId, m.title, names);
            CHECK(effectTypes()[at + 1 + i].typeId == m.typeId);
            // (3C: the one-knob and vibe phasers' own panels: Speed; the mix on the Expert page, or Mode.)
            const bool own = hasOwnPanelSince3C(id);
            CHECK(defaultOf(id, own ? "speed" : "rate") == m.rate);
            CHECK(defaultOf(id, "mix") == m.mix || defaultOf(id, "ex_mix") == m.mix || defaultOf(id, "mode") == 0);
            const double rate = 24000;
            const auto in = sine(440, rate, static_cast<std::size_t>(rate * 1.5), .25f);
            Rendered r(std::string(m.typeId), 1, rate);
            const auto out = r.run({in})[0];
            double inPower = 0, outPower = 0, change = 0;
            for (std::size_t k = 0; k < out.size(); ++k) {
                CHECK(std::isfinite(out[k]));
                inPower += double(in[k]) * in[k]; outPower += double(out[k]) * out[k];
                change = std::max(change, double(std::abs(out[k] - in[k])));
            }
            const double loudness = 10 * std::log10(outPower / inPower);
            if (!(loudness > -18 && loudness < 12 && change > .01)) std::printf("  %s: %.1f dB, change %.4f\n", std::string(m.title).c_str(), loudness, change);
            CHECK(loudness > -18 && loudness < 12 && change > .01);
        }
    };
    check("modulation.chorus", chorusTitle, 13, "modulation.chorus", chorusModels());
    check("modulation.flanger", flangerTitle, 12, "modulation.flanger", flangerModels());
    check("modulation.phaser", phaserTitle, 10, "modulation.phaser", phaserModels());
    for (const auto &m : chorusModels()) CHECK(findModulationModel(m.typeId) == &m);
    for (const auto &m : flangerModels()) CHECK(findModulationModel(m.typeId) == &m);
    for (const auto &m : phaserModels()) CHECK(findPhaserModel(m.typeId) == &m && effectParameterChoices(m.typeId, "stages").size() == 5);
}

// Preset models (wah, compressor, tremolo, gate, enhancer, multitap, matrix, dense, pitch): the
// selected IDs, titles numbered 01... without gaps, then the base with the next number; each takes all its
// settings (they are its defaults, every one accepted by the base structure), shares the base's
// choices, and passes a guitar-like signal through finitely. Distinct settings within a family.
BESSEL_TEST(preset_models_take_their_settings, "effects") {
    CHECK(presetModels().size() == 70 && presetFamilies().size() == 9);
    for (const auto &family : presetFamilies()) {
        std::size_t at = 0;
        while (at < effectTypes().size() && effectTypes()[at].typeId != family.base) ++at;
        CHECK(at < effectTypes().size() && effectTypes()[at].title == family.title);
        int count = 0;
        std::set<std::vector<float>> settings;
        std::set<std::string> titles;
        for (const auto &m : presetModels()) {
            if (m.base != family.base) continue;
            ++count;
            CHECK(effectTypes()[at + static_cast<std::size_t>(count)].typeId == m.typeId);
            checkSelected(family.base, static_cast<std::size_t>(count - 1), m.typeId, m.title, titles);
            CHECK(findPresetModel(m.typeId) == &m && m.group < family.groups.size());
            const auto definitions = effectParameters(m.typeId);
            if (isTopologyEffect(m.typeId)) { // 3C: a compressor or tremolo on its own core and panel.
                CHECK(!definitions.empty() && definitions.back().id == "bypass");
                std::vector<float> values;
                for (const auto &v : m.values) values.push_back(v.value);
                CHECK(settings.insert(values).second);
                Rendered r(std::string(m.typeId), 1, 24000);
                const auto out = r.run({sine(220, 24000, 6000, .1f)});
                for (const float x : out[0]) CHECK(std::isfinite(x));
                continue;
            }
            CHECK(definitions.size() == effectParameters(m.base).size());
            std::vector<float> values;
            for (const auto &v : m.values) {
                bool found = false;
                for (const auto &d : definitions)
                    if (d.id == v.id) { found = true; CHECK(d.defaultValue == v.value && v.value >= d.minimum && v.value <= d.maximum); }
                CHECK(found);
                values.push_back(v.value);
            }
            CHECK(settings.insert(values).second);
            // Not the base itself: at least one setting differs from the base's default.
            bool differs = false;
            for (const auto &v : m.values)
                for (const auto &d : effectParameters(m.base)) differs = differs || (d.id == v.id && d.defaultValue != v.value);
            CHECK(differs);
            NodeSpec spec = node("fx", "gain", 2);
            spec.typeId = std::string(m.base);
            auto plain = makeBuiltinRegistry().create(spec, {48000, 128, 8});
            for (const auto &v : m.values) CHECK(plain.processor->setParameter(v.id, v.value));
            for (const auto &d : definitions)
                if (!effectParameterChoices(m.base, d.id).empty()) CHECK(effectParameterChoices(m.typeId, d.id).size() == effectParameterChoices(m.base, d.id).size());
            Rendered r(std::string(m.typeId), 1, 24000);
            const auto out = r.run({sine(220, 24000, 6000, .1f)})[0];
            for (const float x : out) CHECK(std::isfinite(x));
        }
        CHECK(count > 0 && static_cast<std::size_t>(count) == catalogueSelection().at(family.base).size());
        CHECK(count + 1 == modelNumber(family.title));
    }
}

// Manual measurement, not part of the automatic suite (the "drive_sweep"
// group is not listed for ctest): prints loudness and distortion of every
// drive model across its knob for a 220 Hz sine at two guitar levels.
// Reproduces the before/after tables of the 2026-11-17 drive calibration
// record: build/core-debug/bin/bessel_core_tests --group drive_sweep
BESSEL_TEST(drive_sweep_prints_loudness_and_distortion_per_knob_position, "drive_sweep") {
    const double rate = 48000, hz = 220;
    const auto measure = [&](const std::string &type, const char *knob, float value, float peak) {
        Rendered r(type, 1, rate);
        const auto input = sine(hz, rate, 48000, peak);
        const auto out = r.run({input}, {set(knob, value)})[0];
        const std::size_t from = 24000, span = 24000;
        double power = 0, inPower = 0;
        for (std::size_t n = from; n < from + span; ++n) {
            power += double(out[n]) * out[n];
            inPower += double(input[n]) * input[n];
        }
        const std::vector<float> tail(out.begin() + static_cast<std::ptrdiff_t>(from), out.end());
        double harmonics = 0;
        for (int k = 2; k <= 10; ++k) harmonics += std::pow(component(tail, hz * k, rate, span), 2);
        std::printf("%-16s %-10s %5.1f  in %5.1f dBFS  gain %+5.1f dB  THD %6.2f %%\n", type.c_str(), knob, value,
                    db(peak), 10 * std::log10(power / inPower), 100 * std::sqrt(harmonics) / component(tail, hz, rate, span));
    };
    for (const float peak : {.03f, .1f}) {
        for (const char *type : {"drive.overdrive", "drive.mid_boost", "drive.hard_clip", "drive.fuzz"})
            for (float d : {0.f, 2.f, 4.f, 6.f, 8.f, 10.f}) measure(type, "drive", d, peak);
    }
    CHECK(true);
}

BESSEL_TEST(effects_tremolo_swings_the_level_between_one_and_one_minus_depth, "effects") {
    for (const double rate : {44100.0, 48000.0}) {
        // A steady input shows the gain itself: 1 - depth (0.5 - 0.5 cos).
        Rendered tremolo("modulation.tremolo", 2, rate);
        const std::vector<float> steady(static_cast<std::size_t>(2 * rate), 1.f);
        const auto out = tremolo.run({steady, steady}, {set("rate", 5), set("depth", 60)});
        float low = 2, high = 0; double mean = 0;
        const auto from = static_cast<std::size_t>(rate);
        for (std::size_t n = from; n < out[0].size(); ++n) {
            low = std::min(low, out[0][n]); high = std::max(high, out[0][n]); mean += out[0][n];
            CHECK(out[0][n] == out[1][n]); // Both channels move together.
        }
        CHECK_NEAR(low, .4, 2e-3); CHECK_NEAR(high, 1, 2e-3);
        CHECK_NEAR(mean / static_cast<double>(out[0].size() - from), .7, 2e-3);
        const auto span = static_cast<std::size_t>(rate); // Five whole cycles.
        CHECK_NEAR(component(out[0], 5, rate, span), .3, 2e-3);  // A sine of depth / 2 ...
        CHECK(component(out[0], 10, rate, span) < 1e-3);         // ... and nothing else.
    }
    Rendered flat("modulation.tremolo");
    const auto input = sine(440, 48000, 4800);
    CHECK(flat.run({input}, {set("depth", 0)})[0] == input);
    const auto invalid = flat.engine.stats().invalidEvents;
    flat.run({{0, 0}}, {set("rate", .04f), set("depth", 101), set("mode", 2), set("waveform", 3),
                        set("waveform", .5f), set("phase", 181)});
    CHECK(flat.engine.stats().invalidEvents == invalid + 6);

    const std::vector<float> steady(96000, 1.f);
    const auto range = [](const std::vector<float> &v) {
        float lo = 2, hi = -1;
        for (std::size_t n = 48000; n < v.size(); ++n) { lo = std::min(lo, v[n]); hi = std::max(hi, v[n]); }
        return std::pair{lo, hi};
    };
    // Phase 180: the sides alternate. For a sine u(t + half) = 1 - u(t), so the two gains
    // always add up to 2 - depth.
    Rendered alternate("modulation.tremolo", 2);
    auto out = alternate.run({steady, steady}, {set("depth", 60), set("phase", 180)});
    for (std::size_t n = 48000; n < out[0].size(); ++n) CHECK_NEAR(out[0][n] + out[1][n], 1.4f, 1e-5);
    // Square: only the two levels 1 and 1 - depth.
    Rendered square("modulation.tremolo");
    out = square.run({steady}, {set("depth", 60), set("waveform", 2)});
    for (std::size_t n = 0; n < out[0].size(); ++n) CHECK(out[0][n] == 1.f || std::abs(out[0][n] - .4f) < 1e-6f);
    CHECK_NEAR(range(out[0]).first, .4f, 1e-6);
    CHECK(range(out[0]).second == 1.f);
    // Triangle: straight ramps, the mean half way between 1 and 1 - depth.
    Rendered triangle("modulation.tremolo");
    out = triangle.run({steady}, {set("rate", 4), set("depth", 60), set("waveform", 1)});
    double mean = 0;
    for (std::size_t n = 48000; n < 96000; ++n) mean += out[0][n];
    CHECK_NEAR(mean / 48000, .7, 2e-3);
    CHECK_NEAR(range(out[0]).first, .4f, 2e-3);
    // Auto-pan, depth 100 %: the image swings fully from side to side, the near side stays at
    // unity, and a mono node is left as it is.
    Rendered pan("modulation.tremolo", 2);
    out = pan.run({steady, steady}, {set("mode", 1), set("depth", 100)});
    for (std::size_t n = 48000; n < out[0].size(); ++n) CHECK(std::max(out[0][n], out[1][n]) == 1.f);
    CHECK(range(out[0]).first < .01f && range(out[1]).first < .01f);
    Rendered monoPan("modulation.tremolo");
    CHECK(monoPan.run({input}, {set("mode", 1), set("depth", 100)})[0] == input);
}
BESSEL_TEST(effects_phaser_notches_follow_the_corner_and_feedback_adds_a_peak, "effects") {
    const double rate = 48000, corner = 600;
    // Four all-pass stages reach 180 and 540 degrees at tan(pi/8) and
    // tan(3 pi/8) times the corner (in the stages' own warped frequency).
    const auto notch = [&](double factor) {
        return rate / std::numbers::pi * std::atan(std::tan(std::numbers::pi * corner / rate) * factor);
    };
    const std::vector<ParameterEvent> still{set("depth", 0), set("centre", 600), set("feedback", 0)};
    for (const double factor : {std::tan(std::numbers::pi / 8), std::tan(3 * std::numbers::pi / 8)}) {
        Rendered phaser("modulation.phaser", 1, rate);
        CHECK(gainDb(phaser, notch(factor), rate, still) < -35);
    }
    // At the corner itself the stages total 360 degrees: nothing changes. Far
    // below it the turn is small: |1 + e^(-j 8 atan(40/600))| / 2 = -0.31 dB.
    Rendered atCorner("modulation.phaser", 1, rate), below("modulation.phaser", 1, rate);
    CHECK_NEAR(gainDb(atCorner, 600, rate, still), 0, .1);
    CHECK_NEAR(gainDb(below, 40, rate, still), -.31, .1);
    // Feedback 0.7: at the corner 0.5 (1 + 1 / (1 - 0.7)) = +6.7 dB. Where the
    // stages invert the signal it becomes 0.5 (1 - 1 / 1.7) = -13.7 dB: feedback
    // trades the depth of the notch for a resonant peak between notches.
    const std::vector<ParameterEvent> sharp{set("depth", 0), set("centre", 600), set("feedback", 70)};
    Rendered peak("modulation.phaser", 1, rate), deep("modulation.phaser", 1, rate);
    CHECK_NEAR(gainDb(peak, 600, rate, sharp), 6.7, .2);
    CHECK_NEAR(gainDb(deep, notch(std::tan(std::numbers::pi / 8)), rate, sharp), -13.7, .3);
    // Sweeping: a tone parked on the resting notch is let through and cut in turn.
    Rendered sweep("modulation.phaser", 2, rate);
    const auto tone = sine(notch(std::tan(std::numbers::pi / 8)), rate, 96000);
    const auto out = sweep.run({tone, tone}, {set("rate", 1), set("depth", 100), set("centre", 600), set("feedback", 0)});
    double quietest = 1e9, loudest = 0;
    for (std::size_t at = 48000; at + 1200 <= 96000; at += 1200) {
        const double level = rms(out[0], at, 1200);
        quietest = std::min(quietest, level); loudest = std::max(loudest, level);
    }
    CHECK(db(loudest / quietest) > 12);
    for (auto sample : out[1]) CHECK(std::isfinite(sample));
    const auto invalid = sweep.engine.stats().invalidEvents;
    sweep.run({{0, 0}, {0, 0}}, {set("centre", 99), set("feedback", 91), set("rate", 11), set("stages", 5),
                                 set("mix", 101)});
    CHECK(sweep.engine.stats().invalidEvents == invalid + 5);
    // Eight stages (choice 3) reach 180, 540, 900 and 1260 degrees: notches at
    // tan(k pi / 16) times the corner for odd k; the four-stage notches pass.
    const std::vector<ParameterEvent> eight{set("stages", 3), set("depth", 0), set("centre", 600), set("feedback", 0)};
    for (const double k : {1.0, 3.0, 5.0}) {
        Rendered phaser("modulation.phaser", 1, rate);
        CHECK(gainDb(phaser, notch(std::tan(k * std::numbers::pi / 16)), rate, eight) < -35);
    }
    Rendered passes("modulation.phaser", 1, rate);
    CHECK(gainDb(passes, notch(std::tan(std::numbers::pi / 8)), rate, eight) > -10);
    // Mix 0 is the dry signal, bit for bit.
    Rendered dry("modulation.phaser", 1, rate);
    const auto input = sine(440, rate, 4800, .5f);
    CHECK(dry.run({input}, {set("mix", 0)})[0] == input);
}
BESSEL_TEST(effects_flanger_comb_follows_the_delay_and_feedback, "effects") {
    const double rate = 48000;
    // 2 ms: notches at 250, 750 Hz ...; peaks at 0, 500 Hz ...
    const std::vector<ParameterEvent> comb{set("depth", 0), set("delay", 2), set("feedback", 0)};
    Rendered n1("modulation.flanger", 1, rate), n2("modulation.flanger", 1, rate), p1("modulation.flanger", 1, rate);
    CHECK(gainDb(n1, 250, rate, comb) < -40);
    CHECK(gainDb(n2, 750, rate, comb) < -40);
    CHECK_NEAR(gainDb(p1, 500, rate, comb), 0, .05);
    // Feedback 0.5: peak 0.5 (1 + 1 / 0.5) = +3.52 dB, notch 0.5 (1 - 1 / 1.5) = -15.56 dB.
    const std::vector<ParameterEvent> resonant{set("depth", 0), set("delay", 2), set("feedback", 50)};
    Rendered rp("modulation.flanger", 1, rate), rn("modulation.flanger", 1, rate);
    CHECK_NEAR(gainDb(rp, 500, rate, resonant), 3.52, .1);
    CHECK_NEAR(gainDb(rn, 250, rate, resonant), -15.56, .2);
    // Negative feedback turns it over: 0.5 (1 + 1 / 1.5) = -1.58 dB and 0.5 (1 - 1 / 0.5) = -6.02 dB.
    const std::vector<ParameterEvent> inverted{set("depth", 0), set("delay", 2), set("feedback", -50)};
    Rendered ip("modulation.flanger", 1, rate), in("modulation.flanger", 1, rate);
    CHECK_NEAR(gainDb(ip, 500, rate, inverted), -1.58, .1);
    CHECK_NEAR(gainDb(in, 250, rate, inverted), -6.02, .2);
    // A shorter delay moves the first notch up: 1 ms puts it at 500 Hz.
    Rendered shorter("modulation.flanger", 1, rate);
    CHECK(gainDb(shorter, 500, rate, {set("depth", 0), set("delay", 1), set("feedback", 0)}) < -40);
    // The base delay reaches 15 ms: 10 ms puts the first notch at 50 Hz.
    Rendered longer("modulation.flanger", 1, rate);
    CHECK(gainDb(longer, 50, rate, {set("depth", 0), set("delay", 10), set("feedback", 0)}) < -40);
    // Mix 0 is the dry signal, bit for bit.
    Rendered dry("modulation.flanger", 1, rate);
    const auto input = sine(440, rate, 4800, .5f);
    CHECK(dry.run({input}, {set("mix", 0)})[0] == input);
    // Sweeping at depth 100 % moves the delay between 1 and 4 ms: a 250 Hz tone
    // (the 2 ms notch) is passed and cut in turn; the output stays bounded.
    Rendered sweep("modulation.flanger", 2, rate);
    const auto tone = sine(250, rate, 480000);
    const auto out = sweep.run({tone, tone}, {set("rate", .5f), set("depth", 100), set("delay", 2), set("feedback", 80)});
    double quietest = 1e9, loudest = 0;
    for (std::size_t at = 240000; at + 1920 <= 480000; at += 1920) {
        const double level = rms(out[0], at, 1920);
        quietest = std::min(quietest, level); loudest = std::max(loudest, level);
    }
    CHECK(db(loudest / quietest) > 12);
    for (auto sample : out[0]) CHECK(std::isfinite(sample) && std::abs(sample) < 2);
    const auto invalid = sweep.engine.stats().invalidEvents;
    sweep.run({{0, 0}, {0, 0}}, {set("delay", .1f), set("feedback", 96), set("rate", 11), set("mix", -1)});
    CHECK(sweep.engine.stats().invalidEvents == invalid + 4);
}

// Drive Input: Instrument (the default) changes nothing; Line treats a signal
// driveLineDb above a guitar's level as that guitar: the output equals the
// Instrument output for the input lowered by driveLineDb, raised by it again.
BESSEL_TEST(effects_drive_input_line_matches_instrument_at_guitar_level, "effects") {
    const float g = std::pow(10.f, driveLineDb / 20.f);
    for (const char *type : {"drive.overdrive", "drive.mid_boost", "drive.hard_clip", "drive.fuzz"}) {
        CHECK(effectParameterChoices(type, "input").size() == 2);
        CHECK(effectParameterChoices(type, "input")[1] == "Line");
        const auto guitar = sine(220, 48000, 4800, .05f);
        std::vector<float> line(guitar);
        for (auto &x : line) x *= g;
        Rendered plain(type), instrument(type), lined(type);
        const auto a = plain.run({guitar});
        const auto b = instrument.run({guitar}, {set("input", 0)});
        // Instrument is the default; setting it explicitly changes nothing
        // (and is exact arithmetic: the scale factors are 1).
        for (std::size_t n = 0; n < a[0].size(); ++n) CHECK(a[0][n] == b[0][n]);
        const auto c = lined.run({line}, {set("input", 1)});
        for (std::size_t n = 0; n < a[0].size(); ++n) CHECK_NEAR(c[0][n], a[0][n] * g, 1e-4f * g);
        Rendered refuse(type);
        const auto before = refuse.engine.stats().invalidEvents;
        refuse.run({guitar}, {set("input", .5f)}); // Only 0 or 1: not taken.
        CHECK(refuse.engine.stats().invalidEvents == before + 1);
    }
}

// 01 Input. The endpoint reads its interface pair (its channel and the next).
// References follow the manual: Left / Right take one side, Average is their
// mean, Stereo the pair as it is; the defaults leave the signal untouched.
namespace {
ParameterEvent input(std::string_view id, float value) { return {"i", id, value, 0, 0}; }
}
BESSEL_TEST(input_endpoint_defaults_pass_every_sample_unchanged, "effects") {
    std::vector<float> left(1000), right(1000);
    for (std::size_t n = 0; n < left.size(); ++n) {
        left[n] = std::sin(static_cast<float>(n) * .37f) * .9f;
        right[n] = std::cos(static_cast<float>(n) * .11f) * -.6f;
    }
    for (std::uint32_t channels : {1u, 2u}) {
        Engine engine;
        engine.prepare({48000, 128, 8});
        CHECK(engine.loadRig(identity(channels), {}).empty());
        const auto out = run(engine, {left, right}, channels);
        CHECK(out[0] == left);
        if (channels == 2) CHECK(out[1] == right);
    }
    // A one-channel endpoint on the side-chain pair reads its own channel.
    Engine engine;
    engine.prepare({48000, 128, 8});
    auto rig = identity(1);
    rig.nodes[0].interfaceChannel = 2;
    CHECK(engine.loadRig(rig, {}).empty());
    const auto out = run(engine, {left, left, right, left}, 1);
    CHECK(out[0] == right);
}

BESSEL_TEST(input_endpoint_channel_modes_pick_from_the_pair, "effects") {
    const std::vector<float> left(64, .5f), right(64, -.25f);
    // {mode, stereo endpoint L, R, one-channel endpoint}
    const std::array<std::array<float, 4>, 4> expected{{{0, .5f, .5f, .5f},
                                                        {1, -.25f, -.25f, -.25f},
                                                        {2, .125f, .125f, .125f},
                                                        {3, .5f, -.25f, .5f}}};
    for (const auto &row : expected)
        for (std::uint32_t channels : {1u, 2u}) {
            Engine engine;
            engine.prepare({48000, 128, 8});
            CHECK(engine.loadRig(identity(channels), {}).empty());
            const std::vector<ParameterEvent> events{input("channel", row[0])};
            const auto out = run(engine, {left, right}, channels, events);
            for (std::size_t f = 0; f < left.size(); ++f) {
                CHECK_NEAR(out[0][f], channels == 2 ? row[1] : row[3], 1e-7);
                if (channels == 2) CHECK_NEAR(out[1][f], row[2], 1e-7);
            }
        }
    // The partner of the pair is missing (host gives one channel): silence.
    Engine engine;
    engine.prepare({48000, 128, 8});
    CHECK(engine.loadRig(identity(1), {}).empty());
    const std::vector<ParameterEvent> events{input("channel", 1)};
    const auto silent = run(engine, {left}, 1, events);
    for (float v : silent[0]) CHECK(v == 0);
}

BESSEL_TEST(input_endpoint_gate_opens_above_and_closes_below_its_threshold, "effects") {
    const double rate = 48000;
    const auto loud = sine(1000, rate, 12000, .1f);    // -20 dBFS: above -40.
    const auto quiet = sine(1000, rate, 48000, .001f); // -60 dBFS: below, for 1 s.
    std::vector<float> signal = quiet;                 // starts quiet, so the gate closes
    signal.insert(signal.end(), loud.begin(), loud.end());
    signal.insert(signal.end(), quiet.begin(), quiet.end());
    Engine engine;
    engine.prepare({rate, 128, 8});
    CHECK(engine.loadRig(identity(1), {}).empty());
    const std::vector<ParameterEvent> events{input("threshold", -40)};
    const auto out = run(engine, {signal}, 1, events)[0];
    const auto peak = [&](std::size_t from, std::size_t to) {
        float p = 0;
        for (auto n = from; n < to; ++n) p = std::max(p, std::abs(out[n]));
        return p;
    };
    // Quiet start: down by far more than 40 dB once the hold (50 ms) and
    // about eight release times (100 ms) have passed.
    CHECK(peak(43200, 48000) < .001f * .01f);
    // Loud: open within a few attack times (1 ms), then passes it unchanged.
    for (std::size_t n = 48000 + 480; n < 60000; ++n) CHECK_NEAR(out[n], signal[n], 1e-4);
    // Quiet again: still open during the hold, closed well after it.
    CHECK(peak(60000, 60000 + 1200) > .0009f);
    CHECK(peak(60000 + 43200, 108000) < .001f * .01f);
    // At its -90 bottom the gate is off: the quiet signal passes exactly.
    Engine off;
    off.prepare({rate, 128, 8});
    CHECK(off.loadRig(identity(1), {}).empty());
    const std::vector<ParameterEvent> offEvents{input("threshold", -40), input("threshold", inputGateOffDb)};
    CHECK(run(off, {quiet}, 1, offEvents)[0] == quiet);
}

BESSEL_TEST(input_endpoint_processing_allocates_nothing, "effects") {
    const auto definitions = effectParameters("utility.input");
    CHECK(definitions.size() == 2);
    CHECK(effectParameterChoices("utility.input", "channel").size() == 4);
    for (std::uint32_t channels : {1u, 2u}) {
        auto module = makeBuiltinRegistry().create(node("i", "input", channels), {48000, 4097, 8});
        CHECK(module.descriptor.parameters == definitions);
        std::vector<float> a(4097, .3f), b(4097, -.3f), x(4097), y(4097);
        const float *pairData[] = {a.data(), b.data()};
        float *outData[] = {x.data(), y.data()};
        const ConstAudioPort in{{pairData, 2}};
        const AudioPort out{{outData, channels}};
        {
            AllocationProbe probe;
            module.processor->process({&in, 1}, {&out, 1}, 4097);
            for (const auto &definition : definitions) {
                CHECK(module.processor->setParameter(definition.id, definition.maximum));
                CHECK(module.processor->setParameter(definition.id, definition.minimum));
                CHECK(!module.processor->setParameter(definition.id, definition.maximum + 1));
                CHECK(module.processor->setParameter(definition.id, definition.defaultValue));
            }
            CHECK(module.processor->setParameter("threshold", -30));
            module.processor->process({&in, 1}, {&out, 1}, 4097);
            module.processor->reset();
        }
        CHECK(allocationCount == 0);
        CHECK(deallocationCount == 0);
    }
}

BESSEL_TEST(input_endpoint_gate_switched_off_after_closing_is_exact_again, "effects") {
    const double rate = 48000;
    const auto quiet = sine(1000, rate, 48000, .001f);
    for (std::uint32_t channels : {1u, 2u}) {
        Engine engine;
        engine.prepare({rate, 128, 8});
        CHECK(engine.loadRig(identity(channels), {}).empty());
        const std::vector<ParameterEvent> on{input("threshold", -40)};
        run(engine, {quiet, quiet}, channels, on); // Closes on the quiet signal.
        const std::vector<ParameterEvent> off{input("threshold", inputGateOffDb)};
        run(engine, {quiet, quiet}, channels, off); // One second to open again.
        const auto out = run(engine, {quiet, quiet}, channels);
        CHECK(out[0] == quiet);
        if (channels == 2) CHECK(out[1] == quiet);
    }
}

BESSEL_TEST(input_endpoint_stereo_gate_listens_to_both_channels, "effects") {
    // Loud on the right only: a stereo endpoint stays open on both sides.
    const double rate = 48000;
    const auto quiet = sine(1000, rate, 48000, .001f), loud = sine(1000, rate, 48000, .1f);
    Engine engine;
    engine.prepare({rate, 128, 8});
    CHECK(engine.loadRig(identity(2), {}).empty());
    const std::vector<ParameterEvent> events{input("threshold", -40)};
    const auto out = run(engine, {quiet, loud}, 2, events);
    for (std::size_t n = 43200; n < 48000; ++n) {
        CHECK_NEAR(out[0][n], quiet[n], 1e-6);
        CHECK_NEAR(out[1][n], loud[n], 1e-5);
    }
}

namespace {
double goertzel(const std::vector<float> &y, std::size_t from, std::size_t to, double hz, double rate = 48000) {
    double s1 = 0, s2 = 0;
    const double k = 2 * std::cos(2 * std::numbers::pi * hz / rate);
    for (std::size_t n = from; n < to; ++n) { const double s0 = y[n] + k * s1 - s2; s2 = s1; s1 = s0; }
    return s1 * s1 + s2 * s2 - k * s1 * s2;
}
}
// modulation.ring (31): a 440 Hz sine with a 100 Hz carrier at mix 100 % gives 340 and 540 Hz
// and no 440 Hz; with the dry signal back in, 440 Hz is there again. Output moves the level.
BESSEL_TEST(effects_ring_modulator_sidebands, "effects") {
    const auto tone = sine(440, 48000, 48000, .25f);
    Rendered wet("modulation.ring");
    auto y = wet.run({tone}, {set("freq", 100), set("mix", 100)})[0];
    const double p340 = goertzel(y, 4800, 48000, 340), p540 = goertzel(y, 4800, 48000, 540), p440 = goertzel(y, 4800, 48000, 440);
    CHECK(p340 > p440 * 1000 && p540 > p440 * 1000);
    CHECK(p340 / p540 > .8 && p340 / p540 < 1.25);
    Rendered half("modulation.ring");
    y = half.run({tone}, {set("freq", 100), set("mix", 50)})[0];
    CHECK(goertzel(y, 4800, 48000, 440) > goertzel(y, 4800, 48000, 340));
    Rendered quiet("modulation.ring"), loud("modulation.ring");
    const auto a = quiet.run({tone}, {set("mix", 0)})[0], b = loud.run({tone}, {set("mix", 0), set("level", -6)})[0];
    CHECK_NEAR(b[30000] / a[30000], std::pow(10.f, -6.f / 20), 1e-4);
}

// modulation.rotary (32): on one microphone (the left) the horn's level moves once a turn, so a
// high tone's level goes up and down at the horn's speed: about 0.8 Hz at Slow and 6 Hz at
// Fast once there. Brake slows the rotors to a stop and the sound carries on.
BESSEL_TEST(effects_rotary_speeds_and_brake, "effects") {
    const double rate = 48000;
    const auto cyclesPerSecond = [&](const std::vector<float> &y, std::size_t from, std::size_t to) {
        std::vector<double> envelope(y.size());
        double e = 0;
        const double k = 1 - std::exp(-2 * std::numbers::pi * 40 / rate);
        for (std::size_t n = 0; n < y.size(); ++n) { e += (std::abs(y[n]) - e) * k; envelope[n] = e; }
        double low = 1e9, high = -1e9;
        for (std::size_t n = from; n < to; ++n) { low = std::min(low, envelope[n]); high = std::max(high, envelope[n]); }
        if (high - low < high * .05) return 0.; // A steady level: no turning.
        // Count swings with hysteresis: up past 70 % of the range after being below 30 %.
        const double up = low + (high - low) * .7, down = low + (high - low) * .3;
        int rises = 0;
        bool below = false;
        for (std::size_t n = from; n < to; ++n) {
            if (envelope[n] < down) below = true;
            else if (below && envelope[n] > up) { ++rises; below = false; }
        }
        return rises / (static_cast<double>(to - from) / rate);
    };
    const auto tone = sine(4000, rate, static_cast<std::size_t>(rate * 8), .25f);
    Rendered slow("modulation.rotary", 2);
    auto y = slow.run({tone, tone}, {set("crossover", 300)})[0];
    CHECK_NEAR(cyclesPerSecond(y, static_cast<std::size_t>(rate * 2), y.size()), .8, .25);
    Rendered fast("modulation.rotary", 2);
    y = fast.run({tone, tone}, {set("speed", 1), set("accel", .5), set("crossover", 300)})[0];
    CHECK_NEAR(cyclesPerSecond(y, static_cast<std::size_t>(rate * 4), y.size()), 6, .6);
    Rendered brake("modulation.rotary", 2);
    y = brake.run({tone, tone}, {set("speed", 2), set("decel", .5), set("crossover", 300)})[0];
    CHECK(rms(y, static_cast<std::size_t>(rate * 6), static_cast<std::size_t>(rate)) > .05);
    CHECK(cyclesPerSecond(y, static_cast<std::size_t>(rate * 5), y.size()) < .7);
}

// filter.resonator (29): only the first voice, at A3: struck once, the wet signal rings at
// 220 Hz, 60 dB down after the decay time; a longer decay rings longer; E4 added gives a fifth
// above (329.6 Hz). In Hz mode the frequency decides.
BESSEL_TEST(effects_resonator_pitch_decay_voices, "effects") {
    const double rate = 48000;
    std::vector<float> click(static_cast<std::size_t>(rate * 2), 0.f);
    click[0] = 1;
    Rendered a3("filter.resonator");
    auto y = a3.run({click}, {set("mix", 100)})[0];
    CHECK(goertzel(y, 0, 24000, 220) > goertzel(y, 0, 24000, 330) * 100);
    // 60 dB down after the 1 s decay: compare the ringing level around 0.1 s and 1.1 s.
    CHECK_NEAR(db(rms(y, 48000 + 4800, 2400) / rms(y, 4800, 2400)), -60, 1.5);
    Rendered shortDecay("filter.resonator"), longDecay("filter.resonator");
    const auto s = shortDecay.run({click}, {set("mix", 100), set("decay", .2f)})[0];
    const auto l = longDecay.run({click}, {set("mix", 100), set("decay", 2)})[0];
    CHECK(rms(l, 24000, 4800) > rms(s, 24000, 4800) * 1000);
    Rendered fifth("filter.resonator");
    y = fifth.run({click}, {set("mix", 100), set("v2_level", -6)})[0];
    CHECK(goertzel(y, 0, 24000, 329.63) > goertzel(y, 0, 24000, 270) * 100);
    Rendered hz("filter.resonator");
    y = hz.run({click}, {set("mix", 100), set("tuning", 0), set("v1_freq", 300)})[0];
    CHECK(goertzel(y, 0, 24000, 300) > goertzel(y, 0, 24000, 220) * 100);
    // Mix 0: the input as it is.
    Rendered dry("filter.resonator");
    y = dry.run({click}, {set("mix", 0)})[0];
    CHECK(y[0] == 1 && energyAfter(y, 1) == 0);
}


// Spec 32 check (2): with acceleration 2 s and deceleration 5 s, going to Fast arrives well
// before going back to Slow does (here: 3 s after each switch, Fast is reached, Slow is not).
BESSEL_TEST(effects_rotary_acceleration_before_deceleration, "effects") {
    const double rate = 48000;
    const auto swings = [&](const std::vector<float> &y, std::size_t from, std::size_t to) {
        std::vector<double> envelope(y.size());
        double e = 0;
        const double k = 1 - std::exp(-2 * std::numbers::pi * 40 / rate);
        for (std::size_t n = 0; n < y.size(); ++n) { e += (std::abs(y[n]) - e) * k; envelope[n] = e; }
        double low = 1e9, high = -1e9;
        for (std::size_t n = from; n < to; ++n) { low = std::min(low, envelope[n]); high = std::max(high, envelope[n]); }
        if (high - low < high * .05) return 0.;
        const double up = low + (high - low) * .7, down = low + (high - low) * .3;
        int rises = 0;
        bool below = false;
        for (std::size_t n = from; n < to; ++n) {
            if (envelope[n] < down) below = true;
            else if (below && envelope[n] > up) { ++rises; below = false; }
        }
        return rises / (static_cast<double>(to - from) / rate);
    };
    const auto seconds = [&](double s) { return static_cast<std::size_t>(rate * s); };
    Rendered r("modulation.rotary", 2);
    const auto tone = sine(4000, rate, seconds(4), .25f);
    r.run({tone, tone}, {set("accel", 2), set("decel", 5), set("crossover", 300)}); // Slow.
    auto y = r.run({tone, tone}, {set("speed", 1)})[0];                              // To Fast.
    CHECK_NEAR(swings(y, seconds(3), seconds(4)), 6, 1.2);
    y = r.run({tone, tone}, {set("speed", 0)})[0]; // Back to Slow: 5 s needed, 3 s is not enough.
    CHECK(swings(y, seconds(3), seconds(4)) > 1.3); // Still well above Slow (0.8 Hz).
}

// A struck resonator rings audibly whatever its decay (spec 29 check 3): a 5 ms noise burst
// into voice 1 (A3, level 0 dB, wet only). Just after the strike, a 2 s decay starts within
// 20 dB of a 0.2 s one and both are well above -60 dBFS; half a second on, the long one is far
// louder (it rings much longer).
BESSEL_TEST(effects_resonator_rings_when_struck, "effects") {
    const auto burst = lowNoise(48000, 240, 48000, 20000);
    const auto ring = [&](float decay) {
        Rendered r("filter.resonator");
        return r.run({burst}, {set("decay", decay), set("v1_level", 0), set("mix", 100)})[0];
    };
    const auto shortRing = ring(.2f), longRing = ring(2);
    const double shortStart = 20 * std::log10(rms(shortRing, 300, 480)), longStart = 20 * std::log10(rms(longRing, 300, 480));
    CHECK(shortStart - longStart < 20);
    CHECK(shortStart > -60 && longStart > -60);
    CHECK(rms(longRing, 24000, 960) > rms(shortRing, 24000, 960) * 100);
}

// A ringing resonator's tail never grows when its pitch drops or its decay shortens: the
// scaling goes on the voice's input, so the energy already stored is not amplified. A quiet
// input (far below the wet soft limit, which would hide a burst) rings at A7 with an 8 s
// decay; then the input stops and the note drops to A1, or the decay shortens to 0.05 s.
BESSEL_TEST(effects_resonator_tail_does_not_burst, "effects") {
    const double rate = 48000;
    const auto peakOf = [](const std::vector<float> &x, std::size_t from, std::size_t to) {
        float p = 0;
        for (std::size_t n = from; n < to; ++n) p = std::max(p, std::abs(x[n]));
        return p;
    };
    const auto tail = [&](int note, std::vector<ParameterEvent> change) {
        Rendered r("filter.resonator", 1, rate);
        const auto ringing = r.run({sine(440 * std::exp2((note - 36) / 12.0), rate, 48000, .002f)},
                                   {set("v1_note", static_cast<float>(note)), set("v1_level", 0), set("decay", 8),
                                    set("mix", 100)})[0];
        const float before = peakOf(ringing, 38400, 48000);
        CHECK(before > 1e-4f && before < .2f); // Ringing, and well inside the soft limit.
        const auto after = r.run({std::vector<float>(48000, 0.f)}, std::move(change))[0];
        const float burst = peakOf(after, 0, after.size());
        if (!(burst < before * 1.5f)) std::fprintf(stderr, "resonator tail: %g after %g\n", burst, before);
        CHECK(burst < before * 1.5f);
    };
    tail(72, {set("v1_note", 0)});  // A7 -> A1 while ringing.
    tail(48, {set("decay", .05f)}); // A5, 8 s -> 0.05 s.
}

// A reverb type change fades the old space out and the new one in (40 ms each). With a 100 ms
// pre-delay the pre-delay line keeps the input across the change, so the new space is heard as
// it fades in instead of after a further 100 ms of silence. Input on the right only counts as
// heard, so the right side's tail fades rather than stopping at once.
BESSEL_TEST(effects_reverb_type_change_keeps_predelay_and_right_input, "effects") {
    const double rate = 48000;
    const auto wetRms = [&](const std::vector<float> &out, const std::vector<float> &in, std::size_t from, std::size_t n) {
        double sum = 0;
        for (std::size_t i = from; i < from + n; ++i) sum += (double(out[i]) - in[i]) * (double(out[i]) - in[i]);
        return std::sqrt(sum / static_cast<double>(n));
    };
    {
        Rendered r("reverb.room", 1, rate);
        const auto tone = sine(220, rate, 48000, .3f);
        const auto settle = r.run({tone}, {set("mix", 100), set("predelay", 100)})[0];
        const double before = wetRms(settle, tone, 38400, 9600);
        const auto next = sine(220, rate, 9600, .3f);
        const auto after = r.run({next}, {set("type", 1)})[0];
        // 50-100 ms after the change: fading in, and the pre-delayed input is already there.
        CHECK(wetRms(after, next, 2400, 2400) > before * .1);
    }
    {
        Rendered r("reverb.room", 2, rate);
        const auto tone = sine(220, rate, 48000, .3f), silent = std::vector<float>(48000, 0.f);
        const auto settle = r.run({silent, tone}, {set("mix", 100)})[1];
        const double before = wetRms(settle, tone, 38400, 9600);
        const auto next = sine(220, rate, 4800, .3f), quiet = std::vector<float>(4800, 0.f);
        const auto after = r.run({quiet, next}, {set("type", 2)})[1];
        // The first 5 ms of a 40 ms fade-out: most of the tail is still there.
        CHECK(wetRms(after, next, 0, 240) > before * .5);
    }
}

// The rotary's width moves a microphone, and with it the Doppler delay: a quick move would bend
// the pitch. A 1 kHz tone (all horn) at Slow: right after width 0 -> 100 % no period between
// zero crossings strays from 48 samples by more than 3 % (the old 64-frame move: 26 %).
BESSEL_TEST(effects_rotary_width_change_does_not_chirp, "effects") {
    const double rate = 48000;
    const auto farthest = [](const std::vector<float> &x, std::size_t from) {
        double last = -1, worst = 0;
        for (std::size_t n = from + 1; n < x.size(); ++n)
            if (x[n - 1] < 0 && x[n] >= 0) {
                const double at = double(n - 1) + x[n - 1] / (double(x[n - 1]) - x[n]);
                if (last >= 0) worst = std::max(worst, std::abs(at - last - 48));
                last = at;
            }
        return worst;
    };
    Rendered r("modulation.rotary", 2, rate);
    const auto tone = sine(1000, rate, 96000, .25f);
    const auto settle = r.run({tone, tone}, {set("width", 0), set("crossover", 300)});
    const auto next = sine(1000, rate, 24000, .25f);
    const auto after = r.run({next, next}, {set("width", 100)});
    for (std::size_t c = 0; c < 2; ++c) {
        // Joined to the end of the settled run, so a move in the first frames is seen too.
        std::vector<float> joined(settle[c].end() - 4800, settle[c].end());
        joined.insert(joined.end(), after[c].begin(), after[c].end());
        const double before = farthest(settle[c], 48000), changed = farthest(joined, 0);
        if (!(changed < std::max(before * 2, 48 * .03))) std::fprintf(stderr, "rotary ch %zu: farthest %g before %g\n", c, changed, before);
        CHECK(changed < std::max(before * 2, 48 * .03));
    }
}

// Brake stops the rotors in about the deceleration time even when Slow and Fast are the same
// speed (nothing to cover between them).
BESSEL_TEST(effects_rotary_brake_with_equal_speeds, "effects") {
    const double rate = 48000;
    const auto tone = sine(4000, rate, static_cast<std::size_t>(rate * 2), .25f);
    Rendered r("modulation.rotary", 2, rate);
    r.run({tone, tone}, {set("slow", 2), set("fast", 2), set("decel", .5f), set("crossover", 300)});
    const auto y = r.run({tone, tone}, {set("speed", 2)})[0];
    // Stopped after one second: the level is steady (no horn turning past the microphone).
    double low = 1e9, high = 0, e = 0;
    const double k = 1 - std::exp(-2 * std::numbers::pi * 40 / rate);
    for (std::size_t n = 0; n < y.size(); ++n) {
        e += (std::abs(y[n]) - e) * k;
        if (n >= static_cast<std::size_t>(rate)) { low = std::min(low, e); high = std::max(high, e); }
    }
    CHECK(high > .02);
    CHECK(high - low < high * .1);
    // Released back to Slow (= Fast), it turns again within about the acceleration time.
    Rendered again("modulation.rotary", 2, rate);
    again.run({tone, tone}, {set("slow", 2), set("fast", 2), set("accel", .5f), set("decel", .5f), set("crossover", 300),
                             set("speed", 2)});
    const auto z = again.run({tone, tone}, {set("speed", 0)})[0];
    // In the second second the horn is at 2 Hz: its level swings about twice (at the old
    // 0.1 Hz-per-acceleration-time rate it would still be below 0.5 Hz: no full swing).
    std::vector<double> envelope(z.size());
    e = 0;
    for (std::size_t n = 0; n < z.size(); ++n) { e += (std::abs(z[n]) - e) * k; envelope[n] = e; }
    low = 1e9; high = 0;
    for (std::size_t n = static_cast<std::size_t>(rate); n < z.size(); ++n) {
        low = std::min(low, envelope[n]); high = std::max(high, envelope[n]);
    }
    int rises = 0;
    bool below = false;
    for (std::size_t n = static_cast<std::size_t>(rate); n < z.size(); ++n) {
        if (envelope[n] < low + (high - low) * .3) below = true;
        else if (below && envelope[n] > low + (high - low) * .7) { ++rises; below = false; }
    }
    CHECK(rises >= 1);
}

// Going back to the playing reverb type during the fade-out cancels the change: the tail is
// kept (it fades back in) instead of the space starting empty.
BESSEL_TEST(effects_reverb_type_change_cancelled_keeps_tail, "effects") {
    const double rate = 48000;
    Rendered r("reverb.room", 1, rate);
    const auto burst = lowNoise(rate, 4800, 48000, 8000);
    r.run({burst}, {set("mix", 100), set("decay", 4), set("predelay", 0)});
    const std::vector<float> silent(240, 0.f); // 5 ms into the 40 ms fade-out.
    r.run({silent}, {set("type", 1)});
    const auto kept = r.run({std::vector<float>(48000, 0.f)}, {set("type", 0)})[0];
    Rendered fresh("reverb.room", 1, rate);
    fresh.run({burst}, {set("mix", 100), set("decay", 4), set("predelay", 0)});
    fresh.run({silent}, {set("type", 1)});
    const auto restarted = fresh.run({std::vector<float>(48000, 0.f)}, {set("type", 1)})[0];
    CHECK(rms(kept, 4800, 9600) > .001);
    CHECK(rms(kept, 4800, 9600) > rms(restarted, 4800, 9600) * 10);
}

// ---------------------------------------------------------------- NAM panel (23)
// The panel around a stand-in for a model: the identity, or a clipper at +-limit (so the
// tests run without NAM and can tell what happens before the model from what happens after).
namespace {
struct StandIn final : Processor {
    float limit;
    explicit StandIn(float l) : limit(l) {}
    void process(std::span<const ConstAudioPort> in, std::span<const AudioPort> out, std::uint32_t frames) noexcept override {
        for (std::size_t c = 0; c < out[0].channels.size(); ++c)
            for (std::uint32_t f = 0; f < frames; ++f)
                out[0].channels[c][f] = std::clamp(in[0].channels[c][f], -limit, limit);
    }
    void reset() noexcept override {}
};
struct Panel {
    ModuleDefinition module;
    std::size_t block{128};
    explicit Panel(float limit = 1e9f, std::uint32_t latency = 0, double rate = 48000) {
        ModuleDefinition inner;
        inner.descriptor.inputs = {{"in", 1, PortKind::audio}};
        inner.descriptor.outputs = {{"out", 1, PortKind::audio}};
        inner.descriptor.latencyFrames = latency;
        inner.processor = std::make_unique<StandIn>(limit);
        module = makeAmpPanel(1, {rate, 128, 1}, std::move(inner));
    }
    std::vector<float> run(const std::vector<float> &x, std::vector<std::pair<const char *, float>> set = {}) {
        for (auto [id, value] : set) CHECK(module.processor->setParameterSmooth(id, value, 64));
        std::vector<float> y(x.size());
        for (std::size_t at = 0; at < x.size(); at += block) {
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, x.size() - at));
            const float *in[1]{x.data() + at};
            float *out[1]{y.data() + at};
            const ConstAudioPort ip{std::span<const float *const>(in, 1)};
            const AudioPort op{std::span<float *const>(out, 1)};
            module.processor->process({&ip, 1}, {&op, 1}, n);
        }
        return y;
    }
    double gain(double hz, std::vector<std::pair<const char *, float>> set) {
        const auto x = sine(hz, 48000, 48000, .1f);
        const auto y = run(x, std::move(set));
        return db(rms(y, 24000, 24000) / rms(x, 24000, 24000));
    }
};
}

// At its defaults the panel leaves the model's output as it is, sample for sample; it keeps the
// model's latency and declares its parameters (not bypass, which the wrapper around it adds).
BESSEL_TEST(amp_panel_neutral_is_exact, "effects") {
    Panel p(.2f, 37);
    const auto x = sine(220, 48000, 4800, .5f);
    const auto y = p.run(x);
    for (std::size_t n = 0; n < x.size(); ++n) CHECK(y[n] == std::clamp(x[n], -.2f, .2f));
    CHECK(p.module.descriptor.latencyFrames == 37);
    std::vector<std::string> ids;
    for (const auto &d : p.module.descriptor.parameters) ids.push_back(d.id);
    CHECK((ids == std::vector<std::string>{"input", "gain", "tight", "bass", "mid", "treble", "presence", "level"}));
}

// Input trim and Gain add in dB before the model, Level after it; Tight cuts lows before the
// model: at 100 % a one-pole high-pass at 300 Hz (50 Hz -15.9 dB, 3 kHz unchanged), half that
// cut in between; the tone stages work after the model.
BESSEL_TEST(amp_panel_stages_and_order, "effects") {
    CHECK_NEAR(Panel().gain(1000, {{"input", 6}, {"gain", 6}}), 12, .01);
    CHECK_NEAR(Panel().gain(1000, {{"level", -6}}), -6, .01);
    const double hp50 = 20 * std::log10(50 / std::hypot(50.0, ampTightHz));
    CHECK_NEAR(Panel().gain(50, {{"tight", 100}}), hp50, .3);
    CHECK(std::abs(Panel().gain(3000, {{"tight", 100}})) < .1);
    const double half = Panel().gain(50, {{"tight", 50}});
    CHECK(half < -2 && half > hp50 + 3);
    CHECK_NEAR(Panel().gain(40, {{"bass", 12}}), 12, 1.5);
    CHECK(std::abs(Panel().gain(5000, {{"bass", 12}})) < .2);
    CHECK_NEAR(Panel().gain(ampMidHz, {{"mid", -12}}), -12, .1);
    CHECK_NEAR(Panel().gain(16000, {{"treble", 12}}), 12, 1);
    CHECK(std::abs(Panel().gain(100, {{"treble", 12}})) < .2);
    CHECK(Panel().gain(16000, {{"presence", 6}}) > 5);
    CHECK(std::abs(Panel().gain(500, {{"presence", 6}})) < .3);
    // Order: a 50 Hz tone at 0.5 into a clipper at 0.1. With Tight before the model the tone
    // arrives at about 0.08 and is not clipped (no 150 Hz harmonic); Bass after the model lifts
    // the clipped output above the clipper's limit.
    const auto tone = sine(50, 48000, 48000, .5f);
    const auto tight = Panel(.1f).run(tone, {{"tight", 100}});
    CHECK(goertzel(tight, 24000, 48000, 150) < goertzel(tight, 24000, 48000, 50) * 1e-6);
    const auto bass = Panel(.1f).run(tone, {{"bass", 12}});
    float peak = 0;
    for (std::size_t n = 24000; n < bass.size(); ++n) peak = std::max(peak, std::abs(bass[n]));
    CHECK(peak > .2f);
}

// Leaving the neutral values glides: no step much larger than the tone's own (8 x), no burst.
BESSEL_TEST(amp_panel_changes_do_not_click, "effects") {
    for (auto [id, value] : std::vector<std::pair<const char *, float>>{
             {"input", 24}, {"gain", -24}, {"tight", 100}, {"bass", 12}, {"mid", -12}, {"treble", 12},
             {"presence", 6}, {"level", -60}, {"level", 12}}) {
        Panel p;
        const auto x = sine(220, 48000, 9600, .05f);
        const auto before = p.run(x);
        const auto after = p.run(x, {{id, value}});
        float baseline = 0, step = 0, peak = 0;
        for (std::size_t n = 1; n < x.size(); ++n) {
            baseline = std::max(baseline, std::abs(before[n] - before[n - 1]));
            step = std::max(step, std::abs(after[n] - after[n - 1]));
        }
        for (std::size_t n = 0; n < 4800; ++n) peak = std::max(peak, std::abs(after[n]));
        float settled = 0;
        for (std::size_t n = 4800; n < x.size(); ++n) settled = std::max(settled, std::abs(after[n]));
        if (!(step < baseline * 8 * std::max(1.f, settled / .05f))) {
            std::fprintf(stderr, "panel %s: step %g baseline %g\n", id, step, baseline);
        }
        CHECK(step < baseline * 8 * std::max(1.f, settled / .05f));
        CHECK(peak < std::max(.1f, settled * 1.5f));
    }
}

// The panel's audio path, parameter changes and reset do not allocate, with blocks larger than
// the prepared size and in-place buffers.
BESSEL_TEST(amp_panel_does_not_allocate, "effects") {
    Panel p;
    std::vector<float> x(4097, .1f), y(4097);
    const float *in[1]{x.data()};
    float *out[1]{y.data()};
    const ConstAudioPort ip{std::span<const float *const>(in, 1)};
    const AudioPort op{std::span<float *const>(out, 1)};
    std::size_t allocations, deallocations;
    {
        AllocationProbe probe;
        p.module.processor->process({&ip, 1}, {&op, 1}, 4097);
        for (const auto &d : p.module.descriptor.parameters) {
            CHECK(p.module.processor->setParameterSmooth(d.id, d.maximum, 64));
            CHECK(p.module.processor->setParameter(d.id, d.minimum));
            CHECK(!p.module.processor->setParameter(d.id, d.maximum + 1));
            CHECK(p.module.processor->setParameterSmooth(d.id, d.maximum, 64));
        }
        p.module.processor->process({&ip, 1}, {&op, 1}, 4097);
        p.module.processor->reset();
        float *alias[1]{x.data()};
        const AudioPort ap{std::span<float *const>(alias, 1)};
        p.module.processor->process({&ip, 1}, {&ap, 1}, 4097);
        allocations = allocationCount;
        deallocations = deallocationCount;
    }
    CHECK(allocations == 0 && deallocations == 0);
    for (const float v : x) CHECK(std::isfinite(v));
}

// Back to neutral glides too, at small host blocks (16 frames): a band returning to 0 dB keeps
// running rather than cutting off its filter's ringing. A value set at once (no smoothing) is
// the new response at once, also on a band already on. No stage misbehaves at 8 kHz.
BESSEL_TEST(amp_panel_returns_to_neutral_and_sets_at_once, "effects") {
    for (auto [id, hz] : std::vector<std::pair<const char *, double>>{{"bass", 60}, {"mid", 750}, {"treble", 4000}, {"presence", 6000}}) {
        for (const float from : {12.f, -12.f}) {
            Panel p;
            p.block = 16;
            const auto x = sine(hz, 48000, 9600, .5f);
            p.run(x, {{id, std::string_view{id} == "presence" ? from / 2 : from}});
            const auto settled = p.run(x);
            const auto back = p.run(x, {{id, 0}});
            float baseline = 0, step = 0;
            for (std::size_t n = 1; n < x.size(); ++n) {
                baseline = std::max({baseline, std::abs(settled[n] - settled[n - 1]), std::abs(x[n] - x[n - 1])});
                step = std::max(step, std::abs(back[n] - back[n - 1]));
            }
            if (!(step < baseline * 1.5f)) std::fprintf(stderr, "panel %s back from %g: step %g baseline %g\n", id, from, step, baseline);
            CHECK(step < baseline * 1.5f);
        }
    }
    Panel p;
    p.gain(40, {{"bass", 6}});
    CHECK(p.module.processor->setParameter("bass", 12));
    const auto x = sine(40, 48000, 48000, .1f);
    const auto y = p.run(x);
    CHECK_NEAR(db(rms(y, 24000, 24000) / rms(x, 24000, 24000)), Panel().gain(40, {{"bass", 12}}), .05);
    Panel low(1e9f, 0, 8000);
    const auto quiet = sine(500, 8000, 8000, .1f);
    for (const float v : low.run(quiet, {{"presence", 6}, {"treble", 12}, {"tight", 100}})) CHECK(std::isfinite(v));
}

// ---------------------------------------------------------------- head.* (02 Amp)
namespace {
constexpr std::array<const char *, 3> headTypes{"head.clean", "head.edge", "head.high_gain"};
float defaultOf(const char *type, std::string_view id) {
    for (const auto &d : effectParameters(type)) if (d.id == id) return d.defaultValue;
    return -1000;
}
// Harmonics 2-5 against the fundamental of a 220 Hz tone, over the last half second.
double distortion(const std::vector<float> &y) {
    double harmonics = 0;
    for (int k = 2; k <= 5; ++k) harmonics += goertzel(y, 24000, 48000, 220.0 * k);
    return harmonics / goertzel(y, 24000, 48000, 220);
}
std::vector<float> headRun(const char *type, std::vector<float> x, std::vector<ParameterEvent> events) {
    Rendered r(type);
    return r.run({std::move(x)}, std::move(events))[0];
}
}
// Spec 02 footnote 1: the styles' starting values; the rest of the panel is the spec's table.
BESSEL_TEST(head_styles_start_from_the_spec_defaults, "effects") {
    const std::array<float, 3> gain{2, 4, 6}, master{5, 5, 3}, sag{30, 45, 20}, speaker{1, 1, 2};
    for (std::size_t s = 0; s < 3; ++s) {
        CHECK(defaultOf(headTypes[s], "gain") == gain[s] && defaultOf(headTypes[s], "master") == master[s]);
        CHECK(defaultOf(headTypes[s], "sag") == sag[s] && defaultOf(headTypes[s], "speaker") == speaker[s]);
        for (const char *id : {"bass", "mid", "treble", "presence"}) CHECK(defaultOf(headTypes[s], id) == 5);
        CHECK(defaultOf(headTypes[s], "depth") == 3 && defaultOf(headTypes[s], "feedback") == 50);
        CHECK(defaultOf(headTypes[s], "bias") == 0 && defaultOf(headTypes[s], "bright") == 0);
        CHECK(defaultOf(headTypes[s], "power") == 1 && defaultOf(headTypes[s], "level") == 0);
        CHECK(defaultOf(headTypes[s], "input") == 0);
        CHECK(effectParameterChoices(headTypes[s], "speaker").size() == 3);
    }
}
// Gain drives the preamp harder (more harmonics) in every style; at the same Gain the high-gain
// style distorts more than the clean one; Level moves the output exactly in dB.
BESSEL_TEST(head_gain_distorts_and_level_is_exact, "effects") {
    const auto tone = sine(220, 48000, 48000, .1f);
    for (const char *type : headTypes) {
        const double low = distortion(headRun(type, tone, {set("gain", 0), set("master", 0)}));
        const double high = distortion(headRun(type, tone, {set("gain", 10), set("master", 0)}));
        CHECK(high > low * 4);
        const auto a = headRun(type, tone, {});
        const auto b = headRun(type, tone, {set("level", -6.0206f)});
        for (std::size_t n = 0; n < a.size(); n += 97) CHECK_NEAR(b[n], a[n] * .5f, 1e-5);
    }
    CHECK(distortion(headRun("head.high_gain", tone, {set("gain", 5)})) >
          distortion(headRun("head.clean", tone, {set("gain", 5)})) * 4);
}
// The tone stack: on a quiet signal (nearly linear), Bass at 10 against 0 lifts 80 Hz, Treble
// lifts 6 kHz, Mid lifts 700 Hz, each by well over 10 dB; Bright at low Gain lifts 6 kHz more
// than at high Gain.
BESSEL_TEST(head_tone_stack_and_bright_directions, "effects") {
    const auto at = [](std::vector<ParameterEvent> events, double hz) {
        const auto x = sine(hz, 48000, 48000, .002f);
        auto all = std::vector<ParameterEvent>{set("gain", 0), set("power", 0)};
        for (auto &e : events) all.push_back(e);
        const auto y = headRun("head.clean", x, std::move(all));
        return db(rms(y, 24000, 24000));
    };
    CHECK(at({set("bass", 10)}, 80) - at({set("bass", 0)}, 80) > 10);
    CHECK(at({set("treble", 10)}, 6000) - at({set("treble", 0)}, 6000) > 10);
    CHECK(at({set("mid", 10)}, 700) - at({set("mid", 0)}, 700) > 10);
    CHECK(std::abs(at({set("treble", 10)}, 80) - at({set("treble", 0)}, 80)) < 1.5);
    const auto bright = [&](float gain) {
        return at({set("gain", gain), set("bright", 1)}, 6000) - at({set("gain", gain)}, 6000);
    };
    CHECK(bright(0) > 4);
    CHECK(bright(0) > bright(10) + 2);
}
// With the power stage off its controls do nothing (sample for sample); on, Master drives it.
BESSEL_TEST(head_power_off_makes_power_controls_inert, "effects") {
    const auto tone = sine(220, 48000, 24000, .2f);
    for (const char *type : headTypes) {
        const auto a = headRun(type, tone, {set("power", 0)});
        const auto b = headRun(type, tone, {set("power", 0), set("master", 10), set("presence", 0), set("depth", 10),
                                            set("feedback", 0), set("bias", 80), set("sag", 100), set("speaker", 0)});
        CHECK(a == b);
        const double quiet = distortion(headRun(type, sine(220, 48000, 48000, .1f), {set("gain", 0), set("master", 0)}));
        const double loud = distortion(headRun(type, sine(220, 48000, 48000, .1f), {set("gain", 0), set("master", 10)}));
        CHECK(loud > quiet * 2);
    }
}
// Sag: a loud chord-like tone at full Master: with Sag the level after the attack falls further
// below the first moments than without; Bias adds even harmonics.
BESSEL_TEST(head_sag_compresses_after_the_attack_and_bias_adds_even_harmonics, "effects") {
    const auto tone = sine(110, 48000, 48000, .5f);
    const auto settleRatio = [&](float sag) {
        const auto y = headRun("head.clean", tone, {set("master", 10), set("sag", sag), set("gain", 6)});
        return rms(y, 14400, 4800) / rms(y, 240, 480);
    };
    CHECK(settleRatio(100) < settleRatio(0) * .85);
    const auto second = [&](float bias) {
        const auto y = headRun("head.clean", sine(220, 48000, 48000, .2f), {set("master", 8), set("bias", bias)});
        return goertzel(y, 24000, 48000, 440) / goertzel(y, 24000, 48000, 220);
    };
    CHECK(second(80) > second(0) * 4);
}
// Every control glides (and the power switch crossfades): no step much larger than the
// output's own (8 x), no burst above 1.5 x its settled peak.
BESSEL_TEST(head_changes_do_not_click, "effects") {
    const auto largestStep = [](const std::vector<float> &x, std::size_t from, std::size_t to) {
        float worst = 0;
        for (std::size_t n = from + 1; n < to; ++n) worst = std::max(worst, std::abs(x[n] - x[n - 1]));
        return worst;
    };
    // As the editor, Scenes and automation send them: with each parameter's own smoothing (64
    // frames for the knobs, none for the switches).
    const auto set = [](std::string_view id, float value) {
        std::uint32_t frames = 0;
        for (const auto &d : effectParameters("head.clean")) if (d.id == id) frames = d.smoothingFrames;
        return ParameterEvent{"fx", id, value, 0, frames};
    };
    const std::vector<ParameterEvent> changes{set("input", 24), set("gain", 10), set("gain", 0), set("bass", 10),
                                              set("mid", 0), set("treble", 10), set("bright", 1), set("power", 0),
                                              set("master", 10), set("presence", 10), set("depth", 0), set("feedback", 0),
                                              set("bias", 100), set("sag", 100), set("speaker", 0), set("speaker", 2),
                                              set("level", -60), set("level", 12)};
    // The original heads (the catalogue heads' cores: topology_heads_change_without_clicks).
    std::vector<std::string> types(headTypes.begin(), headTypes.end());
    for (const auto &type : types)
        for (const auto &change : changes) {
            Rendered r(type);
            const auto before = r.run({sine(220, 48000, 24000, .1f)})[0];
            const auto after = r.run({sine(220, 48000, 24000, .1f)}, {change})[0];
            // Reference: the larger of the output's settled steps before and after the change.
            const float baseline = std::max(largestStep(before, 12000, before.size()), largestStep(after, 12000, after.size()));
            float settled = 0, peak = 0;
            for (std::size_t n = 0; n < before.size(); ++n) settled = std::max({settled, std::abs(before[n]), n >= 12000 ? std::abs(after[n]) : 0.f});
            for (std::size_t n = 0; n < 12000; ++n) peak = std::max(peak, std::abs(after[n]));
            const bool ok = largestStep(after, 0, 12000) < baseline * 8 + 1e-4f && peak < settled * 1.5f + 1e-4f;
            if (!ok) std::fprintf(stderr, "%s %s: step %g baseline %g peak %g settled %g\n", type.c_str(), std::string(change.parameterId).c_str(),
                                  largestStep(after, 0, 12000), baseline, peak, settled);
            CHECK(ok);
        }
}

// The catalogue models: the selected IDs (never reused), titles numbered 01-57 without gaps,
// distinct names and voicings, defaults that are the model's own, listed after the three
// original heads as Amp types; the models named for the selection are in it.
BESSEL_TEST(head_models_catalogue_is_complete_and_distinct, "effects") {
    const auto models = headModels();
    CHECK(models.size() == 57 && catalogueSelection().at("head").size() == 57);
    std::set<std::string> names;
    std::set<std::tuple<int, int, float, float, float, float, float, float, float, float, float, float, float, int>> voicings;
    for (std::size_t i = 0; i < models.size(); ++i) {
        const auto &m = models[i];
        const auto selected = selectedId("head", i);
        const char *id = selected.c_str();
        checkSelected("head", i, m.typeId, m.title, names);
        CHECK(findHeadModel(id) == &m);
        CHECK(voicings.insert({m.voice, m.tone, m.gainOffsetDb, m.lowDb, m.brightDb, m.midHz, m.midDb, m.interstageHz, m.topHz,
                               m.bias, m.gain, m.master, m.sag, m.speaker}).second);
        CHECK(m.style < headModelStyles.size() && m.voice < headStyles.size() && m.tone <= 2 && m.speaker >= 0 && m.speaker <= 2);
        CHECK(m.gain >= 0 && m.gain <= 10 && m.master >= 0 && m.master <= 10 && m.sag >= 0 && m.sag <= 100);
        CHECK(m.midHz > 100 && m.midHz < 4000 && m.interstageHz > 20 && m.interstageHz < 400 && m.topHz > 3000);
        // Schema 10: the model's own drive and master controls start where the model said; its
        // speaker load too (the sag is now the core's: ex_sag).
        const auto driveId = std::string(topologyHeadParameterFrom9(id, "gain"));
        const auto masterId = std::string(topologyHeadParameterFrom9(id, "master"));
        CHECK(!driveId.empty() && defaultOf(id, driveId) == m.gain);
        CHECK(masterId.empty() || defaultOf(id, masterId) == m.master);
        CHECK(defaultOf(id, "ex_speaker") == static_cast<float>(m.speaker));
        CHECK(effectTypes()[3 + i].typeId == m.typeId && effectTypes()[3 + i].title == m.title);
        CHECK(effectTypes()[3 + i].category == "Amp");
    }
    // The original heads are numbered after the catalogue (58-60), and keep every fixed stage
    // neutral (their sound predates the table).
    for (std::size_t i = 0; i < legacyHeadModels().size(); ++i) {
        CHECK(headModelNumber(legacyHeadModels()[i]) == 58 + static_cast<int>(i));
        CHECK(names.insert(std::string(headModelName(legacyHeadModels()[i]))).second);
    }
    for (const auto *kept : {"head.m335", "head.m313", "head.m133", "head.m227", "head.m020", "head.m234", "head.m262",
                             "head.m156", "head.m162"})
        CHECK(findHeadModel(kept) != nullptr);
    CHECK(headModelName(legacyHeadModels()[0]) == "Clean Head");
    for (const auto &legacy : legacyHeadModels())
        CHECK(legacy.style == headModelStyles.size() - 1 && legacy.tone == 0 && legacy.gainOffsetDb == 0 && legacy.lowDb == 0 && legacy.brightDb == 0 &&
              legacy.midDb == 0 && legacy.interstageHz == 150 && legacy.topHz == 6500 && legacy.bias == 0);
    CHECK(effectTypes()[0].typeId == "head.clean" && findHeadModel("head.m336") == nullptr && findHeadModel("drive.fuzz") == nullptr);
    CHECK(findHeadModel("head.m002") == nullptr && retiredModelReplacement("head.m002") == "head.m001"); // Dropped: retired_models.hpp says what it opens as.
}
// Within each module no two models are voiced alike (heads, drives and the preset families are
// checked in their own tests): reverb, delay, chorus, flanger and phaser, every voicing field.
BESSEL_TEST(effect_model_voicings_are_distinct, "effects") {
    const auto distinct = [](const auto &models, auto fields) {
        std::set<std::vector<double>> seen;
        for (const auto &m : models) {
            if (!seen.insert(fields(m)).second) std::printf("  voiced like another: %s\n", std::string(m.title).c_str());
        }
        CHECK(seen.size() == models.size());
    };
    distinct(reverbModels(), [](const ReverbModel &m) {
        return std::vector<double>{double(m.base), m.lineScale, m.earlyScale, m.diffusion, m.dampingScale, m.decay, m.predelay,
                                   m.damping, m.early, m.lowCut, m.mix, m.highCutHz, m.echoMs, m.echoDb};
    });
    distinct(delayModels(), [](const DelayModel &m) {
        return std::vector<double>{m.time, m.feedback, m.highCut, m.mix, m.rightRatio, double(m.pingPong), m.tap2Ratio, m.tap2Gain,
                                   m.lowCutHz, m.drive, m.bits, m.modRateHz, m.modDepthMs, m.diffusion, m.sweepRateHz, m.tremRateHz,
                                   m.tremDepth, m.tremPhase, m.duck};
    });
    const auto modulation = [](const ModulationModel &m) {
        return std::vector<double>{double(m.kind), double(m.waveform), m.voices, m.rate, m.depth, m.phase, m.mix, m.delayMs,
                                   m.feedback, m.toneHz, m.lowKeepHz, m.drive, double(m.thruZero)};
    };
    distinct(chorusModels(), modulation);
    distinct(flangerModels(), modulation);
    distinct(phaserModels(), [](const PhaserModel &m) {
        return std::vector<double>{double(m.waveform), m.stages, m.rate, m.centre, m.depth, m.feedback, m.mix, m.spread,
                                   m.toneHz, double(m.staggered)};
    });
}

// ---------------------------------------------------------------- Track Split / Merge (12-01)
namespace {
// in -> Split "sp" -> its A and / or B (as asked) -> Merge "mg" (or straight to OUT) -> out, stereo.
struct Junctions {
    Engine engine;
    Junctions(bool a, bool b, bool merge, double rate = 48000) {
        RigDocument g{"junctions", {node("i", "input", 2), node("sp", "split", 2), node("o", "output", 2)}, {}};
        g.connections.push_back(wire("i", "sp"));
        if (merge) {
            g.nodes.push_back(node("mg", "merge", 2));
            if (a) g.connections.push_back(wire("sp", "mg", "a", "a"));
            if (b) g.connections.push_back(wire("sp", "mg", "b", "b"));
            g.connections.push_back(wire("mg", "o"));
        } else {
            g.connections.push_back(wire("sp", "o", a ? "a" : "b", "in"));
        }
        engine.prepare({rate, 128, 8});
        CHECK(engine.loadRig(g, {}).empty());
    }
    std::vector<std::vector<float>> run(const std::vector<float> &left, const std::vector<float> &right,
                                        std::vector<ParameterEvent> events = {}) {
        return bessel::test::run(engine, {left, right}, 2, events);
    }
};
ParameterEvent at(std::string_view node, std::string_view id, float value, std::uint32_t frames = 0) {
    return {node, id, value, 0, frames};
}
double rmsOf(const std::vector<float> &x, std::size_t from) {
    double sum = 0;
    for (std::size_t n = from; n < x.size(); ++n) sum += double(x[n]) * x[n];
    return std::sqrt(sum / static_cast<double>(x.size() - from));
}
} // namespace

// The defaults pass the input to both paths unchanged and sum them as before: A + B = 2 x the
// input, sample for sample, as the junctions always did.
BESSEL_TEST(track_split_and_merge_defaults_are_unchanged, "effects") {
    Junctions both(true, true, true);
    const auto left = sine(220, 48000, 4096, .3f), right = sine(330, 48000, 4096, -.2f);
    const auto out = both.run(left, right);
    for (std::size_t n = 0; n < left.size(); ++n) {
        CHECK(out[0][n] == left[n] + left[n]);
        CHECK(out[1][n] == right[n] + right[n]);
    }
    for (const bool a : {true, false}) {
        Junctions one(a, !a, false);
        const auto path = one.run(left, right);
        for (std::size_t n = 0; n < left.size(); ++n) CHECK(path[0][n] == left[n] && path[1][n] == right[n]);
    }
}

// Balance turns one path down (B at -100 %, A at +100 %); A/B shares the input out (half each at
// 0 %, all to B at +100 %). Set before the first block, the gains hold at once.
BESSEL_TEST(track_split_balance_and_ab_share_as_designed, "effects") {
    const auto x = sine(440, 48000, 2048, .25f);
    const auto gainOf = [&](bool a, std::vector<ParameterEvent> events) {
        Junctions path(a, !a, false);
        const auto out = path.run(x, x, std::move(events));
        return rmsOf(out[0], 1024) / rmsOf(x, 1024);
    };
    CHECK_NEAR(gainOf(true, {at("sp", "balance", 50)}), .5, 1e-4);
    CHECK_NEAR(gainOf(false, {at("sp", "balance", 50)}), 1, 1e-4);
    CHECK_NEAR(gainOf(false, {at("sp", "balance", -75)}), .25, 1e-4);
    CHECK_NEAR(gainOf(true, {at("sp", "mode", 1)}), .5, 1e-4);
    CHECK_NEAR(gainOf(false, {at("sp", "mode", 1)}), .5, 1e-4);
    CHECK_NEAR(gainOf(true, {at("sp", "mode", 1), at("sp", "balance", 100)}), 0, 1e-6);
    CHECK_NEAR(gainOf(false, {at("sp", "mode", 1), at("sp", "balance", 100)}), 1, 1e-4);
    CHECK_NEAR(gainOf(false, {at("sp", "mode", 1), at("sp", "balance", -50)}), .25, 1e-4);
}

// Crossover: A the lows, B the highs, both 6 dB down at the corner (fourth-order Linkwitz-Riley),
// far from it one passes and the other is well down; summed again (a Merge) the level is flat at
// every frequency (the pair's sum is an all-pass).
BESSEL_TEST(track_split_crossover_sums_flat, "effects") {
    const double rate = 48000;
    const auto level = [&](bool a, bool b, double hz) {
        Junctions r(a, b, a && b);
        const auto x = sine(hz, rate, 24000, .25f);
        std::vector<ParameterEvent> events{at("sp", "mode", 2), at("sp", "crossover", 500)};
        const auto out = (a && b) ? r.run(x, x, events) : Junctions(a, b, false).run(x, x, events);
        return 20 * std::log10(rmsOf(out[0], 12000) / rmsOf(x, 12000));
    };
    for (const double hz : {60.0, 200.0, 500.0, 1200.0, 5000.0}) {
        const double sum = level(true, true, hz);
        if (!(std::abs(sum) < .1)) std::printf("  crossover sum at %.0f Hz: %.3f dB\n", hz, sum);
        CHECK(std::abs(sum) < .1);
    }
    CHECK(std::abs(level(true, false, 500) + 6.02) < .2 && std::abs(level(false, true, 500) + 6.02) < .2);
    CHECK(level(true, false, 60) > -.1 && level(false, true, 60) < -30);
    CHECK(level(false, true, 5000) > -.1 && level(true, false, 5000) < -30);
}

// Crossover on a silent input: the filters settle to exactly zero (no subnormal numbers, which
// cost CPU), as the other filters do.
BESSEL_TEST(track_split_crossover_settles_to_zero_on_silence, "effects") {
    for (const bool a : {true, false}) {
        Junctions r(a, !a, false);
        std::vector<float> x(96000, 0.f);
        for (std::size_t n = 0; n < 100; ++n) x[n] = .5f;
        const auto out = r.run(x, x, {at("sp", "mode", 2), at("sp", "crossover", 500)});
        for (std::size_t n = 48000; n < out[0].size(); ++n) CHECK(out[0][n] == 0.f && out[1][n] == 0.f);
    }
}

// Merge: a path's pan turns one side of it down on a stereo node; B's polarity flipped cancels
// two equal paths (after its 20 ms ramp); levels scale each path.
BESSEL_TEST(track_merge_pan_level_and_polarity, "effects") {
    const auto x = sine(220, 48000, 9600, .25f);
    Junctions panned(true, true, true);
    auto out = panned.run(x, x, {at("mg", "pan_a", 100)}); // A's left off: left B alone, right both.
    CHECK_NEAR(rmsOf(out[0], 4800) / rmsOf(x, 4800), 1, 1e-4);
    CHECK_NEAR(rmsOf(out[1], 4800) / rmsOf(x, 4800), 2, 1e-4);
    out = panned.run(x, x, {at("mg", "pan_a", 0), at("mg", "pan_b", -50)}); // B's right at half.
    CHECK_NEAR(rmsOf(out[1], 4800) / rmsOf(x, 4800), 1.5, 1e-3);
    Junctions inverted(true, true, true);
    inverted.run(x, x); // It has sounded: the flip ramps.
    out = inverted.run(x, x, {at("mg", "invert_b", 1)});
    float late = 0;
    for (std::size_t n = 1200; n < out[0].size(); ++n) late = std::max(late, std::abs(out[0][n]));
    CHECK(late < 1e-6f); // Cancelled once the 20 ms (960 frames) ramp is over.
    Junctions levels(true, true, true);
    out = levels.run(x, x, {at("mg", "level_a", .5f), at("mg", "level_b", 0)});
    CHECK_NEAR(rmsOf(out[0], 4800) / rmsOf(x, 4800), .5, 1e-4);
}

// Every new control changes the sound without a click while it plays: mode switches fade, the
// balance and pans glide, the crossover corner moves smoothly, the polarity ramps through zero.
BESSEL_TEST(track_split_and_merge_changes_do_not_click, "effects") {
    const double rate = 48000;
    const auto largestStep = [](const std::vector<float> &v, std::size_t from) {
        float worst = 0;
        for (std::size_t n = from + 1; n < v.size(); ++n) worst = std::max(worst, std::abs(v[n] - v[n - 1]));
        return worst;
    };
    const auto check = [&](const char *what, bool a, bool b, std::vector<ParameterEvent> before,
                           std::vector<ParameterEvent> change) {
        Junctions r(a, b, a && b, rate);
        const auto x = sine(150, rate, 24000, .4f);
        const auto settled = a && b ? r.run(x, x, std::move(before)) : r.run(x, x, std::move(before));
        const float baseline = largestStep(settled[0], 12000);
        const auto after = r.run(sine(150, rate, 9600, .4f), x.size() ? std::vector<float>(9600, 0) : x, std::move(change));
        const float step = largestStep(after[0], 0);
        if (!(step < baseline * 4 + 1e-4f)) std::fprintf(stderr, "%s: step %g baseline %g\n", what, step, baseline);
        CHECK(step < baseline * 4 + 1e-4f);
    };
    check("mode to crossover", true, true, {}, {at("sp", "mode", 2)});
    check("crossover to balance", true, false, {at("sp", "mode", 2)}, {at("sp", "mode", 0)});
    check("mode to A/B", true, false, {}, {at("sp", "mode", 1)});
    check("balance", true, false, {}, {at("sp", "balance", 100, 64)});
    check("crossover corner", true, false, {at("sp", "mode", 2), at("sp", "crossover", 2000)}, {at("sp", "crossover", 90, 64)});
    check("invert B", true, true, {}, {at("mg", "invert_b", 1)});
    check("pan A", true, true, {}, {at("mg", "pan_a", -100, 64)});
    check("level B", true, true, {}, {at("mg", "level_b", 0, 64)});
}

// A preset or host project saved before the 12-01 selection may name a dropped model: it opens
// with the kept model listed for it, every stored value as it was. Every dropped model has a
// replacement that exists and takes the same parameters (IDs, ranges, choices: else a stored value
// or binding would name a parameter the replacement lacks and the state would not open), in its
// own module (a chorus-catalogue flanger voicing: a flanger, the same structure); no kept model or
// original type is listed.
BESSEL_TEST(retired_models_open_as_their_kept_replacement, "effects") {
    std::set<std::string> kept;
    for (const auto &t : effectTypes()) kept.emplace(t.typeId);
    std::size_t retired = 0;
    for (const auto set : {retiredHeadModels(), retiredDriveModels(), retiredEffectModels()})
        for (const auto &r : set) {
            ++retired;
            CHECK(!kept.count(std::string(r.typeId)) && kept.count(std::string(r.replacement)));
            const auto module = [](std::string_view id) { return id.substr(0, id.rfind(".m")); };
            CHECK(module(r.typeId) == module(r.replacement) ||
                  (module(r.typeId) == "modulation.chorus" && module(r.replacement) == "modulation.flanger"));
            // The replacement's parameters are the ones the dropped model had: a kept model of its
            // kind (choruses, flangers), else every kept model of the module (one set each).
            const auto same = [](std::string_view a, std::string_view b) {
                const auto x = effectParameters(a), y = effectParameters(b);
                if (x.empty() || x.size() != y.size()) return false;
                for (std::size_t k = 0; k < x.size(); ++k)
                    if (x[k].id != y[k].id || x[k].minimum != y[k].minimum || x[k].maximum != y[k].maximum ||
                        effectParameterChoices(a, x[k].id).size() != effectParameterChoices(b, y[k].id).size()) return false;
                return true;
            };
            if (module(r.typeId) == "head") CHECK(isTopologyHead(r.replacement)); // Schema 10: each its own controls.
            else if (module(r.typeId) == "drive") CHECK(isTopologyDrive(r.replacement));
            // 3C: a compressor, tremolo, phaser or reverb with its own panel (converted in the step).
            else if (isTopologyEffect(r.replacement) || hasOwnPanelSince3C(r.replacement)) CHECK(!effectParameters(r.replacement).empty());
            else if (!r.controls.empty()) CHECK(same(r.controls, r.replacement));
            else if (module(r.typeId) == "delay") { // 3C: some delays have extra controls; every shared one is there.
                for (const auto &d : effectParameters("delay.m001")) {
                    bool found = false;
                    for (const auto &e : effectParameters(r.replacement)) found = found || (e.id == d.id && e.minimum == d.minimum && e.maximum == d.maximum);
                    CHECK(found);
                }
            } else
                for (const auto &t : effectTypes()) {
                    const std::string_view id = t.typeId; // A model of that module: "<module>.m###" (not one with its own panel).
                    if (id.size() == module(r.typeId).size() + 5 && id.starts_with(module(r.typeId)) &&
                        id.substr(module(r.typeId).size(), 2) == ".m" && !hasOwnPanelSince3C(id))
                        CHECK(same(id, r.replacement));
                }
            CHECK(retiredModelReplacement(r.typeId) == r.replacement);
        }
    CHECK(retired == (335 - 57) + (87 - 20) + (339 - 131)); // 761 catalogue models, 208 kept.
    for (const auto &t : effectTypes()) CHECK(retiredModelReplacement(t.typeId).empty());
    // Nothing writes a dropped model any more (the encoder refuses unknown types): the older
    // file is made by writing a kept model and putting the dropped ID (same length) in its place.
    const auto asOlder = [](std::string bytes) {
        auto payload = bytes.substr(74);
        for (auto at = payload.find("head.m001"); at != std::string::npos; at = payload.find("head.m001", at)) payload.replace(at, 9, "head.m002");
        return bytes.substr(0, 10) + sha256(payload) + payload;
    };
    RigPreset p;
    p.graph = identity(2);
    auto h = node("h", "gain", 2);
    h.typeId = "head.m001";
    p.graph.nodes.insert(p.graph.nodes.begin() + 1, h);
    p.graph.connections = {{"i", "out", "h", "in", PortKind::audio}, {"h", "out", "o", "in", PortKind::audio}};
    p.controls.baseValues = {{{"h", "volume"}, 7.5f}, {{"h", "level"}, -2}};
    const auto bytes = encodePreset(p);
    if (!bytes) for (const auto &x : bytes.diagnostics) std::printf("  %s %s\n", x.code.c_str(), x.message.c_str());
    CHECK(bytes);
    CHECK(!decodePreset(*bytes.value).migrated); // A kept model is left as it is.
    const auto opened = decodePreset(asOlder(*bytes.value));
    CHECK(opened && opened.migrated);
    CHECK(opened.value->graph.nodes[1].typeId == "head.m001" && opened.value->modules[1].typeId == "head.m001");
    CHECK(opened.value->controls.baseValues == p.controls.baseValues);
    DawState d;
    d.committed = p;
    d.applied.generation = 1;
    d.applied.document = p.controls;
    d.recoveryDraft = p;
    const auto host = encodeDawState(d);
    CHECK(host);
    const auto reopened = decodeDawState(asOlder(*host.value));
    CHECK(reopened && reopened.migrated && reopened.value->committed.graph.nodes[1].typeId == "head.m001");
    CHECK(reopened.value->recoveryDraft && reopened.value->recoveryDraft->graph.nodes[1].typeId == "head.m001");
    CHECK(reopened.value->committed.controls.baseValues == p.controls.baseValues);
}

// Voicings do what their design says: of two models with the same preamp voice, tone stack place,
// speaker and Gain, the one with a fixed bright shelf at least 4 dB higher (and a top low-pass no
// lower) has more top (the selection keeps no Bright / Normal sibling pair); the high-gain models distort more than the clean ones at their own
// defaults; the tone stack works wherever the model puts it.
BESSEL_TEST(head_models_follow_their_voicing, "effects") {
    const auto models = headModels();
    const auto quiet = sine(3000, 48000, 12000, .002f);
    std::size_t pairs = 0;
    for (const auto &bright : models)
        for (const auto &other : models)
            if (bright.voice == other.voice && bright.tone == other.tone && bright.speaker == other.speaker &&
                bright.gain == other.gain && bright.brightDb - other.brightDb >= 4 && bright.topHz >= other.topHz) {
                const auto a = headRun(std::string(bright.typeId).c_str(), quiet, {});
                const auto b = headRun(std::string(other.typeId).c_str(), quiet, {});
                CHECK(goertzel(a, 6000, 12000, 3000) > goertzel(b, 6000, 12000, 3000) * 1.5);
                ++pairs;
            }
    CHECK(pairs >= 1);
    // A quarter second, measured over its second half.
    const auto tone = sine(220, 48000, 12000, .1f);
    const auto shortDistortion = [](const std::vector<float> &y) {
        double harmonics = 0;
        for (int k = 2; k <= 5; ++k) harmonics += goertzel(y, 6000, 12000, 220.0 * k);
        return harmonics / goertzel(y, 6000, 12000, 220);
    };
    double clean = 0, high = 0;
    std::size_t cleanCount = 0, highCount = 0;
    for (const auto &m : models) {
        if (m.voice != 0 && m.voice != 2) continue;
        const double d = shortDistortion(headRun(std::string(m.typeId).c_str(), tone, {}));
        (m.voice == 0 ? clean : high) += d;
        ++(m.voice == 0 ? cleanCount : highCount);
    }
    CHECK(cleanCount >= 10 && highCount >= 10);
    CHECK(high / static_cast<double>(highCount) > 4 * clean / static_cast<double>(cleanCount));
    // Bass (or Low) 10 against 0 on a quiet 80 Hz tone, on one model of every core that has it.
    std::set<HeadCore> cores;
    for (const auto &m : models) {
        const auto id = std::string(m.typeId);
        const auto bass = std::string(topologyHeadParameterFrom9(id, "bass"));
        if (bass.empty() || bass == "tone" || !cores.insert(topologyHeadCore(id)).second) continue;
        const auto low = sine(80, 48000, 24000, .002f);
        const auto up = headRun(id.c_str(), low, {set(bass, 10), set("ex_power", 0)});
        const auto down = headRun(id.c_str(), low, {set(bass, 0), set("ex_power", 0)});
        CHECK(goertzel(up, 12000, 24000, 80) > goertzel(down, 12000, 24000, 80) * 4);
    }
    CHECK(cores.size() == 10);
}

// ---------------------------------------------------------------- head topologies (Phase 3A)
namespace {
// The tone network solved independently: complex nodal analysis at one frequency (Gaussian
// elimination), the same parts and connections as the header describes.
double networkByNodes(const ToneNetworkParts &p, double t, double m, double l, double hz) {
    using C = std::complex<double>;
    const C s(0, 2 * std::numbers::pi * hz);
    const auto r = [](double pot, double share) { return pot * std::max(share, toneNetworkEnd); };
    const C yC1 = s * p.trebleCap, yA = 1 / r(p.treblePot, 1 - t), yB = 1 / r(p.treblePot, t), ySlope = 1 / p.slope;
    const C yC2 = s * p.bassCap, yC3 = s * p.midCap, yBass = 1 / r(p.bassPot, l), yMid = 1 / r(p.midPot, m);
    const C yLoad = 1 / toneNetworkLoad;
    // Unknowns: P, W, T, S, M. Input at 1 V.
    std::array<std::array<C, 6>, 5> a{};
    a[0] = {yC1 + yA, -yA, 0, 0, 0, yC1};
    a[1] = {-yA, yA + yB + yLoad, -yB, 0, 0, 0};
    a[2] = {0, -yB, yB + yC2 + yBass, -yC2, -yBass, 0};
    a[3] = {0, 0, -yC2, ySlope + yC2 + yC3, -yC3, ySlope};
    a[4] = {0, 0, -yBass, -yC3, yBass + yC3 + yMid, 0};
    for (std::size_t i = 0; i < 5; ++i) {
        std::size_t pivot = i;
        for (std::size_t k = i + 1; k < 5; ++k) if (std::abs(a[k][i]) > std::abs(a[pivot][i])) pivot = k;
        std::swap(a[i], a[pivot]);
        for (std::size_t k = 0; k < 5; ++k) {
            if (k == i) continue;
            const C f = a[k][i] / a[i][i];
            for (std::size_t j = i; j < 6; ++j) a[k][j] -= f * a[i][j];
        }
    }
    return 20 * std::log10(std::abs(a[1][5] / a[1][1]));
}
double toneAt(const char *type, double hz, std::vector<ParameterEvent> events, float amplitude = .002f) {
    const auto y = headRun(type, sine(hz, 48000, 24000, amplitude), std::move(events));
    return 10 * std::log10(goertzel(y, 12000, 24000, hz) + 1e-30); // goertzel gives power.
}
std::vector<std::string> topologyHeads() {
    std::vector<std::string> out;
    for (const auto &m : headModels()) if (isTopologyHead(m.typeId)) out.emplace_back(m.typeId);
    return out;
}
} // namespace

// The tone network's response, as the cores compute it (from the determinants of its nodal
// equations), against a separate complex nodal solve, for every part set, over the knobs.
BESSEL_TEST(topology_tone_network_matches_its_nodal_solution, "heads") {
    for (const auto &p : toneNetworkParts)
        for (const float treble : {0.f, 3.f, 5.f, 10.f})
            for (const float mid : {0.f, 5.f, 10.f})
                for (const float bass : {0.f, 5.f, 10.f})
                    for (const double hz : {40.0, 120.0, 400.0, 1000.0, 3000.0, 9000.0}) {
                        const double t = treblePosition(treble), m = taperPosition(mid), l = taperPosition(bass);
                        const double a = toneNetworkGainDb(p, t, m, l, hz), b = networkByNodes(p, t, m, l, hz);
                        if (!(std::abs(a - b) < .01)) std::printf("  %g %g %g at %g Hz: %g vs %g dB\n", treble, mid, bass, hz, a, b);
                        CHECK(std::abs(a - b) < .01);
                    }
    // The American part set's mid scoop is deeper than the British one's at the middle settings.
    const auto scoop = [](const ToneNetworkParts &p) {
        const double t = .5, m = taperPosition(5), l = taperPosition(5);
        double low = 1e9;
        for (double hz = 200; hz <= 1500; hz *= 1.05) low = std::min(low, toneNetworkGainDb(p, t, m, l, hz));
        return (toneNetworkGainDb(p, t, m, l, 80) + toneNetworkGainDb(p, t, m, l, 5000)) / 2 - low;
    };
    std::printf("  scoop: American %.1f dB, British %.1f dB\n", scoop(toneNetworkParts[1]), scoop(toneNetworkParts[2]));
    CHECK(scoop(toneNetworkParts[1]) > scoop(toneNetworkParts[2]) + 2);
}

// Each model shows its own panel: only the controls it has (Main), GEQ on the pre-stack cores,
// Expert on all; a control it lacks is refused.
BESSEL_TEST(topology_heads_show_their_own_controls, "heads") {
    const auto ids = [](const char *type) {
        std::vector<std::string> out;
        for (const auto &d : effectParameters(type)) out.push_back(d.id);
        return out;
    };
    const std::vector<std::string> expert{"ex_input", "ex_low_cut", "ex_sag", "ex_bias", "ex_feedback", "ex_speaker", "ex_power", "bypass"};
    const auto with = [&](std::vector<std::string> main) { main.insert(main.end(), expert.begin(), expert.end()); return main; };
    CHECK(ids("head.m001") == with({"volume", "level"}));
    CHECK(ids("head.m109") == with({"volume", "bright", "treble", "bass", "level"}));
    CHECK(ids("head.m313") == with({"gain", "treble", "bass", "mid", "presence", "master", "geq_on", "level", "geq_80", "geq_240",
                                    "geq_750", "geq_2200", "geq_6600"}));
    CHECK(ids("head.m227") == with({"pre_gain", "low", "mid", "high", "resonance", "presence", "post_gain", "level"}));
    // Every head: at most 16 Main controls, one meaning per ID (unit and range) across the heads.
    std::map<std::string, std::tuple<std::string, float, float>> meaning;
    for (const auto &type : topologyHeads()) {
        std::size_t main = 0;
        for (const auto &d : effectParameters(type)) {
            if (d.id.rfind("ex_", 0) != 0 && d.id.rfind("geq_", 0) != 0 && d.id != "bypass") ++main;
            if (d.id.rfind("geq_", 0) == 0 && d.id != "geq_on") continue;
            const auto [it, added] = meaning.insert({d.id, {d.unit, d.minimum, d.maximum}});
            CHECK(added || it->second == std::make_tuple(d.unit, d.minimum, d.maximum));
        }
        CHECK(main <= 16);
    }
    Rendered small("head.m109");
    const auto before = small.engine.stats().invalidEvents;
    small.run({std::vector<float>(256, 0.f)}, {set("mid", 3), set("presence", 4), set("geq_750", 2), set("gain", 4)});
    CHECK(small.engine.stats().invalidEvents == before + 4);
}

// The cores do what their circuits are designed to: (1) the class-A Tone Cut darkens clockwise;
// (2) the graphic EQ moves its band only while on; (3) with less feedback (the modern mode) the
// speaker's resonances come through more; (4) a bass head keeps 50 Hz where a tight high-gain head drops it; (5) the
// solid-state head is linear and has no sag; (6) the tweed head compresses more than the clean
// American one as it is played harder; (7) high-gain cores distort more than the clean ones.
BESSEL_TEST(topology_cores_follow_their_design, "heads") {
    // (1)
    const double open = toneAt("head.m100", 4000, {set("cut", 0)}), cut = toneAt("head.m100", 4000, {set("cut", 10)});
    std::printf("  tone cut at 4 kHz: %.1f dB\n", cut - open);
    CHECK(cut < open - 10);
    // (2)
    const double up = toneAt("head.m313", 750, {set("geq_750", 12), set("ex_power", 0)});
    const double down = toneAt("head.m313", 750, {set("geq_750", -12), set("ex_power", 0)});
    const double offUp = toneAt("head.m313", 750, {set("geq_on", 0), set("geq_750", 12), set("ex_power", 0)});
    const double offDown = toneAt("head.m313", 750, {set("geq_on", 0), set("geq_750", -12), set("ex_power", 0)});
    std::printf("  graphic 750 Hz: on %.1f dB, off %.2f dB\n", up - down, offUp - offDown);
    CHECK(up - down > 20 && up - down < 28 && std::abs(offUp - offDown) < .01);
    // (3) Less feedback: the speaker's low resonance and rising top come through (5 kHz and
    // 90 Hz against 700 Hz, power stage on, a very quiet tone at Gain 0).
    // The same model at each mode's feedback (the models' own voicings differ besides).
    const auto edges = [](float feedback) {
        const std::vector<ParameterEvent> quiet{set("gain", 0), set("ex_feedback", feedback)}; // Kept linear.
        return toneAt("head.m240", 5000, quiet, 2e-4f) + toneAt("head.m240", 90, quiet, 2e-4f) -
               2 * toneAt("head.m240", 700, quiet, 2e-4f);
    };
    const double vintage = edges(defaultOf("head.m239", "ex_feedback")), modern = edges(defaultOf("head.m240", "ex_feedback"));
    std::printf("  speaker edges vs 700 Hz: vintage %.1f dB, modern %.1f dB\n", vintage, modern);
    CHECK(modern > vintage + 2);
    CHECK(defaultOf("head.m240", "ex_feedback") < defaultOf("head.m239", "ex_feedback"));
    // (4) 50 Hz against 1 kHz.
    const auto lowEnd = [](const char *type) { return toneAt(type, 50, {}) - toneAt(type, 1000, {}); };
    const double bassHead = lowEnd("head.m279"), tight = lowEnd("head.m227");
    std::printf("  50 Hz vs 1 kHz: bass %.1f dB, high gain %.1f dB\n", bassHead, tight);
    CHECK(bassHead > tight + 12);
    // (5) Five times the input, five times the output (within 0.5 dB); no sag.
    const double soft = toneAt("head.m178", 440, {}, .002f), loud = toneAt("head.m178", 440, {}, .01f);
    CHECK(std::abs(loud - soft - 20 * std::log10(5.0)) < .5);
    CHECK(defaultOf("head.m178", "ex_sag") == 0);
    // (6) Output rise for a 12 dB harder signal.
    const auto rise = [](const char *type) { return toneAt(type, 220, {}, .2f) - toneAt(type, 220, {}, .05f); };
    const double tweed = rise("head.m107"), clean = rise("head.m124");
    std::printf("  rise for +12 dB in: tweed %.1f dB, American %.1f dB\n", tweed, clean);
    CHECK(tweed < clean - 3);
    // (7)
    const auto tone = sine(220, 48000, 48000, .1f);
    double cleanD = 0, highD = 0;
    for (const char *type : {"head.m124", "head.m109", "head.m223"}) cleanD += distortion(headRun(type, tone, {}));
    for (const char *type : {"head.m227", "head.m262", "head.m240"}) highD += distortion(headRun(type, tone, {}));
    std::printf("  distortion: clean %.3f, high gain %.3f\n", cleanD / 3, highD / 3);
    CHECK(highD > 4 * cleanD);
}

// Every knob and switch of one model per core, changed while it plays, does not click (as the
// editor sends them: knobs with their smoothing, switches without).
BESSEL_TEST(topology_heads_change_without_clicks, "heads") {
    const auto largestStep = [](const std::vector<float> &x, std::size_t from, std::size_t to) {
        float worst = 0;
        for (std::size_t n = from + 1; n < to; ++n) worst = std::max(worst, std::abs(x[n] - x[n - 1]));
        return worst;
    };
    std::set<HeadCore> cores;
    std::size_t clicks = 0;
    for (const auto &type : {"head.m204", "head.m205", "head.m156", "head.m313", "head.m279", "head.m178", "head.m288", "head.m065",
                             "head.m239", "head.m245", "head.m001", "head.m009", "head.m201", "head.m187", "head.m105"}) {
        cores.insert(topologyHeadCore(type));
        for (const auto &d : effectParameters(type)) {
            if (d.id == "bypass") continue;
            // From the default to each end; a switch or choice (sent without smoothing) also back
            // from each end. A knob glides the same way in both directions.
            for (const auto [from, value] : {std::pair{d.defaultValue, d.maximum}, {d.defaultValue, d.minimum},
                                              {d.maximum, d.defaultValue}, {d.minimum, d.defaultValue}}) {
                if (value == from || (from != d.defaultValue && d.smoothingFrames > 0)) continue;
                Rendered r(type);
                // The mid frequency is heard only with the mid away from 0 dB.
                std::vector<ParameterEvent> start{{"fx", d.id, from, 0, 0}};
                if (d.id == "mid_freq") start.push_back({"fx", "mid", 0, 0, 0});
                const auto before = r.run({sine(220, 48000, 12000, .1f)}, start)[0];
                const auto after = r.run({sine(220, 48000, 12000, .1f)}, {{"fx", d.id, value, 0, d.smoothingFrames}})[0];
                const float baseline = std::max(largestStep(before, 6000, before.size()), largestStep(after, 6000, after.size()));
                float settled = 0, peak = 0;
                for (std::size_t n = 0; n < before.size(); ++n) settled = std::max({settled, std::abs(before[n]), n >= 6000 ? std::abs(after[n]) : 0.f});
                for (std::size_t n = 0; n < 6000; ++n) peak = std::max(peak, std::abs(after[n]));
                const bool ok = largestStep(after, 0, 6000) < baseline * 8 + 1e-4f && peak < settled * 1.5f + 1e-4f;
                if (!ok) std::fprintf(stderr, "%s %s=%g: step %g baseline %g peak %g settled %g\n", type, d.id.c_str(), value,
                                      largestStep(after, 0, 6000), baseline, peak, settled);
                clicks += ok ? 0 : 1;
            }
        }
    }
    CHECK(clicks == 0 && cores.size() == 10);
}

// After a loud burst, five seconds of silence: no head puts out a subnormal number (its filter
// and stage states are flushed). One model of every core, every variant (single-ended, diode
// clipper, overdrive stage, modern mode, solid state, preamp) and the one-knob tone, on two
// channels: the other models run the same code with other values.
BESSEL_TEST(topology_heads_leave_no_subnormals_on_silence, "heads") {
    std::size_t bad = 0;
    for (const std::string type : {"head.m187", "head.m001", "head.m009", "head.m201", "head.m065", "head.m335", "head.m204",
                                   "head.m205", "head.m156", "head.m239", "head.m240", "head.m313", "head.m245", "head.m279",
                                   "head.m178", "head.m288", "head.m105"}) {
        const std::uint32_t channels = 2;
        Rendered r(type, channels);
        std::vector<float> x(48000 * 5, 0.f);
        for (std::size_t n = 0; n < 4800; ++n) x[n] = .8f * static_cast<float>(std::sin(n * .05));
        std::vector<std::vector<float>> in(channels, x);
        const auto y = r.run(in, {{"fx", "chorus", 1, 0, 0}});
        bool normal = true;
        for (const auto &c : y) for (const float v : c) normal = normal && (v == 0 || std::abs(v) >= 1.17549435e-38f);
        if (!normal) std::fprintf(stderr, "%s (%u channels) puts out a subnormal\n", type.c_str(), channels);
        bad += normal ? 0 : 1;
    }
    CHECK(bad == 0);
}

// Saved schema-9 files hold every value, defaults included: a head value stored at its old
// default opens at the new design's default (a class-A or single-ended model at its feedback 0,
// not the old shared 50), as a freshly added head; a value chosen away from it is kept. A binding
// range converts its ends as stored (its order kept), and a Scene that stored an old default keeps
// that parameter at the new default.
BESSEL_TEST(schema9_head_defaults_open_as_the_new_designs, "heads") {
    RigPreset p;
    p.schemaVersion = 9;
    p.graph.rigId = "r";
    p.graph.nodes = {{"a", "head.m001"}, {"b", "head.m240"}, {"c", "head.m201"}};
    p.controls.baseValues = {{{"a", "feedback"}, 50}, {{"a", "bias"}, 0}, {{"b", "feedback"}, 50},
                             {{"c", "feedback"}, 40}, {{"c", "presence"}, 5}};
    p.controls.bindings = {{"map", midiCcSourceId(1, 7), {{"a", "feedback"}, 50, 100, 1}, "", TakeoverPolicy::immediate}};
    p.controls.scenes = {{"A", {{{"a", "feedback"}, 50}}, {}}};
    p.controls.defaultScene = "A";
    CHECK(migratePreset(p));
    const auto value = [&](const char *instance, const char *id) -> std::optional<float> {
        for (const auto &v : p.controls.baseValues)
            if (v.address.instanceId == instance && v.address.parameterId == id) return v.value;
        return std::nullopt;
    };
    const auto at = [&](const char *instance, const char *type, const char *id) {
        return value(instance, id).value_or(defaultOf(type, id));
    };
    CHECK(at("a", "head.m001", "ex_feedback") == defaultOf("head.m001", "ex_feedback"));
    CHECK(at("b", "head.m240", "ex_feedback") == defaultOf("head.m240", "ex_feedback"));
    CHECK(defaultOf("head.m001", "ex_feedback") != 50 && defaultOf("head.m240", "ex_feedback") != 50);
    CHECK(at("c", "head.m201", "ex_feedback") == 40);
    CHECK(!value("c", "presence")); // Not on the class-A panel: dropped.
    const auto &t = p.controls.bindings[0].target;
    CHECK(t.address.parameterId == "ex_feedback" && t.minimum == 50 && t.maximum == 100);
    // The Scene keeps its own value of the parameter it stored, now the new default too.
    CHECK(p.controls.scenes[0].values.size() == 1 && p.controls.scenes[0].values[0].address.parameterId == "ex_feedback" &&
          p.controls.scenes[0].values[0].value == defaultOf("head.m001", "ex_feedback"));
}

// A whole schema-9 head saved at its old defaults (as a saved file holds them: frozen Gain,
// Master, Sag and Speaker of that model, the shared ones of the rest) opens exactly as a freshly
// added head, a single-ended model and one with two jumped volumes alike; in a DAW state the
// readback agrees with the document.
BESSEL_TEST(schema9_heads_saved_at_their_defaults_open_as_fresh_heads, "heads") {
    struct Old { const char *instance, *type; float gain, master, sag, speaker; };
    const std::vector<Old> heads{{"a", "head.m001", 4, 6, 55, 1}, {"b", "head.m105", 4, 4, 35, 1}, {"c", "head.m240", 6.5f, 3, 15, 2}};
    RigPreset p;
    p.schemaVersion = 9;
    p.graph.rigId = "r";
    ControlState readback;
    for (const auto &h : heads) {
        p.graph.nodes.push_back({h.instance, h.type});
        const std::vector<std::pair<const char *, float>> all{
            {"input", 0}, {"gain", h.gain}, {"bass", 5}, {"mid", 5}, {"treble", 5}, {"bright", 0}, {"power", 1}, {"master", h.master},
            {"presence", 5}, {"depth", 3}, {"feedback", 50}, {"bias", 0}, {"sag", h.sag}, {"speaker", h.speaker}, {"level", 0}, {"bypass", 0}};
        for (const auto &[id, v] : all) {
            p.controls.baseValues.push_back({{h.instance, id}, v});
            readback.parameters.push_back({{h.instance, id}, v, v, std::nullopt, ControlSource::base});
        }
    }
    DawState d;
    d.schemaVersion = 9;
    d.committed = p;
    d.applied.document = p.controls;
    d.applied.state = readback;
    CHECK(migratePreset(p));
    CHECK(migrateDawState(d));
    for (const auto &h : heads)
        for (const auto &def : effectParameters(h.type)) {
            if (def.id == "bypass") continue;
            float doc = def.defaultValue;
            for (const auto &v : p.controls.baseValues)
                if (v.address.instanceId == h.instance && v.address.parameterId == def.id) doc = v.value;
            if (doc != def.defaultValue) std::fprintf(stderr, "%s %s opens at %g, new default %g\n", h.type, def.id.c_str(), doc, def.defaultValue);
            CHECK(doc == def.defaultValue);
            for (const auto &r : d.applied.state.parameters)
                if (r.address.instanceId == h.instance && r.address.parameterId == def.id) CHECK(r.baseValue == def.defaultValue);
        }
}

// Schema-9 projects (tests/fixtures/v9-models, written by the b9d3fdf build): they open at
// schema 10 with every head on its own controls, every value, Scene, Channel, macro, binding,
// Modifier, host slot and Performance control on a head parameter that still exists, and none on
// one that does not; a dropped model opens as the kept one (heads through the step, drives and
// effects as before); the original head and the other modules keep their values.
BESSEL_TEST(schema9_models_open_on_their_own_controls, "effects") {
    const auto dir = std::filesystem::path(__FILE__).parent_path().parent_path() / "fixtures" / "v9-models";
    const auto read = [&](const char *name) {
        std::ifstream in(dir / name, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const auto preset = decodePreset(read("models.preset"));
    if (!preset) for (const auto &x : preset.diagnostics) std::printf("  %s %s\n", x.code.c_str(), x.message.c_str());
    CHECK(preset && preset.migrated);
    const auto daw = decodeDawState(read("models.dawstate"));
    if (!daw) for (const auto &x : daw.diagnostics) std::printf("  %s %s\n", x.code.c_str(), x.message.c_str());
    CHECK(daw && daw.migrated);
    if (!preset || !daw) return;
    const auto &p = *preset.value;
    CHECK(p.schemaVersion == currentPresetSchema);
    std::map<std::string, std::string> types;
    for (const auto &n : p.graph.nodes) types[n.instanceId] = n.typeId;
    CHECK(types["h5"] == "head.m003" && types["d2"] == "drive.m034" && types["r1"] == "reverb.m001");
    for (const auto &m : p.modules) CHECK(m.typeId == types[m.instanceId]);
    const auto exists = [&](const ParameterAddress &a) {
        for (const auto &d : effectParameters(types[a.instanceId])) if (d.id == a.parameterId) return true;
        return false;
    };
    const auto value = [&](const ControlDocument &c, const char *instance, const char *id) -> std::optional<float> {
        for (const auto &v : c.baseValues) if (v.address.instanceId == instance && v.address.parameterId == id) return v.value;
        return std::nullopt;
    };
    for (const auto *doc : {&p.controls, &daw.value->committed.controls, &daw.value->applied.document}) {
        const auto &c = *doc;
        for (const auto &v : c.baseValues) CHECK(exists(v.address));
        for (const auto &s : c.scenes) {
            for (const auto &v : s.values) CHECK(exists(v.address));
            for (const auto &b : s.bindings) CHECK(exists(b.target.address));
        }
        for (const auto &m : c.macros) for (const auto &t : m.targets) CHECK(exists(t.address));
        for (const auto &b : c.bindings) if (b.macroId.empty()) CHECK(exists(b.target.address));
        for (const auto &set : c.channels) for (const auto &list : set.values) for (const auto &v : list) CHECK(exists(v.address));
        for (const auto &m : c.modifiers) for (const auto &t : m.targets) CHECK(exists(t.address));
        for (const auto &pc : c.performance) CHECK(exists(pc.address));
        for (const auto &h : c.hostSlots) CHECK(!h.targetValid || exists(h.address));
        // Values carried over: h1 (gain, tone, presence, depth -> its controls; Expert); h2 (a
        // panel with no Mid: its mid dropped); the original head, the original drive, the reverbs as they
        // were. The catalogue drives on their own controls (3B): d1's Drive is its Gain; d2 (the
        // dropped model, opened as a kept one with no Tone knob) loses its Tone.
        CHECK(value(c, "h1", "gain") == 7.5f && value(c, "h1", "bass") == 6 && value(c, "h1", "presence") == 6.5f);
        CHECK(value(c, "h1", "ex_input") == 3 && value(c, "h1", "ex_feedback") == 40 && value(c, "h1", "ex_sag") == 25);
        CHECK(!value(c, "h1", "depth") && !value(c, "h1", "bright") && !value(c, "h2", "mid"));
        CHECK(value(c, "h2", "volume") == 4 && value(c, "h2", "treble") == 6);
        CHECK(value(c, "h4", "volume") == 6 && !value(c, "h4", "treble"));
        CHECK(value(c, "lh", "gain") == 3 && value(c, "d1", "gain") == 6 && !value(c, "d1", "drive") && !value(c, "d2", "tone") &&
              value(c, "r1", "mix") == 30);
    }
    const auto &c = p.controls;
    // Scenes keep only what they stored, under the new names: a dropped control pins nothing new.
    for (const auto &scene : c.scenes)
        for (const auto &v : scene.values) {
            CHECK(v.address.instanceId != "h2"); // Its only Scene value (mid) is gone.
            if (v.address.instanceId == "h1") CHECK(v.address.parameterId == "mid");
            if (v.address.instanceId == "h4") CHECK(v.address.parameterId == "volume" && v.value == 9);
        }
    // A Scene binding's range keeps its ends (h5's treble 2..8 on its own treble).
    for (const auto &scene : c.scenes)
        for (const auto &b : scene.bindings)
            CHECK(b.target.address.parameterId == "treble" && b.target.minimum == 2 && b.target.maximum == 8);
    // Host slots: master kept (h1 has one), h2's mid and h1's depth lose their targets, the drive's stays.
    for (const auto &h : c.hostSlots) {
        if (h.slot == 1) CHECK(h.targetValid && h.address.parameterId == "master");
        if (h.slot == 2 || h.slot == 3) CHECK(!h.targetValid);
        if (h.slot == 4) CHECK(h.targetValid && h.address.instanceId == "d1" && h.address.parameterId == "gain");
    }
    // The Performance page keeps h1's drive and h2's treble; h3's mid stays (it has one).
    CHECK(c.performance.size() == 3);
    CHECK(c.modifiers.size() == 1 && c.modifiers[0].targets.size() == 1 && c.modifiers[0].targets[0].address.parameterId == "presence");
    CHECK(c.channels.size() == 1 && c.channels[0].values.size() == 2);
    // Opened again: no further change, and it plays.
    const auto again = encodePreset(p);
    CHECK(again && !decodePreset(*again.value).migrated);
    Engine engine;
    engine.prepare({48000, 128, 8});
    const auto errors = engine.loadRig(p.graph, {});
    CHECK(errors.empty());
}

// ---------------------------------------------------------------- Cab controls (03)
namespace {
struct CabStage {
    ModuleDefinition module;
    std::size_t block{128};
    explicit CabStage(std::uint32_t channels = 1, bool micB = false) {
        const auto identity = [&] { // The convolution's stand-in: the identity (the same IR on both).
            ModuleDefinition inner;
            inner.descriptor.inputs = {{"in", channels, PortKind::audio}};
            inner.descriptor.outputs = {{"out", channels, PortKind::audio}};
            inner.processor = std::make_unique<StandIn>(1e9f);
            return inner;
        };
        std::optional<ModuleDefinition> b;
        if (micB) b = identity();
        module = makeCabControls(channels, {48000, 128, 2}, identity(), std::move(b));
    }
    std::vector<std::vector<float>> run(std::vector<std::vector<float>> x, std::vector<std::pair<const char *, float>> set = {},
                                        std::uint32_t frames = 64) {
        for (auto [id, value] : set) CHECK(module.processor->setParameterSmooth(id, value, frames));
        std::vector<std::vector<float>> y(x.size(), std::vector<float>(x[0].size()));
        for (std::size_t at = 0; at < x[0].size(); at += block) {
            const auto n = static_cast<std::uint32_t>(std::min(block, x[0].size() - at));
            std::array<const float *, 2> in{}; std::array<float *, 2> out{};
            for (std::size_t c = 0; c < x.size(); ++c) { in[c] = x[c].data() + at; out[c] = y[c].data() + at; }
            const ConstAudioPort ip{std::span<const float *const>(in.data(), x.size())};
            const AudioPort op{std::span<float *const>(out.data(), x.size())};
            module.processor->process({&ip, 1}, {&op, 1}, n);
        }
        return y;
    }
    double gain(double hz, std::vector<std::pair<const char *, float>> set) {
        const auto x = sine(hz, 48000, 48000, .1f);
        const auto y = run({x}, std::move(set))[0];
        return db(rms(y, 24000, 24000) / rms(x, 24000, 24000));
    }
};
}
// At the defaults (as a rig sends them on loading) the microphone's sound is untouched.
BESSEL_TEST(cab_controls_defaults_are_exact, "effects") {
    CabStage stage(2);
    const auto left = sine(220, 48000, 4800, .5f), right = sine(330, 48000, 4800, .4f);
    const auto definitions = effectParameters("cab.ir");
    std::vector<std::pair<const char *, float>> defaults;
    for (const auto &d : definitions) if (d.id != "bypass") defaults.push_back({d.id.c_str(), d.defaultValue});
    const auto y = stage.run({left, right}, defaults);
    CHECK(y[0] == left && y[1] == right);
}
// Spec 03: level in dB; polarity flips the sign; a 1 ms delay moves the response 48 samples
// later (with an undelayed copy it would cancel first at 500 Hz); pan as balance; the cuts
// are 12 dB/oct, -3 dB at their corner, Off at the ends.
BESSEL_TEST(cab_controls_level_polarity_delay_pan_and_cuts, "effects") {
    CHECK_NEAR(CabStage().gain(1000, {{"a_level", -6}}), -6, .01);
    const auto tone = sine(220, 48000, 9600, .3f);
    auto y = CabStage().run({tone}, {{"a_polarity", 1}}, 0)[0];
    for (std::size_t n = 0; n < tone.size(); ++n) CHECK(y[n] == -tone[n]);
    std::vector<float> pulse(4800, 0.f); pulse[100] = 1;
    y = CabStage().run({pulse}, {{"a_delay", 1}}, 0)[0];
    CHECK(y[148] == 1 && energyAfter(y, 149) == 0 && energyAfter(y, 0) == 1);
    const auto pan = CabStage(2).run({tone, tone}, {{"a_pan", 50}}, 0);
    CHECK_NEAR(pan[0][1000], tone[1000] * .5f, 1e-6);
    CHECK(pan[1][1000] == tone[1000]);
    const auto mono = CabStage(1).run({tone}, {{"a_pan", 100}}, 0)[0]; // No pan on one channel.
    CHECK(mono == tone);
    CHECK_NEAR(CabStage().gain(70, {{"low_cut", 70}}), -3.01, .1);
    CHECK_NEAR(CabStage().gain(35, {{"low_cut", 70}}), -12.3, .6);
    CHECK(std::abs(CabStage().gain(1000, {{"low_cut", 70}})) < .05);
    CHECK_NEAR(CabStage().gain(8000, {{"high_cut", 8000}}), -3.01, .1);
    CHECK(std::abs(CabStage().gain(500, {{"high_cut", 8000}})) < .05);
    CHECK(std::abs(CabStage().gain(25, {{"low_cut", 70}, {"low_cut", 20}})) < .05);   // Back to Off.
    CHECK(std::abs(CabStage().gain(15000, {{"high_cut", 8000}, {"high_cut", 20000}})) < .05);
}
// Every change glides or crossfades, going there and coming back, at small host blocks: no
// step much larger than the signal's own, no burst.
BESSEL_TEST(cab_controls_changes_do_not_click, "effects") {
    const std::vector<std::pair<const char *, float>> changes{{"a_level", -60}, {"a_level", 12}, {"a_polarity", 1},
                                                              {"a_delay", 20}, {"a_pan", -100}, {"low_cut", 400},
                                                              {"high_cut", 1000}};
    for (auto [id, value] : changes) {
        const auto neutral = [&] { for (const auto &d : effectParameters("cab.ir")) if (d.id == id) return d.defaultValue; return 0.f; }();
        CabStage stage(2);
        stage.block = 32;
        // 44 whole periods, starting off a zero crossing, so each run continues the last one
        // and a change lands where the signal is not near zero.
        std::vector<float> x(9600);
        for (std::size_t n = 0; n < x.size(); ++n) x[n] = .1f * static_cast<float>(std::cos(2 * std::numbers::pi * 220 * double(n) / 48000));
        const auto heard = stage.run({x, x}); // Heard before the change.
        const float last = heard[0].back(), lastRight = heard[1].back();
        std::uint32_t frames = 0; // Each parameter's own smoothing, as the control runtime sends it.
        for (const auto &d : effectParameters("cab.ir")) if (d.id == id) frames = d.smoothingFrames;
        const auto there = stage.run({x, x}, {{id, value}}, frames);
        const auto back = stage.run({x, x}, {{id, neutral}}, frames);
        // Reference: the largest settled step and level of the input and of both settled ends.
        float baseline = 0, settled = 0;
        for (std::size_t n = 6001; n < x.size(); ++n)
            for (const std::vector<float> *y : std::array<const std::vector<float> *, 5>{&x, &there[0], &back[0], &there[1], &back[1]}) {
                baseline = std::max(baseline, std::abs((*y)[n] - (*y)[n - 1]));
                settled = std::max(settled, std::abs((*y)[n]));
            }
        // Each run joined to the end of the one before it: a change lands on the first sample.
        for (const auto &[y, previous] : std::array<std::pair<const std::vector<float> *, float>, 4>{
                 {{&there[0], last}, {&back[0], there[0].back()}, {&there[1], lastRight}, {&back[1], there[1].back()}}}) {
            float step = std::abs((*y)[0] - previous), peak = 0;
            for (std::size_t n = 1; n < x.size(); ++n) {
                step = std::max(step, std::abs((*y)[n] - (*y)[n - 1]));
                peak = std::max(peak, std::abs((*y)[n]));
            }
            if (!(step < baseline * 3 && peak < settled * 1.5f))
                std::fprintf(stderr, "cab %s: step %g baseline %g peak %g\n", id, step, baseline, peak);
            CHECK(step < baseline * 3 && peak < settled * 1.5f);
        }
    }
}
BESSEL_TEST(cab_controls_do_not_allocate, "effects") {
    CabStage stage(2);
    std::vector<float> l(4097, .1f), r(4097, -.1f), ol(4097), orr(4097);
    const float *in[2]{l.data(), r.data()};
    float *out[2]{ol.data(), orr.data()};
    const ConstAudioPort ip{std::span<const float *const>(in, 2)};
    const AudioPort op{std::span<float *const>(out, 2)};
    std::size_t allocations, deallocations;
    {
        AllocationProbe probe;
        stage.module.processor->process({&ip, 1}, {&op, 1}, 4097);
        for (const auto &d : stage.module.descriptor.parameters) {
            CHECK(stage.module.processor->setParameterSmooth(d.id, d.maximum, 64));
            CHECK(stage.module.processor->setParameter(d.id, d.minimum));
            CHECK(!stage.module.processor->setParameter(d.id, d.maximum + 1));
            CHECK(stage.module.processor->setParameterSmooth(d.id, d.maximum, 64));
        }
        stage.module.processor->process({&ip, 1}, {&op, 1}, 4097);
        stage.module.processor->reset();
        stage.module.processor->process({&ip, 1}, {&op, 1}, 4097);
        allocations = allocationCount; deallocations = deallocationCount;
    }
    CHECK(allocations == 0 && deallocations == 0);
    for (const float v : ol) CHECK(std::isfinite(v));
}

// The head's output carries no DC, even with full Bias, Master, feedback and Depth (asymmetric
// clipping shapes the wave; the output transformer passes no DC).
BESSEL_TEST(head_output_has_no_dc, "effects") {
    for (const char *type : headTypes)
        for (const float bias : {-100.f, 100.f}) {
            const auto y = headRun(type, sine(110, 48000, 96000, .5f),
                                   {set("bias", bias), set("master", 10), set("feedback", 100), set("depth", 10)});
            double mean = 0;
            for (std::size_t n = 48000; n < y.size(); ++n) mean += y[n];
            mean /= 48000;
            CHECK(std::abs(mean) < rms(y, 48000, 48000) * .01);
        }
}

// The power switch where the two paths differ most (high gain, full Bias and Master), sent as
// the control runtime sends a switch (no smoothing): it still crossfades.
BESSEL_TEST(head_power_switch_crossfades, "effects") {
    for (const char *type : headTypes) {
        Rendered r(type);
        std::vector<float> x(9600);
        for (std::size_t n = 0; n < x.size(); ++n) x[n] = .5f * static_cast<float>(std::cos(2 * std::numbers::pi * 110 * double(n) / 48000));
        r.run({x}, {set("bias", 100), set("master", 10)});
        const auto on = r.run({x})[0];
        const auto off = r.run({x}, {set("power", 0)})[0];
        const auto settledOff = r.run({x})[0];
        float baseline = 0, step = std::abs(off[0] - on.back());
        for (std::size_t n = 1; n < x.size(); ++n) {
            baseline = std::max({baseline, std::abs(on[n] - on[n - 1]), std::abs(settledOff[n] - settledOff[n - 1])});
            step = std::max(step, std::abs(off[n] - off[n - 1]));
        }
        if (!(step < baseline * 2)) std::fprintf(stderr, "%s power: step %g baseline %g\n", type, step, baseline);
        CHECK(step < baseline * 2);
    }
}

// A delay knob turned while its crossfade runs (each value under 1024 frames apart, as a drag
// or automation sends them) does not click: the next crossfade waits for the current one.
BESSEL_TEST(cab_delay_moved_during_its_crossfade_does_not_click, "effects") {
    CabStage stage(1);
    stage.block = 32;
    std::vector<float> x(600);
    float baseline = 0, step = 0, previous = 0;
    std::size_t at = 0;
    const auto tone = [&](std::size_t n) { return .1f * static_cast<float>(std::cos(2 * std::numbers::pi * 220 * double(n) / 48000)); };
    for (int round = 0; round < 30; ++round) {
        for (std::size_t n = 0; n < x.size(); ++n) x[n] = tone(at + n);
        const auto y = stage.run({x}, round >= 5 ? std::vector<std::pair<const char *, float>>{{"a_delay", float(round % 20 + 1)}}
                                                 : std::vector<std::pair<const char *, float>>{}, 0)[0];
        for (std::size_t n = 0; n < y.size(); ++n) {
            if (at + n > 0) step = std::max(step, std::abs(y[n] - previous));
            if (at + n > 0) baseline = std::max(baseline, std::abs(x[n] - (n ? x[n - 1] : tone(at - 1))));
            previous = y[n];
        }
        at += x.size();
    }
    if (!(step < baseline * 3)) std::fprintf(stderr, "cab delay drag: step %g baseline %g\n", step, baseline);
    CHECK(step < baseline * 3);
}

// Spec 03, dual pickup: the same response on both microphones at equal level, B 1 ms later:
// the first cancellation at 500 Hz, +6 dB at 1 kHz. B inverted with no delay cancels A. Single
// (the default) leaves B silent: with a B file and every default the sound is A's exactly.
BESSEL_TEST(cab_dual_microphones_combine_as_the_spec_says, "effects") {
    const std::vector<std::pair<const char *, float>> equal{{"mode", 1}, {"b_level", 0}};
    auto delayed = equal; delayed.push_back({"b_delay", 1});
    CHECK(CabStage(1, true).gain(500, delayed) < -40);
    CHECK_NEAR(CabStage(1, true).gain(1000, delayed), 6.02, .05);
    auto inverted = equal; inverted.push_back({"b_polarity", 1});
    CHECK(CabStage(1, true).gain(300, inverted) < -60);
    CHECK_NEAR(CabStage(1, true).gain(300, equal), 6.02, .01);
    CHECK_NEAR(CabStage(1, true).gain(300, {{"mode", 1}}), db(1 + std::pow(10, -6.0 / 20)), .01); // B at its -6 dB.
    CabStage single(2, true);
    const auto definitions = effectParameters("cab.ir");
    std::vector<std::pair<const char *, float>> defaults;
    for (const auto &d : definitions) if (d.id != "bypass") defaults.push_back({d.id.c_str(), d.defaultValue});
    const auto left = sine(220, 48000, 4800, .5f), right = sine(330, 48000, 4800, .4f);
    const auto y = single.run({left, right}, defaults);
    CHECK(y[0] == left && y[1] == right);
    // Microphone B pans on its own: hard left, the right side has only A.
    auto panned = equal; panned.push_back({"b_pan", -100});
    const auto tone = sine(220, 48000, 4800, .1f);
    const auto stereo = CabStage(2, true).run({tone, tone}, panned, 0);
    CHECK_NEAR(stereo[0][1000], 2 * tone[1000], 1e-6);
    CHECK_NEAR(stereo[1][1000], tone[1000], 1e-6);
}
// Single <-> Dual, B's polarity and B's delay, sent with the runtime's own smoothing (none for
// these), there and back, runs joined, both channels: no step larger than the settled ones.
BESSEL_TEST(cab_dual_changes_do_not_click, "effects") {
    for (auto [id, value] : std::vector<std::pair<const char *, float>>{{"mode", 1}, {"b_polarity", 1}, {"b_delay", 12}}) {
        CabStage stage(2, true);
        stage.block = 32;
        std::vector<float> x(9600);
        for (std::size_t n = 0; n < x.size(); ++n) x[n] = .1f * static_cast<float>(std::cos(2 * std::numbers::pi * 220 * double(n) / 48000));
        const bool modeChange = std::string_view{id} == "mode";
        const auto heard = stage.run({x, x}, modeChange ? std::vector<std::pair<const char *, float>>{{"b_level", 0}}
                                                        : std::vector<std::pair<const char *, float>>{{"mode", 1}, {"b_level", 0}});
        const auto settled = stage.run({x, x});
        const auto there = stage.run({x, x}, {{id, value}}, 0);
        const auto rest = stage.run({x, x});
        const auto back = stage.run({x, x}, {{id, 0}}, 0);
        float baseline = 0;
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t n = 1; n < x.size(); ++n)
                baseline = std::max({baseline, std::abs(settled[c][n] - settled[c][n - 1]), std::abs(rest[c][n] - rest[c][n - 1]),
                                     std::abs(x[n] - x[n - 1])});
        for (std::size_t c = 0; c < 2; ++c)
            for (const auto &[y, previous] : std::array<std::pair<const std::vector<float> *, float>, 2>{
                     {{&there[c], settled[c].back()}, {&back[c], rest[c].back()}}}) {
                float step = std::abs((*y)[0] - previous);
                for (std::size_t n = 1; n < x.size(); ++n) step = std::max(step, std::abs((*y)[n] - (*y)[n - 1]));
                if (!(step < baseline * 3)) std::fprintf(stderr, "cab dual %s ch %zu: step %g baseline %g\n", id, c, step, baseline);
                CHECK(step < baseline * 3);
            }
        (void)heard;
    }
}

// ---------------------------------------------------------------- routing.crossover (06)
namespace {
struct Split {
    ModuleDefinition module = makeBuiltinRegistry().create(NodeSpec{"x", "routing.crossover", 1}, {48000, 128, 2});
    std::uint32_t block{128};
    std::array<std::vector<float>, 2> run(const std::vector<float> &x, std::vector<std::pair<const char *, float>> set = {},
                                          std::uint32_t frames = 0) {
        for (auto [id, v] : set) CHECK(module.processor->setParameterSmooth(id, v, frames));
        std::array<std::vector<float>, 2> y{std::vector<float>(x.size()), std::vector<float>(x.size())};
        for (std::size_t at = 0; at < x.size(); at += block) {
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, x.size() - at));
            const float *in[1]{x.data() + at};
            float *low[1]{y[0].data() + at}, *high[1]{y[1].data() + at};
            const ConstAudioPort ip{std::span<const float *const>(in, 1)};
            const std::array<AudioPort, 2> op{AudioPort{std::span<float *const>(low, 1)}, AudioPort{std::span<float *const>(high, 1)}};
            module.processor->process({&ip, 1}, op, n);
        }
        return y;
    }
};
// Gains (dB) of low, high and their sum for a steady tone.
std::array<double, 3> splitGains(double hz, std::vector<std::pair<const char *, float>> set) {
    Split s;
    const auto x = sine(hz, 48000, 48000, .1f);
    const auto y = s.run(x, std::move(set));
    std::vector<float> sum(x.size());
    for (std::size_t n = 0; n < x.size(); ++n) sum[n] = y[0][n] + y[1][n];
    const double in = rms(x, 24000, 24000);
    return {db(rms(y[0], 24000, 24000) / in), db(rms(y[1], 24000, 24000) / in), db(rms(sum, 24000, 24000) / in)};
}
}
// Spec 06: low and high summed are flat at every slope; each is -6 dB at the crossover; one
// octave away the far side is down by about 14 / 24.6 / 48 dB (Linkwitz-Riley 2nd, 4th, 8th
// order: 1 / (1 + (f / fc)^n)); the levels are exact; the declared ports are in / low, high.
BESSEL_TEST(crossover_splits_flat_and_at_its_slope, "effects") {
    const std::array<double, 3> octave{20 * std::log10(1.0 / 5), 20 * std::log10(1.0 / 17), 20 * std::log10(1.0 / 257)};
    for (int slope = 0; slope < 3; ++slope) {
        const auto set = std::vector<std::pair<const char *, float>>{{"slope", float(slope)}, {"freq", 500}};
        for (const double hz : {50.0, 250.0, 500.0, 1000.0, 6000.0}) {
            const auto g = splitGains(hz, set);
            if (!(std::abs(g[2]) < .05)) std::fprintf(stderr, "slope %d %g Hz: low %g high %g sum %g\n", slope, hz, g[0], g[1], g[2]);
            CHECK(std::abs(g[2]) < .05);
        }
        const auto at = splitGains(500, set);
        CHECK_NEAR(at[0], -6.02, .15);
        CHECK_NEAR(at[1], -6.02, .15);
        CHECK_NEAR(splitGains(1000, set)[0], octave[slope], .6);
        CHECK_NEAR(splitGains(250, set)[1], octave[slope], .6);
    }
    CHECK_NEAR(splitGains(60, {{"low_level", -6}})[0] - splitGains(60, {})[0], -6, .01);
    CHECK_NEAR(splitGains(5000, {{"high_level", -12}})[1] - splitGains(5000, {})[1], -12, .01);
    Split s;
    CHECK(s.module.descriptor.inputs.size() == 1 && s.module.descriptor.inputs[0].id == "in");
    CHECK(s.module.descriptor.outputs.size() == 2 && s.module.descriptor.outputs[0].id == "low" &&
          s.module.descriptor.outputs[1].id == "high");
}
// Bypassed, "low" carries the input and "high" nothing (so a rig summing them is unchanged).
// A crossover jump and a slope change (as the runtime sends a switch: no smoothing) do not
// click, there and back, at small blocks.
BESSEL_TEST(crossover_bypass_and_changes_do_not_click, "effects") {
    {
        Split s;
        const auto x = sine(300, 48000, 9600, .3f);
        s.run(x);
        const auto y = s.run(x, {{"bypass", 1}});
        for (std::size_t n = 4800; n < x.size(); ++n) { CHECK(y[0][n] == x[n]); CHECK(y[1][n] == 0); }
        // The change fades (over bypassFrames): half way, high is still part there.
        float early = 0;
        for (std::size_t n = 0; n < 16; ++n) early = std::max(early, std::abs(y[1][n]));
        CHECK(early > 0);
    }
    for (auto [id, a, b] : std::vector<std::tuple<const char *, float, float>>{{"freq", 8000, 40}, {"freq", 40, 8000},
                                                                               {"slope", 0, 2}, {"slope", 2, 0}}) {
        Split s;
        s.block = 32;
        std::vector<float> x(9600);
        for (std::size_t n = 0; n < x.size(); ++n) x[n] = .3f * static_cast<float>(std::cos(2 * std::numbers::pi * 400 * double(n) / 48000));
        s.run(x, {{id, a}});
        const auto settled = s.run(x);
        const auto changed = s.run(x, {{id, b}});
        const auto after = s.run(x);
        for (std::size_t o = 0; o < 2; ++o) {
            float baseline = 0, step = std::abs(changed[o][0] - settled[o].back()), peak = 0, level = 0;
            for (std::size_t n = 1; n < x.size(); ++n) {
                baseline = std::max({baseline, std::abs(settled[o][n] - settled[o][n - 1]), std::abs(after[o][n] - after[o][n - 1])});
                step = std::max(step, std::abs(changed[o][n] - changed[o][n - 1]));
                peak = std::max(peak, std::abs(changed[o][n]));
                level = std::max({level, std::abs(settled[o][n]), std::abs(after[o][n])});
            }
            if (!(step < baseline * 3 + 1e-4f && peak < level * 1.5f + 1e-3f))
                std::fprintf(stderr, "crossover %s %g->%g out %zu: step %g baseline %g peak %g level %g\n", id, a, b, o, step, baseline, peak, level);
            CHECK(step < baseline * 3 + 1e-4f && peak < level * 1.5f + 1e-3f);
        }
    }
}

// ---------------------------------------------------------------- routing.mixer (19), routing.multiplexer (21)
namespace {
// A routing module with inputs a-d at the node's width.
struct Router {
    ModuleDefinition module;
    std::size_t channels;
    Router(const char *type, std::uint32_t c = 1) : module(makeBuiltinRegistry().create(NodeSpec{"r", type, c}, {48000, 128, 2})), channels(c) {}
    // inputs[i][c]: input port i, channel c (missing ports are not passed, as with no cable).
    std::vector<std::vector<float>> run(const std::vector<std::vector<std::vector<float>>> &inputs,
                                        std::vector<std::pair<const char *, float>> set = {}, std::uint32_t frames = 0,
                                        std::uint32_t block = 128) {
        for (auto [id, v] : set) CHECK(module.processor->setParameterSmooth(id, v, frames));
        const auto length = inputs[0][0].size();
        std::vector<std::vector<float>> y(channels, std::vector<float>(length));
        for (std::size_t at = 0; at < length; at += block) {
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, length - at));
            std::array<std::array<const float *, 2>, 4> in{};
            std::vector<ConstAudioPort> ports;
            for (std::size_t i = 0; i < inputs.size(); ++i) {
                for (std::size_t c = 0; c < channels; ++c) in[i][c] = inputs[i][c].data() + at;
                ports.push_back(ConstAudioPort{std::span<const float *const>(in[i].data(), channels)});
            }
            std::array<float *, 2> out{};
            for (std::size_t c = 0; c < channels; ++c) out[c] = y[c].data() + at;
            const AudioPort op{std::span<float *const>(out.data(), channels)};
            module.processor->process(ports, {&op, 1}, n);
        }
        return y;
    }
};
std::vector<std::vector<float>> mono(std::vector<float> x) { return {std::move(x)}; }
}
// Spec 19: two equal signals at 0 dB, summed in phase, are +6 dB; an input at the bottom is
// silent; an input beyond "inputs" takes no part; pan on a stereo node sends it to one side;
// the output level is exact in dB; bypassed, the inputs are summed at unity.
BESSEL_TEST(mixer_levels_pans_and_sums, "effects") {
    const auto tone = sine(440, 48000, 9600, .1f);
    const auto gainOf = [&](const std::vector<float> &y) { return db(rms(y, 4800, 4800) / rms(tone, 4800, 4800)); };
    CHECK_NEAR(gainOf(Router("routing.mixer").run({mono(tone), mono(tone)})[0]), 6.02, .01);
    CHECK_NEAR(gainOf(Router("routing.mixer").run({mono(tone), mono(tone)}, {{"b_level", mixerMuteDb}})[0]), 0, .01);
    CHECK_NEAR(gainOf(Router("routing.mixer").run({mono(tone), mono(tone)}, {{"inputs", 1}})[0]), 0, .01);
    CHECK_NEAR(gainOf(Router("routing.mixer").run({mono(tone)}, {{"level", -6}, {"a_level", -6}})[0]), -12, .01);
    const auto silent = std::vector<float>(tone.size(), 0.f);
    const auto panned = Router("routing.mixer", 2).run({{tone, tone}, {silent, silent}}, {{"a_pan", -100}});
    CHECK(rms(panned[1], 4800, 4800) == 0 && std::abs(gainOf(panned[0])) < .01);
    const auto bypassed = Router("routing.mixer").run({mono(tone), mono(tone)}, {{"bypass", 1}, {"a_level", -20}});
    CHECK_NEAR(gainOf(bypassed[0]), 6.02, .01);
}
// Spec 21: the selected input alone is heard; an input with no cable is silent; a change
// crossfades over "fade" once heard (here 50 ms: half way after 25 ms), with no step larger
// than the inputs' own; bypassed, A.
BESSEL_TEST(multiplexer_selects_and_crossfades, "effects") {
    const auto a = sine(220, 48000, 9600, .1f), b = sine(330, 48000, 9600, .2f);
    Router m("routing.multiplexer");
    auto y = m.run({mono(a), mono(b)}, {{"select", 1}});
    for (std::size_t n = 0; n < a.size(); ++n) CHECK(y[0][n] == b[n]); // Not heard yet: at once.
    y = m.run({mono(a), mono(b)}, {{"select", 2}}); // C has no cable: silence, after the fade.
    CHECK(rms(y[0], 4800, 4800) == 0);
    Router f("routing.multiplexer");
    f.run({mono(a), mono(b)}, {{"fade", 50}});
    std::vector<float> cosine(9600);
    for (std::size_t n = 0; n < cosine.size(); ++n) cosine[n] = .1f * static_cast<float>(std::cos(2 * std::numbers::pi * 220 * double(n) / 48000));
    const auto settled = f.run({mono(cosine), mono(b)});
    y = f.run({mono(cosine), mono(b)}, {{"select", 1}});
    const std::size_t half = 1200; // 25 ms.
    CHECK_NEAR(y[0][half], .5f * cosine[half] + .5f * b[half], 1e-3);
    float step = std::abs(y[0][0] - settled[0].back()), baseline = 0;
    for (std::size_t n = 1; n < y[0].size(); ++n) {
        step = std::max(step, std::abs(y[0][n] - y[0][n - 1]));
        baseline = std::max({baseline, std::abs(cosine[n] - cosine[n - 1]), std::abs(b[n] - b[n - 1])});
    }
    CHECK(step < baseline * 1.5f);
    // The selection changed again during a fade: the weights still sum to one (DC on all
    // inputs comes out at its level throughout).
    {
        Router dc("routing.multiplexer");
        const std::vector<float> one(4800, 1.f);
        dc.run({mono(one), mono(one), mono(one), mono(one)}, {{"fade", 50}});
        const auto first = dc.run({mono(std::vector<float>(1200, 1.f)), mono(std::vector<float>(1200, 1.f)),
                                   mono(std::vector<float>(1200, 1.f)), mono(std::vector<float>(1200, 1.f))}, {{"select", 1}});
        const auto second = dc.run({mono(one), mono(one), mono(one), mono(one)}, {{"select", 2}});
        for (const auto *y : {&first[0], &second[0]})
            for (const float v : *y) CHECK(std::abs(v - 1) < 1e-4f);
    }
    // On loading (nothing heard yet) a mixer takes its input count and levels at once.
    {
        Router fresh("routing.mixer");
        const std::vector<float> one(256, 1.f);
        const auto y = fresh.run({mono(one), mono(one), mono(one), mono(one)}, {{"inputs", 1}, {"a_level", -6.0206f}}, 64);
        CHECK(std::abs(y[0][0] - .5f) < 1e-4f);
    }
    Router by("routing.multiplexer");
    y = by.run({mono(a), mono(b)}, {{"select", 1}, {"bypass", 1}});
    for (std::size_t n = 4800; n < a.size(); ++n) CHECK(y[0][n] == a[n]);
}
// A choice moved by a Control Map takes equal segments of the CC: the multiplexer's four
// inputs at 0-31, 32-63, 64-95, 96-127 (spec 21).
BESSEL_TEST(control_map_moves_a_choice_in_equal_segments, "effects") {
    RigPreset p;
    p.graph = effectRig("routing.multiplexer", 1);
    p.controls.bindings = {{"map", midiCcSourceId(1, 20), {{"fx", "select"}, 0, 3, 1}, "", TakeoverPolicy::immediate}};
    auto control = compileControl(p, makeBuiltinCatalog(p));
    CHECK(control);
    control.control->activate(1, nullptr);
    std::uint64_t sequence = 0;
    const auto at = [&](int cc) {
        ControlCommand command;
        command.generation = 1;
        command.sequence = ++sequence;
        command.kind = ControlCommandKind::physical;
        command.id = midiCcSourceId(1, 20);
        command.value = static_cast<float>(cc) / 127;
        CHECK(control.control->apply(command) == ControlOutcome::applied);
        control.control->publish();
        const auto frame = control.control->snapshot();
        for (const auto &v : frame->state.parameters)
            if (v.address == ParameterAddress{"fx", "select"}) return v.effectiveValue;
        return -1.f;
    };
    CHECK(at(0) == 0 && at(31) == 0 && at(32) == 1 && at(63) == 1 && at(64) == 2 && at(95) == 2 && at(96) == 3 && at(127) == 3);
}
// Every other choice still rounds (saved projects map a source position again on restore):
// a filter type (five choices) at 60 % of a CC is the third (2), not the fourth.
BESSEL_TEST(control_map_rounds_other_choices, "effects") {
    RigPreset p;
    p.graph = effectRig("filter.basic", 1);
    p.controls.bindings = {{"map", midiCcSourceId(1, 21), {{"fx", "type"}, 0, 4, 1}, "", TakeoverPolicy::immediate}};
    auto control = compileControl(p, makeBuiltinCatalog(p));
    CHECK(control);
    control.control->activate(1, nullptr);
    ControlCommand command;
    command.generation = 1;
    command.sequence = 1;
    command.kind = ControlCommandKind::physical;
    command.id = midiCcSourceId(1, 21);
    command.value = .6f;
    CHECK(control.control->apply(command) == ControlOutcome::applied);
    control.control->publish();
    float value = -1;
    const auto frame = control.control->snapshot(); // Kept: the loop reads into it.
    for (const auto &v : frame->state.parameters)
        if (v.address == ParameterAddress{"fx", "type"}) value = v.effectiveValue;
    CHECK(value == 2);
}

// ---------------------------------------------------------------- analysis.rta (28)
// The analyser passes its input on sample for sample whatever its display settings; given a
// tap, the tap holds what it passed on, latest frames last.
BESSEL_TEST(rta_passes_audio_unchanged_and_fills_its_tap, "effects") {
    auto tap = std::make_shared<SignalTap>();
    auto module = makeRtaModule(NodeSpec{"rta", "analysis.rta", 2}, {48000, 128, 2}, tap);
    const auto left = sine(440, 48000, 1024, .3f), right = sine(660, 48000, 1024, .2f);
    std::vector<float> outLeft(1024), outRight(1024);
    for (const auto &d : effectParameters("analysis.rta"))
        if (d.id != "bypass") { CHECK(module.processor->setParameter(d.id, d.maximum)); CHECK(!module.processor->setParameter(d.id, d.maximum + 1)); }
    for (std::size_t at = 0; at < 1024; at += 128) {
        const float *in[2]{left.data() + at, right.data() + at};
        float *out[2]{outLeft.data() + at, outRight.data() + at};
        const ConstAudioPort ip{std::span<const float *const>(in, 2)};
        const AudioPort op{std::span<float *const>(out, 2)};
        module.processor->process({&ip, 1}, {&op, 1}, 128);
    }
    CHECK(outLeft == left && outRight == right);
    std::vector<float> l, r;
    CHECK(tap->read(l, r, 256) == 1024);
    for (std::size_t n = 0; n < 256; ++n) { CHECK(l[n] == left[768 + n]); CHECK(r[n] == right[768 + n]); }
    // Without a tap (the core registry) it only passes audio.
    auto plain = makeBuiltinRegistry().create(NodeSpec{"rta", "analysis.rta", 1}, {48000, 128, 1});
    CHECK(plain.descriptor.inputs.size() == 1 && plain.descriptor.outputs.size() == 1);
}

// ---------------------------------------------------------------- tool.looper (17)
namespace {
struct Loop {
    ModuleDefinition module = makeLooperModule(NodeSpec{"loop", "tool.looper", 1}, {48000, 4096, 1}, nullptr);
    std::uint32_t block{128};
    std::vector<float> run(const std::vector<float> &x) {
        std::vector<float> y(x.size());
        for (std::size_t at = 0; at < x.size(); at += block) {
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, x.size() - at));
            const float *in[1]{x.data() + at};
            float *out[1]{y.data() + at};
            const ConstAudioPort ip{std::span<const float *const>(in, 1)};
            const AudioPort op{std::span<float *const>(out, 1)};
            module.processor->process({&ip, 1}, {&op, 1}, n);
        }
        return y;
    }
    void press(const char *button) {
        CHECK(module.processor->setParameter(button, 1));
        CHECK(module.processor->setParameter(button, 0));
    }
};
std::vector<float> ramp(std::size_t n) { // A recognisable phrase: 1, 2, 3 ... / 10000.
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) x[i] = static_cast<float>(i + 1) / 10000;
    return x;
}
}
// Spec 17: record a phrase, Play closes the loop at its length and repeats it exactly (after
// the start fade); the loop and where it repeats are the same at host blocks of 1, 32, 128 and
// 4096 frames; Stop in the first pass keeps the loop, stopped (silent), and Play resumes.
BESSEL_TEST(looper_records_closes_and_repeats_exactly, "effects") {
    std::vector<std::vector<float>> results;
    for (const std::uint32_t block : {1u, 32u, 128u, 4096u}) {
        Loop l;
        l.block = block;
        l.run(std::vector<float>(64, 0.f)); // Running: buttons now act.
        l.press("record");
        l.run(ramp(1000));
        l.press("play");
        results.push_back(l.run(std::vector<float>(3000, 0.f)));
    }
    for (const auto &r : results) CHECK(r == results.front());
    const auto &y = results.front();
    for (std::size_t i = 240; i < 1000; ++i) CHECK(y[i] == ramp(1000)[i]);        // After the 5 ms fade in.
    for (std::size_t i = 0; i < 1000; ++i) CHECK(y[1000 + i] == ramp(1000)[i]);   // Second pass, exact.
    Loop s;
    s.run(std::vector<float>(64, 0.f));
    s.press("record");
    s.run(ramp(500));
    s.press("stop");
    const auto stopped = s.run(std::vector<float>(1000, 0.f));
    CHECK(energyAfter(stopped, 0) == 0);
    s.press("play");
    const auto resumed = s.run(std::vector<float>(1000, 0.f));
    CHECK(resumed[400] == ramp(500)[400]);
}
// Overdub adds a layer on the same time line; Undo takes it back (the first layer alone again,
// within a second); feedback 50 % halves the old loop each overdub pass; level in dB. The
// buttons act on 0 -> 1 only and not before the module runs (loading), so sending the same
// value again (a Scene recall) presses nothing.
BESSEL_TEST(looper_overdub_undo_feedback_and_buttons, "effects") {
    Loop l;
    l.module.processor->setParameter("record", 1); // Before it runs: a baseline, not a press.
    l.run(std::vector<float>(64, 0.f));
    CHECK(energyAfter(l.run(ramp(100)), 0) > 0); // Nothing recorded: the input passes.
    l.module.processor->setParameter("record", 1);  // The same value again: no press.
    l.module.processor->setParameter("record", 0);
    l.press("record");
    l.run(ramp(1000));
    l.press("play");
    l.run(std::vector<float>(1000, 0.f)); // One pass.
    l.press("overdub");
    l.run(std::vector<float>(1000, .5f)); // A layer of 0.5 over the whole loop.
    l.press("play");
    auto y = l.run(std::vector<float>(1000, 0.f));
    for (std::size_t i = 0; i < 1000; ++i) CHECK_NEAR(y[i], ramp(1000)[i] + .5f, 1e-6);
    l.press("undo");
    l.run(std::vector<float>(48000, 0.f)); // The restore finishes within a second.
    y = l.run(std::vector<float>(1000, 0.f));
    for (std::size_t i = 0; i < 1000; ++i) CHECK_NEAR(y[i], ramp(1000)[i], 1e-6);
    // Feedback 50 %, overdubbing silence for one pass: the loop halves.
    CHECK(l.module.processor->setParameter("feedback", 50));
    l.press("overdub");
    l.run(std::vector<float>(1000, 0.f));
    l.press("play");
    y = l.run(std::vector<float>(1000, 0.f));
    for (std::size_t i = 0; i < 1000; ++i) CHECK_NEAR(y[i], .5f * ramp(1000)[i], 1e-6);
    CHECK(l.module.processor->setParameter("level", -6.0206f));
    y = l.run(std::vector<float>(1000, 0.f));
    for (std::size_t i = 0; i < 1000; i += 37) CHECK_NEAR(y[i], .25f * ramp(1000)[i], 1e-5);
}

// ---------------------------------------------------------------- routing.send / routing.return (34)
namespace {
// in -> [nodes...] -> out, at one channel; events set parameters at the start.
std::vector<float> runRig(const RigDocument &rig, const std::vector<float> &x, std::uint32_t block,
                          std::vector<ParameterEvent> events, const ModuleRegistry &registry = makeBuiltinRegistry()) {
    Engine e;
    e.prepare({48000, 4096, 8});
    const auto errors = e.loadRig(rig, {}, registry);
    for (const auto &d : errors) std::fprintf(stderr, "runRig: %s %s %s\n", d.code.c_str(), d.nodeId.c_str(), d.message.c_str());
    CHECK(errors.empty());
    std::vector<float> y(x.size());
    for (std::size_t at = 0; at < x.size(); at += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, x.size() - at));
        const float *in[1]{x.data() + at};
        float *out[1]{y.data() + at};
        e.process({std::span<const float *const>(in, 1), std::span<float *const>(out, 1), n},
                  at == 0 ? std::span<const ParameterEvent>(events) : std::span<const ParameterEvent>{});
    }
    return y;
}
RigDocument chainOf(std::vector<std::pair<std::string, std::string>> modules) {
    auto rig = identity(1);
    std::string previous = "i";
    std::size_t at = 1;
    for (auto &[id, type] : modules) {
        auto n = node(id, "gain", 1);
        n.typeId = type;
        rig.nodes.insert(rig.nodes.begin() + static_cast<std::ptrdiff_t>(at++), n);
    }
    rig.connections.clear();
    for (auto &[id, type] : modules) { rig.connections.push_back(wire(previous, id)); previous = id; }
    rig.connections.push_back(wire(previous, "o"));
    return rig;
}
}
// Spec 34 check 3: Return before a 250 ms delay (no feedback of its own, wet only), Send after
// it, return at -12 dB: one click gives echoes 250 ms + the bus delay apart, each 12 dB down;
// with the return silent again, only the first. The output is the same at host blocks of 1,
// 32, 128 and 4096 frames.
BESSEL_TEST(send_return_feedback_loop_echoes, "effects") {
    const auto rig = chainOf({{"ret", "routing.return"}, {"mt", "delay.multitap"}, {"snd", "routing.send"}});
    std::vector<float> click(96000, 0.f);
    click[0] = 1;
    const std::vector<ParameterEvent> events{{"ret", "level", -12.0412f, 0, 0}, {"mt", "mix", 100, 0, 0},
                                             {"mt", "t1_time", 250, 0, 0},     {"mt", "t1_level", 0, 0, 0}};
    std::vector<std::vector<float>> outputs;
    for (const std::uint32_t block : {1u, 32u, 128u, 4096u}) outputs.push_back(runRig(rig, click, block, events));
    for (const auto &y : outputs) CHECK(y == outputs.front());
    const auto &y = outputs.front();
    const std::size_t delay = 12000, bus = internalBusDelayFrames;
    CHECK_NEAR(y[delay], 1, 1e-5);
    CHECK_NEAR(y[2 * delay + bus], .25f, 1e-4);
    CHECK_NEAR(y[3 * delay + 2 * bus], .0625f, 1e-4);
    float elsewhere = 0;
    for (std::size_t n = 0; n < y.size(); ++n)
        if (n != delay && n != 2 * delay + bus && n != 3 * delay + 2 * bus && n != 4 * delay + 3 * bus && n != 5 * delay + 4 * bus &&
            n != 6 * delay + 5 * bus && n != 7 * delay + 6 * bus)
            elsewhere = std::max(elsewhere, std::abs(y[n]));
    CHECK(elsewhere < 1e-5f);
    auto silent = events;
    silent[0].value = sendMuteDb;
    const auto once = runRig(rig, click, 128, silent);
    CHECK_NEAR(once[delay], 1, 1e-5);
    CHECK(energyAfter(once, delay + 1) < 1e-10);
}
// The return hears the send internalBusDelayFrames later whichever runs first; two plans from
// one registry do not hear each other's buses; a loop with gain above one stays finite.
BESSEL_TEST(send_return_order_plans_and_limits, "effects") {
    std::vector<float> x(4096);
    for (std::size_t n = 0; n < x.size(); ++n) x[n] = .1f * static_cast<float>(std::sin(.01 * double(n)));
    const std::vector<ParameterEvent> events{{"ret", "level", 0, 0, 0}, {"ret", "through", sendMuteDb, 0, 0}};
    // Send then Return in one chain.
    const auto chain = runRig(chainOf({{"snd", "routing.send"}, {"ret", "routing.return"}}), x, 128, events);
    for (std::size_t n = internalBusDelayFrames; n < x.size(); ++n) CHECK_NEAR(chain[n], x[n - internalBusDelayFrames], 1e-6);
    // Return listed (and run) before the Send, side by side: the same.
    auto side = identity(1);
    auto ret = node("ret", "gain", 1); ret.typeId = "routing.return";
    auto snd = node("snd", "gain", 1); snd.typeId = "routing.send";
    side.nodes.insert(side.nodes.begin() + 1, {ret, snd});
    side.connections = {wire("i", "ret"), wire("i", "snd"), wire("ret", "o")};
    const auto parallel = runRig(side, x, 128, events);
    for (std::size_t n = internalBusDelayFrames; n < x.size(); ++n) CHECK_NEAR(parallel[n], x[n - internalBusDelayFrames], 1e-6);
    // Two plans: one sending, the other's return hears nothing of it.
    const auto registry = makeBuiltinRegistry();
    Engine a, b;
    a.prepare({48000, 128, 8});
    b.prepare({48000, 128, 8});
    CHECK(a.loadRig(chainOf({{"snd", "routing.send"}}), {}, registry).empty());
    CHECK(b.loadRig(chainOf({{"ret", "routing.return"}}), {}, registry).empty());
    std::vector<float> outA(128), outB(128), silence(128, 0.f);
    const std::vector<ParameterEvent> open{{"ret", "level", 0, 0, 0}};
    for (int block = 0; block < 4; ++block) {
        const float *inA[1]{x.data() + block * 128}, *inB[1]{silence.data()};
        float *oa[1]{outA.data()}, *ob[1]{outB.data()};
        a.process({std::span<const float *const>(inA, 1), std::span<float *const>(oa, 1), 128}, {});
        b.process({std::span<const float *const>(inB, 1), std::span<float *const>(ob, 1), 128},
                  block == 0 ? std::span<const ParameterEvent>(open) : std::span<const ParameterEvent>{});
        for (const float v : outB) CHECK(v == 0);
    }
    // A loop that gains: Return -> +12 dB gain -> Send, return at 0 dB: limited, finite.
    auto loud = chainOf({{"ret", "routing.return"}, {"boost", "utility.gain"}, {"snd", "routing.send"}});
    for (auto &n : loud.nodes) if (n.instanceId == "boost") n.gain = 4;
    std::vector<float> kick(48000, 0.f);
    kick[0] = 1;
    const auto y = runRig(loud, kick, 128, {{"ret", "level", 0, 0, 0}});
    for (const float v : y) CHECK(std::isfinite(v) && std::abs(v) <= 4 * 4 + 4);
}

// Overdub pressed right after Undo (while the loop is being put back) starts once it is back,
// instead of being lost.
BESSEL_TEST(looper_overdub_waits_for_undo, "effects") {
    Loop l;
    l.run(std::vector<float>(64, 0.f));
    l.press("record");
    l.run(ramp(1000));
    l.press("play");
    l.press("overdub");
    l.run(std::vector<float>(1000, .5f));
    l.press("play");
    l.press("undo");
    l.press("overdub"); // While restoring.
    l.run(std::vector<float>(48000, .25f)); // Restored, then overdubbing 0.25 for the rest.
    l.press("play");
    const auto y = l.run(std::vector<float>(1000, 0.f));
    double layer = 0;
    for (std::size_t i = 0; i < 1000; ++i) layer += y[i] - ramp(1000)[i];
    CHECK(layer / 1000 > .2); // The new 0.25 layers are there (many passes at feedback 100 %).
}

// A pair change crossfades (no step); a stereo send into a mono return gives both sides; an
// engine reset leaves nothing on the buses; Stop cancels an overdub waiting for an undo.
BESSEL_TEST(send_return_pairs_mono_reset_and_overdub_cancel, "effects") {
    std::vector<float> steady(9600, .5f);
    const auto rig = chainOf({{"snd", "routing.send"}, {"ret", "routing.return"}});
    {
        Engine e;
        e.prepare({48000, 128, 8});
        CHECK(e.loadRig(rig, {}, makeBuiltinRegistry()).empty());
        std::vector<float> y(steady.size());
        const std::vector<ParameterEvent> open{{"ret", "level", 0, 0, 0}, {"ret", "through", sendMuteDb, 0, 0}};
        const std::vector<ParameterEvent> move{{"ret", "pair", 1, 0, 0}, {"snd", "pair", 1, 0, 0}};
        for (std::size_t at = 0; at < steady.size(); at += 128) {
            const float *in[1]{steady.data() + at};
            float *out[1]{y.data() + at};
            const auto events = at == 0 ? std::span<const ParameterEvent>(open)
                              : at == 4736 ? std::span<const ParameterEvent>(move) : std::span<const ParameterEvent>{};
            e.process({std::span<const float *const>(in, 1), std::span<float *const>(out, 1), 128}, events);
        }
        float step = 0;
        for (std::size_t n = 1000; n < y.size(); ++n) step = std::max(step, std::abs(y[n] - y[n - 1]));
        CHECK(step < .01f); // Moving both to pair B together: the level barely moves.
        // After a reset, the buses hold nothing from before.
        e.reset();
        std::vector<float> silence(256, 0.f), after(256);
        const float *in[1]{silence.data()};
        float *out[1]{after.data()};
        e.process({std::span<const float *const>(in, 1), std::span<float *const>(out, 1), 256}, {});
        for (const float v : after) CHECK(v == 0);
    }
    {
        // Stereo send (left 0, right 1) into a mono return: half of each side is heard.
        auto send = makeBuiltinRegistry().create(NodeSpec{"snd", "routing.send", 2}, {48000, 64, 2});
        auto ret = makeBuiltinRegistry().create(NodeSpec{"ret", "routing.return", 1}, {48000, 64, 1});
        InternalBuses buses;
        dynamic_cast<InternalBusUser &>(*send.processor).attachBuses(buses);
        dynamic_cast<InternalBusUser &>(*ret.processor).attachBuses(buses);
        CHECK(ret.processor->setParameter("level", 0));
        std::vector<float> l(64, 0.f), r(64, 1.f), ol(64), orr(64), m(64, 0.f), om(64);
        for (int block = 0; block < 3; ++block) {
            const float *si[2]{l.data(), r.data()};
            float *so[2]{ol.data(), orr.data()};
            const ConstAudioPort sip{std::span<const float *const>(si, 2)};
            const AudioPort sop{std::span<float *const>(so, 2)};
            send.processor->process({&sip, 1}, {&sop, 1}, 64);
            const float *ri[1]{m.data()};
            float *ro[1]{om.data()};
            const ConstAudioPort rip{std::span<const float *const>(ri, 1)};
            const AudioPort rop{std::span<float *const>(ro, 1)};
            ret.processor->process({&rip, 1}, {&rop, 1}, 64);
        }
        CHECK_NEAR(om[10], .5f, 1e-6);
    }
    {
        Loop l;
        l.run(std::vector<float>(64, 0.f));
        l.press("record");
        l.run(ramp(1000));
        l.press("play");
        l.press("overdub");
        l.run(std::vector<float>(1000, .5f));
        l.press("play");
        l.press("undo");
        l.press("overdub"); // Waits for the undo...
        l.press("stop");    // ...and is cancelled.
        l.press("play");
        l.run(std::vector<float>(48000, .25f));
        const auto y = l.run(std::vector<float>(1000, 0.f));
        for (std::size_t i = 0; i < 1000; ++i) CHECK_NEAR(y[i], ramp(1000)[i], 1e-6);
    }
}

// ---------------------------------------------------------------- pitch.shifter (26)
namespace {
double midiHz(int note) { return 440 * std::exp2((note - 69) / 12.0); }
std::vector<float> plucked(double hz, std::size_t frames) { // A saw-like note, as a guitar's harmonics.
    std::vector<float> x(frames);
    for (std::size_t n = 0; n < frames; ++n)
        for (int k = 1; k <= 5; ++k) x[n] += static_cast<float>(.2 / k * std::sin(2 * std::numbers::pi * k * hz * double(n) / 48000));
    return x;
}
}
// Spec 26: Fixed +12 st, all wet, A3 in: the wet note is A4. Harmony, third above in C major:
// C -> E and D -> F (from the scale, not a table); in A natural minor A -> C; a third below in C
// major, E -> C. Detune +7 cent, all wet: the note 7 cents up.
BESSEL_TEST(pitch_shifts_fixed_harmony_and_detune, "effects") {
    // As the spec checks it: what the tuner reads on the wet sound (the median of its readings
    // over the last second).
    const auto wetNote = [](std::vector<ParameterEvent> events, double inHz, double, double) {
        Rendered r("pitch.shifter");
        events.push_back(set("mix", 100));
        const auto y = r.run({plucked(inHz, 96000)}, std::move(events))[0];
        std::vector<double> readings;
        for (std::size_t end = 48000; end <= y.size(); end += 4800)
            if (const auto reading = detectPitch(std::span<const float>(y.data(), end), 48000)) readings.push_back(reading->hz);
        if (readings.empty()) return 0.0;
        std::sort(readings.begin(), readings.end());
        return readings[readings.size() / 2];
    };
    const double octave = wetNote({set("semitones", 12)}, 220, 300, 600);
    if (!(std::abs(octave - 440) < 1)) std::fprintf(stderr, "fixed +12: %g Hz\n", octave);
    CHECK(std::abs(octave - 440) < 1);
    const auto harmony = [&](int key, int scale, int interval, int inNote, int outNote) {
        const double got = wetNote({set("mode", 2), set("key", static_cast<float>(key)), set("scale", static_cast<float>(scale)),
                                    set("interval", static_cast<float>(interval))},
                                   midiHz(inNote), midiHz(outNote) * .94, midiHz(outNote) * 1.06);
        if (!(std::abs(1200 * std::log2(got / midiHz(outNote))) < 10))
            std::fprintf(stderr, "harmony %d -> %d: %g Hz (want %g)\n", inNote, outNote, got, midiHz(outNote));
        CHECK(std::abs(1200 * std::log2(got / midiHz(outNote))) < 10);
    };
    harmony(0, 0, 2, 60, 64);  // C4 -> E4.
    harmony(0, 0, 2, 62, 65);  // D4 -> F4.
    harmony(9, 1, 2, 57, 60);  // A minor: A3 -> C4.
    harmony(0, 0, -2, 64, 60); // A third below: E4 -> C4.
    const double detuned = wetNote({set("mode", 1), set("cents", 7)}, 440, 438, 446);
    CHECK(std::abs(1200 * std::log2(detuned / 440) - 7) < 1.5);
}
// A semitone jump glides (no step much larger than the signal's own); Mix 0 is the input.
BESSEL_TEST(pitch_changes_do_not_click, "effects") {
    Rendered r("pitch.shifter");
    std::vector<float> x(9600);
    for (std::size_t n = 0; n < x.size(); ++n) x[n] = .2f * static_cast<float>(std::cos(2 * std::numbers::pi * 220 * double(n) / 48000));
    r.run({x}, {set("mix", 100)});
    const auto settled = r.run({x});
    const auto jumped = r.run({x}, {set("semitones", 12)});
    float baseline = 0, step = std::abs(jumped[0][0] - settled[0].back());
    for (std::size_t n = 1; n < x.size(); ++n) {
        baseline = std::max(baseline, std::abs(settled[0][n] - settled[0][n - 1]));
        step = std::max(step, std::abs(jumped[0][n] - jumped[0][n - 1]));
    }
    CHECK(step < baseline * 4);
    Rendered dry("pitch.shifter");
    const auto y = dry.run({x}, {set("mix", 0), set("semitones", 7)})[0];
    CHECK(y == x);
}

// Detune +7 cents, all wet: after a note change the level stays steady (within 1 dB over 20 ms
// windows from 200 ms on): the two heads stay a whole number of periods apart however slowly
// they turn.
BESSEL_TEST(pitch_detune_steady_after_a_note_change, "effects") {
    Rendered r("pitch.shifter");
    r.run({plucked(220, 48000)}, {set("mode", 1), set("cents", 7), set("mix", 100)});
    const auto y = r.run({plucked(329.63, 144000)})[0];
    double low = 1e9, high = -1e9;
    for (std::size_t at = 9600; at + 960 <= y.size(); at += 960) {
        const double level = db(rms(y, at, 960));
        low = std::min(low, level);
        high = std::max(high, level);
    }
    if (!(high - low < 1)) std::fprintf(stderr, "detune flutter: %g dB\n", high - low);
    CHECK(high - low < 1);
}

// While the window glides to a new note's period, the pitch stays put: detune +7 cents on a
// sine, 220 Hz then 329.63 Hz; over 20 ms windows of the first 300 ms after the change (once
// the zero crossings are the new note's), the wet frequency from its zero crossings stays
// within 10 cents of the input's plus 7.
BESSEL_TEST(pitch_detune_in_tune_while_the_window_glides, "effects") {
    Rendered r("pitch.shifter");
    r.run({sine(220, 48000, 48000, .2f)}, {set("mode", 1), set("cents", 7), set("mix", 100)});
    std::vector<float> x(14400);
    for (std::size_t n = 0; n < x.size(); ++n) x[n] = .2f * static_cast<float>(std::sin(2 * std::numbers::pi * 329.63 * double(n) / 48000));
    const auto y = r.run({x})[0];
    const double want = 329.63 * std::exp2(7 / 1200.0);
    double worst = 0;
    for (std::size_t at = 2400; at + 960 <= y.size(); at += 480) {
        std::vector<double> crossings;
        for (std::size_t n = at + 1; n < at + 960; ++n)
            if (y[n - 1] < 0 && y[n] >= 0) crossings.push_back(static_cast<double>(n - 1) + y[n - 1] / (y[n - 1] - y[n]));
        if (crossings.size() < 3) continue;
        const double hz = 48000 * static_cast<double>(crossings.size() - 1) / (crossings.back() - crossings.front());
        worst = std::max(worst, std::abs(1200 * std::log2(hz / want)));
    }
    if (!(worst < 10)) std::fprintf(stderr, "detune while gliding: %g cents off\n", worst);
    CHECK(worst < 10);
}

// ---------------------------------------------------------------- pitch.synth (35)
namespace {
double tunerHz(const std::vector<float> &y, std::size_t from, std::size_t to) {
    std::vector<double> readings;
    for (std::size_t end = from + 9600; end <= to; end += 2400)
        if (const auto r = detectPitch(std::span<const float>(y.data() + from, end - from), 48000)) readings.push_back(r->hz);
    if (readings.empty()) return 0;
    std::sort(readings.begin(), readings.end());
    return readings[readings.size() / 2];
}
}
// Spec 35: Fixed mode at its base (110 Hz), voice 1 a sine: the wet note is the base, +12 st
// an octave up; a second voice an octave down adds its note; a voice level in dB. Track mode,
// spec check 1: a sine voice at +12 st, A2 in, the wet note is A3. When the input stops the
// voices release and fall silent (holding their pitch).
BESSEL_TEST(synth_fixed_track_voices_and_release, "effects") {
    const auto input = plucked(110, 96000); // A2.
    const auto wet = [&](std::vector<ParameterEvent> events, const std::vector<float> &x) {
        Rendered r("pitch.synth");
        events.push_back(set("mix", 100));
        events.push_back(set("v1_wave", 0));
        return r.run({x}, std::move(events))[0];
    };
    auto y = wet({set("source", 1), set("fixed_hz", 110)}, input);
    CHECK(std::abs(1200 * std::log2(tunerHz(y, 48000, 96000) / 110)) < 3);
    y = wet({set("source", 1), set("fixed_hz", 110), set("v1_interval", 12)}, input);
    CHECK(std::abs(1200 * std::log2(tunerHz(y, 48000, 96000) / 220)) < 3);
    y = wet({set("source", 1), set("fixed_hz", 220), set("v2_wave", 0), set("v2_interval", -12), set("v2_level", -6)}, input);
    CHECK(goertzel(y, 48000, 96000, 110) > goertzel(y, 48000, 96000, 150) * 100); // The octave below is there.
    const auto loud = wet({set("source", 1), set("v1_level", 0)}, input), quiet = wet({set("source", 1), set("v1_level", -12)}, input);
    CHECK_NEAR(db(rms(quiet, 48000, 48000) / rms(loud, 48000, 48000)), -12, .05);
    // Track: A2 in, a sine voice at +12, the wet note is A3 (220 Hz).
    y = wet({set("v1_interval", 12)}, input);
    CHECK(std::abs(1200 * std::log2(tunerHz(y, 48000, 96000) / 220)) < 5);
    // The input stops: the voices fall at the release (a time constant, 120 ms) and are silent
    // a second or so later.
    auto x = input;
    x.resize(144000, 0.f);
    std::fill(x.begin() + 48000, x.end(), 0.f);
    y = wet({set("source", 1)}, x);
    CHECK(rms(y, 48000 - 4800, 2400) > 1e-3);
    CHECK(rms(y, 48000 + 72000, 4800) < 1e-5); // 1.5 s on (the release is a time constant).
    // A shorter release ends sooner.
    const auto shortTail = wet({set("source", 1), set("release", 5)}, x), longTail = wet({set("source", 1), set("release", 2000)}, x);
    CHECK(rms(longTail, 48000 + 19200, 2400) > rms(shortTail, 48000 + 19200, 2400) * 10);
}
// An interval jump glides and a waveform change crossfades (phase continuous: no step much
// larger than the tone's own); the runs are not whole periods long, so a phase reset shows.
BESSEL_TEST(synth_changes_do_not_click, "effects") {
    Rendered r("pitch.synth");
    std::vector<float> x(47989, .2f);
    r.run({x}, {set("source", 1), set("fixed_hz", 220), set("v1_wave", 0), set("v1_level", 0), set("mix", 100)});
    const auto settled = r.run({x});
    const auto jumped = r.run({x}, {set("v1_interval", 7)});
    float baseline = 0, step = std::abs(jumped[0][0] - settled[0].back());
    for (std::size_t n = 1; n < x.size(); ++n) {
        baseline = std::max(baseline, std::abs(settled[0][n] - settled[0][n - 1]));
        step = std::max(step, std::abs(jumped[0][n] - jumped[0][n - 1]));
    }
    CHECK(step < baseline * 2);
    const auto waved = r.run({x}, {set("v1_wave", 1)});
    step = std::abs(waved[0][0] - jumped[0].back());
    for (std::size_t n = 1; n < x.size(); ++n) step = std::max(step, std::abs(waved[0][n] - waved[0][n - 1]));
    if (!(step < baseline * 2)) std::fprintf(stderr, "synth wave change: step %g baseline %g first %g\n", step, baseline, std::abs(waved[0][0] - jumped[0].back()));
    CHECK(step < baseline * 2);
}
// A waveform change crossfades over 10 ms at any rate: against the same synth already on the
// new waveform, the difference ends about 10 ms after the change (48 and 96 kHz).
BESSEL_TEST(synth_wave_fade_lasts_10_ms_at_any_rate, "effects") {
    for (const double rate : {48000.0, 96000.0}) {
        const auto frames = static_cast<std::size_t>(rate / 10);
        const std::vector<float> x(frames, .2f);
        const std::vector<ParameterEvent> setup{set("source", 1), set("fixed_hz", 220), set("v1_wave", 0), set("v1_level", 0), set("mix", 100)};
        Rendered changed("pitch.synth", 1, rate), square("pitch.synth", 1, rate);
        changed.run({x}, setup);
        auto squareSetup = setup;
        squareSetup.push_back(set("v1_wave", 3));
        square.run({x}, squareSetup);
        const auto a = changed.run({x}, {set("v1_wave", 3)})[0], b = square.run({x})[0];
        std::size_t last = 0;
        for (std::size_t n = 0; n < frames; ++n) if (std::abs(a[n] - b[n]) > 1e-4f) last = n;
        const double ms = 1000.0 * static_cast<double>(last) / rate;
        if (!(ms > 8 && ms < 11)) std::fprintf(stderr, "synth wave fade at %g: %g ms\n", rate, ms);
        CHECK(ms > 8 && ms < 11);
    }
}
// A short release is short in Fixed mode too (the input's level falls with it); stereo input
// out of phase still plays; the tracker is off below 8 kHz (no crash).
BESSEL_TEST(synth_short_release_stereo_and_low_rate, "effects") {
    auto x = plucked(110, 96000);
    std::fill(x.begin() + 48000, x.end(), 0.f);
    Rendered r("pitch.synth");
    const auto y = r.run({x}, {set("source", 1), set("release", 5), set("mix", 100)})[0];
    CHECK(rms(y, 48000 + 4800, 2400) < rms(y, 48000 - 2400, 2400) * 1e-3); // 100 ms on: -60 dB.
    Rendered s("pitch.synth", 2);
    auto inverted = plucked(110, 48000);
    for (auto &v : inverted) v = -v;
    const auto wide = s.run({plucked(110, 48000), inverted}, {set("source", 1), set("mix", 100)});
    CHECK(rms(wide[0], 24000, 24000) > 1e-3);
    RealtimePitchTracker slow;
    slow.prepare(4000);
    for (int n = 0; n < 8000; ++n) slow.push(.1f * static_cast<float>(std::sin(n * .3)));
    CHECK(!slow.heard());
}

// ---------------------------------------------------------------- pitch.vocoder (39)
namespace {
std::vector<float> noiseOf(std::size_t frames, std::uint32_t seed = 7, float level = .2f) {
    std::vector<float> x(frames);
    for (auto &v : x) { seed = 1664525 * seed + 1013904223; v = (static_cast<float>(seed >> 8) / 8388608.f - 1) * level; }
    return x;
}
std::vector<float> saw(double hz, std::size_t frames, float level = .2f) {
    std::vector<float> x(frames);
    for (std::size_t n = 0; n < frames; ++n) x[n] = level * static_cast<float>(2 * std::fmod(hz * double(n) / 48000, 1.0) - 1);
    return x;
}
}
// Spec 39 check 3: with both sides playing the wet sound is there; silence either side and,
// once the release is over, the wet sound is gone; with no modulator cable it is silent.
// Intent: a broad carrier (noise) shaped by a modulator in one band (1 kHz) comes out in that
// band; the output's pitch is the carrier's (saw at 110 or 165 Hz, broad modulator).
BESSEL_TEST(vocoder_bands_follow_the_modulator, "effects") {
    const std::size_t n = 48000;
    const auto carrier = saw(110, n), modulator = noiseOf(n);
    const std::vector<float> silent(n, 0.f);
    CHECK(rms(Router("pitch.vocoder").run({mono(carrier), mono(modulator)})[0], 24000, 24000) > 1e-3);
    for (const auto &[c, m] : std::vector<std::pair<const std::vector<float> *, const std::vector<float> *>>{
             {&silent, &modulator}, {&carrier, &silent}}) {
        auto cut = *m;
        auto car = *c;
        const auto y = Router("pitch.vocoder").run({mono(car), mono(cut)})[0];
        CHECK(rms(y, 24000, 24000) < 1e-6); // Mix 100 %: nothing but the vocoded sound.
    }
    CHECK(rms(Router("pitch.vocoder").run({mono(carrier)})[0], 24000, 24000) < 1e-6); // No modulator cable.
    // As the spec checks it: playing, then the modulator stops; after the release the wet
    // sound is gone (and not before: it fades over the release).
    {
        Router r("pitch.vocoder");
        auto m = noiseOf(3 * n);
        std::fill(m.begin() + static_cast<std::ptrdiff_t>(n), m.end(), 0.f);
        const auto y = r.run({mono(saw(110, 3 * n)), mono(m)})[0];
        CHECK(rms(y, n - 4800, 4800) > 1e-3);
        CHECK(rms(y, n + 480, 960) > 1e-4);    // 10 ms on: still releasing.
        CHECK(rms(y, 2 * n + 24000, 4800) < 1e-6); // 1.5 s on: gone.
    }
    // In one band: noise carrier, 1 kHz modulator.
    const auto shaped = Router("pitch.vocoder").run({mono(noiseOf(n, 3)), mono(sine(1000, 48000, n, .2f))})[0];
    const double at1k = goertzel(shaped, 24000, n, 1000), at200 = goertzel(shaped, 24000, n, 200), at5k = goertzel(shaped, 24000, n, 5000);
    CHECK(at1k > at200 * 20 && at1k > at5k * 20);
    for (const double hz : {110.0, 165.0}) {
        const auto y = Router("pitch.vocoder").run({mono(saw(hz, n)), mono(noiseOf(n, 11))})[0];
        const auto reading = detectPitch(std::span<const float>(y.data(), y.size()), 48000);
        CHECK(reading && std::abs(1200 * std::log2(reading->hz / hz)) < 10);
    }
}
// The band count changes with a crossfade (no step much larger than the output's own); mix
// 0 is the carrier.
BESSEL_TEST(vocoder_band_change_and_mix, "effects") {
    Router r("pitch.vocoder");
    const auto carrier = saw(110, 24000), modulator = sine(700, 48000, 24000, .3f);
    r.run({mono(carrier), mono(modulator)});
    const auto settled = r.run({mono(carrier), mono(modulator)});
    const auto changed = r.run({mono(carrier), mono(modulator)}, {{"bands", 2}});
    float baseline = 0, step = std::abs(changed[0][0] - settled[0].back());
    for (std::size_t i = 1; i < carrier.size(); ++i) {
        baseline = std::max(baseline, std::abs(settled[0][i] - settled[0][i - 1]));
        step = std::max(step, std::abs(changed[0][i] - changed[0][i - 1]));
    }
    CHECK(step < baseline * 2);
    const auto dry = Router("pitch.vocoder").run({mono(carrier), mono(modulator)}, {{"mix", 0}})[0];
    CHECK(dry == carrier);
}

// At its defaults (Fixed, no shift, mix 50 %) Pitch is the input exactly (no comb). Across
// guitar notes (E2-E4) and shifts of +12, +7, -5 and -12 st, the tuner reads the shifted note
// on the wet sound within 15 cents (-12 st where the note stays in the tuner's range); E2 up an
// octave has its energy at 164.8 Hz, not on sidebands.
BESSEL_TEST(pitch_shifts_guitar_notes_in_tune, "effects") {
    {
        Rendered r("pitch.shifter");
        const auto x = plucked(220, 9600);
        CHECK(r.run({x})[0] == x);
    }
    const auto wetHz = [](double inHz, float semitones) {
        Rendered r("pitch.shifter");
        const auto y = r.run({plucked(inHz, 96000)}, {set("mix", 100), set("semitones", semitones)})[0];
        std::vector<double> readings;
        for (std::size_t end = 48000; end <= y.size(); end += 4800)
            if (const auto reading = detectPitch(std::span<const float>(y.data(), end), 48000)) readings.push_back(reading->hz);
        if (readings.empty()) return 0.0;
        std::sort(readings.begin(), readings.end());
        return readings[readings.size() / 2];
    };
    for (int note = 40; note <= 64; note += 3)
        for (const float shift : {12.f, 7.f, -5.f, -12.f}) {
            if (midiHz(note) * std::exp2(shift / 12) < pitchMinimumHz * 1.05) continue;
            const double want = midiHz(note) * std::exp2(shift / 12), got = wetHz(midiHz(note), shift);
            const double off = got > 0 ? 1200 * std::log2(got / want) : 1e9;
            if (!(std::abs(off) < 15)) std::fprintf(stderr, "pitch: note %d %+g st: %g Hz (want %g)\n", note, shift, got, want);
            CHECK(std::abs(off) < 15);
        }
    Rendered e2("pitch.shifter");
    const auto y = e2.run({plucked(82.41, 96000)}, {set("mix", 100), set("semitones", 12)})[0];
    const double target = goertzel(y, 48000, 96000, 164.81);
    CHECK(target > goertzel(y, 48000, 96000, 132.5) * 10 && target > goertzel(y, 48000, 96000, 182.5) * 10);
}

// ---------------------------------------------------------------- eq.tonematch (37)
namespace {
struct Matcher {
    std::shared_ptr<ToneMatchStatus> status = std::make_shared<ToneMatchStatus>();
    ModuleDefinition module = makeToneMatchModule(NodeSpec{"match", "eq.tonematch", 1}, {48000, 128, 1}, status);
    std::vector<float> run(const std::vector<float> &local, const std::vector<float> &reference) {
        std::vector<float> y(local.size());
        for (std::size_t at = 0; at < local.size(); at += 128) {
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(128, local.size() - at));
            const float *a[1]{local.data() + at}, *b[1]{reference.data() + at};
            float *o[1]{y.data() + at};
            const std::array<ConstAudioPort, 2> in{ConstAudioPort{std::span<const float *const>(a, 1)},
                                                   ConstAudioPort{std::span<const float *const>(b, 1)}};
            const AudioPort out{std::span<float *const>(o, 1)};
            module.processor->process(in, {&out, 1}, n);
        }
        return y;
    }
    void press(const char *button) {
        CHECK(module.processor->setParameter(button, 1));
        CHECK(module.processor->setParameter(button, 0));
    }
    // Captures both sides from these signals, then returns the band energies (mean squares).
    std::pair<std::array<double, toneMatchBands>, std::array<double, toneMatchBands>> capture(const std::vector<float> &local,
                                                                                              const std::vector<float> &reference) {
        run(std::vector<float>(64, 0.f), std::vector<float>(64, 0.f));
        press("capture_ref");
        press("capture_local");
        run(local, reference);
        press("capture_ref");
        press("capture_local");
        std::array<double, toneMatchBands> ref{}, loc{};
        const auto rf = std::max<std::uint64_t>(1, status->referenceFrames.load()), lf = std::max<std::uint64_t>(1, status->localFrames.load());
        for (std::size_t k = 0; k < toneMatchBands; ++k) { ref[k] = status->reference[k].load() / rf; loc[k] = status->local[k].load() / lf; }
        return {ref, loc};
    }
    void apply(const std::array<float, toneMatchBands> &curve) {
        for (std::size_t k = 0; k < toneMatchBands; ++k) CHECK(module.processor->setParameter("c_" + std::to_string(k), curve[k]));
    }
};
std::vector<float> shelved(const std::vector<float> &x, double hz, double db) {
    Rendered r("filter.basic");
    return r.run({x}, {set("type", 4), set("freq", static_cast<float>(hz)), set("gain", static_cast<float>(db))})[0];
}
}
// At a flat curve (its default) the module passes "in" exactly. The same signal on both sides
// gives a flat curve (spec 37 self check). A reference that is the local sound through a +6 dB
// high shelf: after the curve is made and applied (limit 18 dB), the corrected local sound's
// bands match the reference's within 1 dB from 100 Hz to 10 kHz (level difference left out).
BESSEL_TEST(tone_match_flat_self_check_and_shelf_match, "effects") {
    const auto noise = noiseOf(96000, 9, .2f);
    {
        Matcher m;
        CHECK(m.run(noise, noise) == noise);
        const auto [ref, loc] = m.capture(noise, noise);
        for (const float g : toneMatchCurve(ref, loc, 0, 48000)) CHECK(std::abs(g) < .1);
    }
    Matcher m;
    const auto reference = shelved(noise, 2000, 6);
    const auto [ref, loc] = m.capture(noise, reference);
    const auto curve = toneMatchCurve(ref, loc, 0, 48000);
    CHECK(m.module.processor->setParameter("limit", 18));
    m.apply(curve);
    const auto corrected = m.run(noise, reference); // The curve is applied to "in".
    Matcher check;
    const auto [target, got] = check.capture(corrected, reference);
    double offset = 0;
    int n = 0;
    for (std::size_t k = 0; k < toneMatchBands; ++k)
        if (toneMatchCentresHz[k] >= 100 && toneMatchCentresHz[k] <= 10000) { offset += 10 * std::log10(target[k] / got[k]); ++n; }
    offset /= n;
    double worst = 0;
    for (std::size_t k = 0; k < toneMatchBands; ++k)
        if (toneMatchCentresHz[k] >= 100 && toneMatchCentresHz[k] <= 10000)
            worst = std::max(worst, std::abs(10 * std::log10(target[k] / got[k]) - offset));
    CHECK(worst < 1); // Without correcting the peaks' overlap it is about 1.4 dB.
    for (std::size_t k = 0; k < toneMatchBands; ++k) {
        if (toneMatchCentresHz[k] < 100 || toneMatchCentresHz[k] > 10000) continue;
        const double error = 10 * std::log10(target[k] / got[k]) - offset;
        if (!(std::abs(error) < 1)) std::fprintf(stderr, "tone match %g Hz: %g dB off\n", toneMatchCentresHz[k], error);
    }
}
// Smoothing: a reference with a narrow lift in one band gives different curves at one third
// of an octave and at one octave (the wider spreads it to its neighbours). The limit caps the
// applied gain and the amount scales it.
BESSEL_TEST(tone_match_smoothing_limit_and_amount, "effects") {
    std::array<double, toneMatchBands> local{}, reference{};
    for (std::size_t k = 0; k < toneMatchBands; ++k) local[k] = reference[k] = 1e-3;
    reference[17] *= 16; // 1 kHz, +12 dB.
    const auto narrow = toneMatchCurve(reference, local, 0, 48000), wide = toneMatchCurve(reference, local, 1, 48000);
    CHECK(narrow[17] > wide[17] + 3 && wide[16] > narrow[16] + 1);
    const auto gainAt = [](float limit, float amount) {
        Matcher m;
        CHECK(m.module.processor->setParameter("limit", limit));
        CHECK(m.module.processor->setParameter("amount", amount));
        CHECK(m.module.processor->setParameter("c_17", 12));
        const auto x = sine(1000, 48000, 48000, .1f);
        const auto y = m.run(x, x);
        return db(rms(y, 24000, 24000) / rms(x, 24000, 24000));
    };
    CHECK_NEAR(gainAt(18, 100), 12, .5);
    CHECK_NEAR(gainAt(6, 100), 6, .3);
    CHECK_NEAR(gainAt(6, 50), 3, .2);
}
// A curve change while playing glides, also back to 0 dB (the band's filter is not cut off
// mid-ring) and a change sent at once (no smoothing frames); so does the limit. Measured on
// the second difference, which a sine keeps small (its level times the step's angle squared)
// and a snap of the gain or of the filter's state breaks.
BESSEL_TEST(tone_match_changes_do_not_click, "effects") {
    Matcher m;
    const auto x = sine(1000, 48000, 9600, .1f); // Whole periods: the runs join seamlessly.
    const auto settled = m.run(x, x);
    float baseline = 0; // At the limit (6 dB), the largest level here: twice the input's.
    for (std::size_t n = 2; n < x.size(); ++n) baseline = std::max(baseline, 2 * std::abs(settled[n] - 2 * settled[n - 1] + settled[n - 2]));
    std::vector<float> last = settled;
    for (const auto &[id, value] : std::vector<std::pair<const char *, float>>{{"c_17", 12}, {"c_17", 0}, {"c_17", 6}, {"limit", 0}}) {
        CHECK(m.module.processor->setParameter(id, value));
        auto y = m.run(x, x);
        y.insert(y.begin(), last.end() - 2, last.end());
        float bend = 0;
        for (std::size_t n = 2; n < y.size(); ++n) bend = std::max(bend, std::abs(y[n] - 2 * y[n - 1] + y[n - 2]));
        if (!(bend < baseline * 1.5f)) std::fprintf(stderr, "tone match %s -> %g: bend %g baseline %g\n", id, value, bend, baseline);
        CHECK(bend < baseline * 1.5f);
        last.assign(y.begin() + 2, y.end());
    }
    CHECK_NEAR(db(rms(last, 4800, 4800) / rms(x, 4800, 4800)), 0, .01); // Limit 0: flat again.
}
// A module rebuilt by an edit (a new instance on the same status) goes on with the captures;
// a stereo side out of phase is captured (not cancelled).
BESSEL_TEST(tone_match_rebuild_keeps_captures_and_stereo, "effects") {
    Matcher m;
    const auto noise = noiseOf(48000, 5);
    m.run(std::vector<float>(64, 0.f), std::vector<float>(64, 0.f));
    m.press("capture_ref");
    m.run(noise, noise);
    const auto frames = m.status->referenceFrames.load();
    const double energy = m.status->reference[17].load();
    CHECK(frames > 0 && energy > 0);
    // The rebuilt module is built while the old one still plays (and captures more): it goes on
    // from where the old one stopped, read when it first runs.
    auto rebuilt = makeToneMatchModule(NodeSpec{"match", "eq.tonematch", 1}, {48000, 128, 1}, m.status);
    m.run(noise, noise);
    m.module = std::move(rebuilt);
    m.run(noise, noise);
    CHECK(m.status->capturingReference.load());
    CHECK(m.status->referenceFrames.load() == frames + 96000);
    CHECK(m.status->reference[17].load() > energy * 2.5);
    // Stopped in the old module just before the swap: the rebuilt one does not go on capturing.
    {
        auto next = makeToneMatchModule(NodeSpec{"match", "eq.tonematch", 1}, {48000, 128, 1}, m.status);
        m.press("capture_ref");
        m.run(std::vector<float>(128, 0.f), std::vector<float>(128, 0.f));
        m.module = std::move(next);
        m.run(noise, noise);
        CHECK(!m.status->capturingReference.load());
        CHECK(m.status->referenceFrames.load() == frames + 96000);
    }
    // Stereo, the reference's right channel the left inverted.
    auto status = std::make_shared<ToneMatchStatus>();
    Router r("eq.tonematch", 2);
    r.module = makeToneMatchModule(NodeSpec{"match", "eq.tonematch", 2}, {48000, 128, 2}, status);
    auto inverted = noise;
    for (auto &v : inverted) v = -v;
    r.run({{std::vector<float>(64, 0.f), std::vector<float>(64, 0.f)}, {std::vector<float>(64, 0.f), std::vector<float>(64, 0.f)}});
    r.run({{std::vector<float>(64, 0.f), std::vector<float>(64, 0.f)}, {std::vector<float>(64, 0.f), std::vector<float>(64, 0.f)}}, {{"capture_ref", 1}});
    r.run({{noise, noise}, {noise, inverted}});
    CHECK(status->referenceFrames.load() == 48064);
    CHECK_NEAR(status->reference[17].load() / energy, 1, .05); // As loud as the mono capture of the same noise.
}
// Bands with next to nothing on one side take no correction and do not move the others: a
// flat reference, and a local sound 3 dB up from 1 to 4 kHz with almost nothing (-60 dB)
// below 80 Hz and above 10 kHz: the curve is about -3 dB from 1 to 4 kHz and about 0 elsewhere.
BESSEL_TEST(tone_match_curve_ignores_empty_bands, "effects") {
    std::array<double, toneMatchBands> reference{}, local{};
    for (std::size_t k = 0; k < toneMatchBands; ++k) {
        const double hz = toneMatchCentresHz[k];
        reference[k] = 1e-3;
        local[k] = hz < 80 || hz > 10000 ? 1e-9 : hz >= 1000 && hz <= 4000 ? 2e-3 : 1e-3;
    }
    // The curve holds the peaks' gains (corrected for their overlap), so the lifted region is
    // checked on its mean and the rest away from its edges.
    const auto curve = toneMatchCurve(reference, local, 0, 48000);
    double lifted = 0;
    int n = 0;
    for (std::size_t k = 0; k < toneMatchBands; ++k) {
        const double hz = toneMatchCentresHz[k];
        if (hz < 80 || hz > 10000) CHECK(curve[k] == 0);
        else if (hz >= 1000 && hz <= 4000) { lifted += curve[k]; ++n; CHECK(curve[k] < -1); }
        else if (hz <= 500 || hz >= 8000) {
            if (!(std::abs(curve[k]) < 1)) std::fprintf(stderr, "tone match curve %g Hz: %g (want 0)\n", hz, curve[k]);
            CHECK(std::abs(curve[k]) < 1);
        }
    }
    CHECK_NEAR(lifted / n, -3, 1);
}
// A broad carrier and modulator (noise) come out within 3 dB of the carrier's level at 8, 16
// and 24 bands, and a band-count change keeps the level (20 ms windows within 3 dB).
BESSEL_TEST(vocoder_wet_level_by_band_count, "effects") {
    const std::size_t n = 48000;
    const auto carrier = noiseOf(n, 3), modulator = noiseOf(n, 11);
    for (const float bands : {0.f, 1.f, 2.f}) {
        const auto y = Router("pitch.vocoder").run({mono(carrier), mono(modulator)}, {{"bands", bands}})[0];
        const double level = db(rms(y, 24000, 24000) / rms(carrier, 24000, 24000));
        if (!(std::abs(level) < 3)) std::fprintf(stderr, "vocoder %g: %g dB\n", bands, level);
        CHECK(std::abs(level) < 3);
    }
    // A stereo modulator of unrelated noise on its two sides (the larger band level is used):
    // still within 3 dB.
    {
        const auto y = Router("pitch.vocoder", 2).run({{carrier, carrier}, {modulator, noiseOf(n, 23)}});
        const double level = db(rms(y[0], 24000, 24000) / rms(carrier, 24000, 24000));
        if (!(std::abs(level) < 3)) std::fprintf(stderr, "vocoder stereo modulator: %g dB\n", level);
        CHECK(std::abs(level) < 3);
    }
    Router r("pitch.vocoder");
    r.run({mono(carrier), mono(modulator)}, {{"bands", 0}});
    const auto settled = r.run({mono(carrier), mono(modulator)});
    const auto changed = r.run({mono(carrier), mono(modulator)}, {{"bands", 2}});
    const double before = db(rms(settled[0], 24000, 24000));
    for (std::size_t at = 0; at + 960 <= 9600; at += 960) {
        const double level = db(rms(changed[0], at, 960));
        if (!(std::abs(level - before) < 3)) std::fprintf(stderr, "vocoder change at %zu: %g dB\n", at, level - before);
        CHECK(std::abs(level - before) < 3); // The banks' outputs are not alike: the fade dips a little.
    }
}
// A band change during a fade turns the fade round (back to the bank fading out) or waits
// for it, with no step (a sine carrier, which shows one); out of phase stereo modulator
// channels do not cancel.
BESSEL_TEST(vocoder_change_during_a_fade_and_stereo_modulator, "effects") {
    const auto carrier = sine(440, 48000, 4 * 4800, .3f), modulator = noiseOf(4 * 4800, 11);
    for (const float second : {0.f, 2.f}) { // Back to 8, or on to 24 (queued).
        Router r("pitch.vocoder");
        std::size_t at = 0;
        // The next length frames of the carrier and modulator, continuing.
        const auto next = [&](std::size_t length, std::vector<std::pair<const char *, float>> set = {}) {
            const auto slice = [&](const std::vector<float> &x) {
                return std::vector<float>(x.begin() + static_cast<std::ptrdiff_t>(at), x.begin() + static_cast<std::ptrdiff_t>(at + length));
            };
            const auto y = r.run({mono(slice(carrier)), mono(slice(modulator))}, std::move(set))[0];
            at += length;
            return y;
        };
        next(4800, {{"bands", 0}});
        const auto settled = next(4800);
        float baseline = 0;
        for (std::size_t i = 1; i < settled.size(); ++i) baseline = std::max(baseline, std::abs(settled[i] - settled[i - 1]));
        auto last = settled;
        float step = 0;
        for (const auto &[bands, length] : std::vector<std::pair<float, std::size_t>>{{1, 480}, {second, 4800}}) {
            const auto y = next(length, {{"bands", bands}});
            step = std::max(step, std::abs(y[0] - last.back()));
            for (std::size_t i = 1; i < y.size(); ++i) step = std::max(step, std::abs(y[i] - y[i - 1]));
            last = y;
        }
        // The baseline: the larger of the settled sound's own steps before and after.
        const auto after = next(4320);
        for (std::size_t i = 1; i < after.size(); ++i) baseline = std::max(baseline, std::abs(after[i] - after[i - 1]));
        if (!(step < baseline * 2)) std::fprintf(stderr, "vocoder fade change to %g: step %g baseline %g\n", second, step, baseline);
        CHECK(step < baseline * 2);
        CHECK(rms(after, 2400, 1920) > 1e-3);
    }
    auto inverted = noiseOf(48000, 11);
    for (auto &v : inverted) v = -v;
    const auto y = Router("pitch.vocoder", 2).run({{noiseOf(48000, 3), noiseOf(48000, 3)}, {noiseOf(48000, 11), inverted}});
    CHECK(rms(y[0], 24000, 24000) > 1e-2);
}

// The output endpoint (OUT jacks): the defaults pass every sample unchanged; Mono puts the
// half-sum of the two channels on both jacks; Mute ramps to exactly 0 within 5 ms and back to
// exactly 1 (the plain path again). Reference values follow the intent, not the code.
BESSEL_TEST(output_endpoint_mono_and_mute, "effects") {
    const double rate = 48000;
    const auto left = sine(1000, rate, 4800, .5f), right = sine(300, rate, 4800, .25f);
    const auto out = [](std::string_view id, float value) { return ParameterEvent{"o", id, value, 0, 0}; };
    Engine plain;
    plain.prepare({rate, 128, 8});
    CHECK(plain.loadRig(identity(2), {}).empty());
    const auto same = run(plain, {left, right}, 2);
    CHECK(same[0] == left && same[1] == right);
    Engine mono;
    mono.prepare({rate, 128, 8});
    CHECK(mono.loadRig(identity(2), {}).empty());
    const std::vector<ParameterEvent> toMono{out("channel", 1)};
    const auto summed = run(mono, {left, right}, 2, toMono);
    for (std::size_t n = 0; n < left.size(); ++n) {
        CHECK_NEAR(summed[0][n], (left[n] + right[n]) / 2, 1e-6);
        CHECK(summed[1][n] == summed[0][n]);
    }
    Engine muted;
    muted.prepare({rate, 128, 8});
    CHECK(muted.loadRig(identity(2), {}).empty());
    // Muted before the first block (a preset or project loading): silent from the first sample.
    const std::vector<ParameterEvent> mute{out("mute", 1)};
    const auto loaded = run(muted, {left, right}, 2, mute);
    CHECK(std::all_of(loaded[0].begin(), loaded[0].end(), [](float v) { return v == 0; }));
    // Muted while playing: a fade of about 5 ms, then exactly 0.
    Engine playing;
    playing.prepare({rate, 128, 8});
    CHECK(playing.loadRig(identity(2), {}).empty());
    run(playing, {left, right}, 2);
    const auto quiet = run(playing, {left, right}, 2, mute);
    const auto ramp = static_cast<std::size_t>(outputMuteRampMs * 0.001 * rate);
    for (std::size_t n = ramp + 1; n < left.size(); ++n) CHECK(quiet[0][n] == 0 && quiet[1][n] == 0);
    for (std::size_t n = 1; n < ramp; ++n) CHECK(std::abs(quiet[0][n]) <= std::abs(left[n]) + 1e-7f);
    bool fading = false; // Not an instant cut: still sounding in the second half of the ramp.
    for (std::size_t n = ramp / 2; n < ramp; ++n) fading |= quiet[0][n] != 0;
    CHECK(fading);
    const std::vector<ParameterEvent> unmute{out("mute", 0)};
    run(playing, {left, right}, 2, unmute); // Back up within 5 ms.
    const auto back = run(playing, {left, right}, 2);
    CHECK(back[0] == left && back[1] == right);
    // Settings outside the choices are refused; processing allocates nothing.
    auto module = makeBuiltinRegistry().create(node("o", "output", 2), {48000, 4097, 8});
    CHECK(module.descriptor.parameters == effectParameters("utility.output"));
    CHECK(effectParameterChoices("utility.output", "channel").size() == 2 &&
          effectParameterChoices("utility.output", "mute").size() == 2);
    std::vector<float> a(4097, .3f), b(4097, -.3f), x(4097), y(4097);
    const float *inData[] = {a.data(), b.data()};
    float *outData[] = {x.data(), y.data()};
    const ConstAudioPort in{{inData, 2}};
    const AudioPort o{{outData, 2}};
    {
        AllocationProbe probe;
        CHECK(!module.processor->setParameter("mute", 2) && !module.processor->setParameter("channel", .5f));
        CHECK(module.processor->setParameter("mute", 1) && module.processor->setParameter("channel", 1));
        module.processor->process({&in, 1}, {&o, 1}, 4097);
        module.processor->reset();
    }
    CHECK(allocationCount == 0 && deallocationCount == 0);
    CHECK(x[4096] == 0 && y[4096] == 0);
}

// ---------------------------------------------------------------- catalogue drives (3B, schema 10)
namespace {
// A tone's level (dB) through a drive: a sine at hz, measured over its second half.
double driveToneAt(const char *type, double hz, std::vector<ParameterEvent> events, float amplitude) {
    return toneAt(type, hz, std::move(events), amplitude);
}
// Harmonics 2-5 against the fundamental of a tone at hz (power ratio), over the last half second.
double driveDistortion(const char *type, double hz, float amplitude, std::vector<ParameterEvent> events) {
    const auto y = headRun(type, sine(hz, 48000, 48000, amplitude), std::move(events));
    double harmonics = 0;
    for (int k = 2; k <= 5; ++k) harmonics += goertzel(y, 24000, 48000, hz * k);
    return harmonics / goertzel(y, 24000, 48000, hz);
}
std::vector<std::string> catalogueDrives() {
    std::vector<std::string> out;
    for (const auto &m : driveModels()) out.emplace_back(m.typeId);
    return out;
}
std::vector<std::string> mainIds(const std::string &type) {
    std::vector<std::string> out;
    for (const auto &d : effectParameters(type))
        if (d.id != "bypass" && !d.id.starts_with("ex_")) out.push_back(d.id);
    return out;
}
} // namespace

// Every catalogue drive runs a topology core and shows its own panel (Main), then the Expert page
// (input, low cut); a parameter ID means one thing on every drive: one range, unit and choices.
BESSEL_TEST(topology_drives_show_their_own_controls, "drives") {
    const std::map<std::string, std::vector<std::string>> panels{
        {"drive.m019", {"gain", "bass", "treble", "volume"}},
        {"drive.m080", {"boost"}},
        {"drive.m037", {"gain", "treble", "output"}},
        {"drive.m008", {"gain", "tone", "volume"}},
        {"drive.m076", {"gain", "bass_cut", "treble_cut", "volume"}},
        {"drive.m074", {"drive", "tone", "level"}},
        {"drive.m071", {"drive", "tone", "level"}},
        {"drive.m034", {"drive", "bright", "attack", "gate", "volume"}},
        {"drive.m083", {"drive", "tone", "output"}},
        {"drive.m015", {"distortion", "tone", "level"}},
        {"drive.m059", {"distortion", "filter", "volume"}},
        {"drive.m013", {"drive", "tone", "hp_lp", "volume"}},
        {"drive.m072", {"distortion", "low_peak", "high_peak", "level"}},
        {"drive.m021", {"fuzz", "volume"}},
        {"drive.m053", {"sustain", "tone", "volume"}},
        {"drive.m048", {"boost", "level"}},
        {"drive.m007", {"blend", "level", "drive", "grunt", "attack_sw", "low", "lo_mid", "hi_mid", "treble"}},
        {"drive.m045", {"drive", "blend", "presence", "bass", "treble", "level"}},
        {"drive.m075", {"drive", "saturation", "tone", "level"}},
        {"drive.m006", {"sample_rate", "bits", "mix", "level"}},
    };
    std::set<DriveCore> cores;
    std::map<std::string, ParameterDefinition> seen;
    for (const auto &type : catalogueDrives()) {
        CHECK(isTopologyDrive(type));
        cores.insert(topologyDriveCore(type));
        if (mainIds(type) != panels.at(type)) std::printf("  %s: unexpected panel\n", type.c_str());
        CHECK(mainIds(type) == panels.at(type));
        const auto params = effectParameters(type);
        CHECK(params.size() == panels.at(type).size() + 3 && params.back().id == "bypass");
        CHECK(params[params.size() - 3].id == "ex_input" && params[params.size() - 2].id == "ex_low_cut");
        for (const auto &d : params) {
            CHECK(d.minimum <= d.defaultValue && d.defaultValue <= d.maximum);
            CHECK(d.discrete == !effectParameterChoices(type, d.id).empty() || d.unit == "boolean");
            // The EQ knobs start flat (5) on every model; the twin peaks have their own IDs.
            for (const char *flat : {"bass", "treble", "low", "lo_mid", "hi_mid", "presence", "bright"})
                if (d.id == flat) CHECK(d.defaultValue == 5);
            auto [at, fresh] = seen.emplace(d.id, d);
            if (!fresh && d.id != "bypass")
                CHECK(at->second.minimum == d.minimum && at->second.maximum == d.maximum && at->second.unit == d.unit &&
                      at->second.discrete == d.discrete);
        }
    }
    CHECK(cores.size() == 8);
    for (const char *legacy : {"drive.overdrive", "drive.mid_boost", "drive.hard_clip", "drive.fuzz"}) {
        CHECK(!isTopologyDrive(legacy));
        CHECK(effectParameters(legacy)[0].id == "drive");
    }
}

// Saved schema-9 files hold every value, defaults included: all 20 catalogue drives (and a
// dropped model, opened as its kept one) saved at their schema-9 defaults open exactly as freshly
// added drives, in a preset and in a DAW state (whose readback agrees).
BESSEL_TEST(schema9_drives_saved_at_their_defaults_open_as_fresh_drives, "drives") {
    std::vector<std::pair<std::string, std::string>> nodes; // instance, saved type
    for (std::size_t i = 0; i < driveModels().size(); ++i) nodes.push_back({"d" + std::to_string(i), std::string(driveModels()[i].typeId)});
    nodes.push_back({"old", "drive.m001"}); // Dropped; opens as drive.m034.
    RigPreset p;
    p.schemaVersion = 9;
    p.graph.rigId = "r";
    ControlState readback;
    for (const auto &[instance, type] : nodes) {
        p.graph.nodes.push_back({instance, type});
        const auto *m = findDriveModel(type == "drive.m001" ? "drive.m034" : type);
        CHECK(m);
        const std::vector<std::pair<const char *, float>> all{{"drive", m->drive}, {"low_cut", 20}, {"tone", m->tone},
                                                             {"level", m->level}, {"input", 0},    {"bypass", 0}};
        for (const auto &[id, v] : all) {
            p.controls.baseValues.push_back({{instance, id}, v});
            readback.parameters.push_back({{instance, id}, v, v, std::nullopt, ControlSource::base});
        }
    }
    DawState d;
    d.schemaVersion = 9;
    d.committed = p;
    d.applied.document = p.controls;
    d.applied.state = readback;
    CHECK(migratePreset(p));
    CHECK(migrateDawState(d));
    for (const auto &n : p.graph.nodes) {
        CHECK(isTopologyDrive(n.typeId));
        for (const auto &def : effectParameters(n.typeId)) {
            if (def.id == "bypass") continue;
            float doc = def.defaultValue;
            for (const auto &v : p.controls.baseValues)
                if (v.address.instanceId == n.instanceId && v.address.parameterId == def.id) doc = v.value;
            if (doc != def.defaultValue) std::fprintf(stderr, "%s %s opens at %g, new default %g\n", n.typeId.c_str(), def.id.c_str(), doc, def.defaultValue);
            CHECK(doc == def.defaultValue);
            for (const auto &r : d.applied.state.parameters)
                if (r.address.instanceId == n.instanceId && r.address.parameterId == def.id) CHECK(r.baseValue == def.defaultValue);
        }
    }
    CHECK(p.graph.nodes.back().typeId == "drive.m034");
}

// Chosen schema-9 values follow each model's panel: Drive to its drive control, Level to its
// output, Tone only where it has a Tone knob, Low cut and Input to Expert; a value with no control
// is dropped, and a binding on it goes with it; a binding range keeps its ends.
BESSEL_TEST(schema9_drive_values_follow_their_model, "drives") {
    RigPreset p;
    p.schemaVersion = 9;
    p.graph.rigId = "r";
    p.graph.nodes = {{"loop", "drive.m074"}, {"boost", "drive.m080"}, {"crush", "drive.m006"}, {"dist", "drive.m059"}};
    p.controls.baseValues = {{{"loop", "drive"}, 8},     {{"loop", "tone"}, 30},      {{"loop", "level"}, -3},
                             {{"loop", "low_cut"}, 120}, {{"loop", "input"}, 1},      {{"boost", "drive"}, 9},
                             {{"boost", "level"}, -6}, {{"crush", "drive"}, 8},   {{"crush", "level"}, -2},
                             {{"dist", "drive"}, 2},    {{"dist", "tone"}, 80},     {{"dist", "level"}, 4}};
    p.controls.bindings = {{"a", midiCcSourceId(1, 20), {{"loop", "drive"}, 2, 9, 1}, "", TakeoverPolicy::immediate},
                           {"b", midiCcSourceId(1, 21), {{"crush", "drive"}, 0, 10, 1}, "", TakeoverPolicy::immediate},
                           {"c", midiCcSourceId(1, 22), {{"dist", "level"}, -6, 6, 1}, "", TakeoverPolicy::immediate}};
    CHECK(migratePreset(p));
    const auto value = [&](const char *instance, const char *id) -> std::optional<float> {
        for (const auto &v : p.controls.baseValues)
            if (v.address.instanceId == instance && v.address.parameterId == id) return v.value;
        return std::nullopt;
    };
    CHECK(value("loop", "drive") == 8 && value("loop", "tone") == 30 && value("loop", "level") == -3);
    CHECK(value("loop", "ex_low_cut") == 120 && value("loop", "ex_input") == 1);
    CHECK(value("boost", "boost") == 9 && !value("boost", "level")); // No output control on that panel.
    CHECK(!value("crush", "drive") && value("crush", "level") == -2);
    CHECK(value("dist", "distortion") == 2 && value("dist", "volume") == 4 && !value("dist", "tone")); // Filter is not Tone.
    CHECK(p.controls.bindings.size() == 2);
    CHECK(p.controls.bindings[0].target.address.parameterId == "drive" && p.controls.bindings[0].target.minimum == 2 &&
          p.controls.bindings[0].target.maximum == 9);
    CHECK(p.controls.bindings[1].target.address.parameterId == "volume" && p.controls.bindings[1].target.minimum == -6 &&
          p.controls.bindings[1].target.maximum == 6);
}

// The cores do what their circuits are designed to (each against another core, so a plain
// clipper would not pass): (1) the dual-gang drive is almost clean at Gain 0 where the op-amp loop
// already clips its driven part, and clips more as Gain rises; (2) the GBW-limited distortion's
// Filter darkens clockwise, where the tilt distortion's Tone brightens; (3) the cascaded fuzz's
// Tone at noon scoops the mids; (4) the input-sensitive fuzz cleans up at a low input where the
// cascaded fuzz still clips; (5) the bit crusher's rate makes images and its depth noise, each on
// its own; (6) the crossover bass preamp keeps a low note clean at full drive where the full-band
// one clips it; (7) the op-amp loop keeps the low end clean and drives above about 720 Hz;
// (8) the six-way Attack tightens the low end; the gate mutes a quiet input; (9) HP is brighter
// than LP; (10) the twin peaks lift 100 Hz and 1.2 kHz over 400 Hz.
BESSEL_TEST(topology_drives_follow_their_design, "drives") {
    // (1)
    const double gang0 = driveDistortion("drive.m037", 220, .1f, {set("gain", 0)});
    const double loop0 = driveDistortion("drive.m074", 220, .1f, {set("drive", 0)});
    std::printf("  distortion at the lowest drive: dual-gang %.2e, op-amp loop %.2e\n", gang0, loop0);
    CHECK(gang0 * 20 < loop0);
    double last = gang0;
    for (const float gain : {3.f, 6.f, 10.f}) {
        const double now = driveDistortion("drive.m037", 220, .1f, {set("gain", gain)});
        CHECK(now > last);
        last = now;
    }
    // (2) 5 kHz against 500 Hz, quiet (kept linear at the lowest drive).
    const auto tilt = [](const char *type, std::vector<ParameterEvent> e) {
        return driveToneAt(type, 5000, e, 2e-4f) - driveToneAt(type, 500, e, 2e-4f);
    };
    const double filterDark = tilt("drive.m059", {set("distortion", 0), set("filter", 10)});
    const double filterOpen = tilt("drive.m059", {set("distortion", 0), set("filter", 0)});
    const double tiltDark = tilt("drive.m015", {set("distortion", 0), set("tone", 0)});
    const double tiltOpen = tilt("drive.m015", {set("distortion", 0), set("tone", 100)});
    std::printf("  5 kHz vs 500 Hz: filter 10 %.1f, 0 %.1f dB; tone 0 %.1f, 100 %.1f dB\n", filterDark, filterOpen, tiltDark, tiltOpen);
    CHECK(filterDark < filterOpen - 12 && tiltOpen > tiltDark + 12);
    // (3) Quiet, at the lowest sustain (the stages kept linear).
    const auto cascaded = [](double hz, float tone) { return driveToneAt("drive.m053", hz, {set("sustain", 0), set("tone", tone)}, 1e-4f); };
    const double scoop = (cascaded(150, 50) + cascaded(6000, 50)) / 2 - cascaded(1000, 50);
    std::printf("  tone at noon: 1 kHz %.1f dB below 150 Hz / 6 kHz\n", scoop);
    CHECK(scoop > 3);
    CHECK(cascaded(150, 0) - cascaded(6000, 0) > 12 && cascaded(6000, 100) - cascaded(150, 100) > 12);
    // (4)
    const double fuzzLow = driveDistortion("drive.m021", 220, .005f, {}), fuzzHigh = driveDistortion("drive.m021", 220, .2f, {});
    const double cascadedLow = driveDistortion("drive.m053", 220, .005f, {});
    std::printf("  fuzz at a low / high input: %.4f / %.4f; cascaded at the low input %.4f\n", fuzzLow, fuzzHigh, cascadedLow);
    CHECK(fuzzLow * 10 < fuzzHigh && fuzzLow * 10 < cascadedLow);
    // (5) A 1 kHz tone. The rate (16 bits): its image at 3 kHz with a 4 kHz rate, none at 48 kHz.
    // The depth (48 kHz rate): 1 bit differs from 16 by a lot, 12 bits hardly.
    const auto crushed = [](float rate, float bits) {
        return headRun("drive.m006", sine(1000, 48000, 48000, .1f), {set("sample_rate", rate), set("bits", bits)});
    };
    const auto image = [](const std::vector<float> &y) {
        return 10 * std::log10(goertzel(y, 24000, 48000, 3000) / goertzel(y, 24000, 48000, 1000) + 1e-30);
    };
    const double imageLow = image(crushed(4000, 16)), imageHigh = image(crushed(48000, 16));
    const auto apart = [](const std::vector<float> &a, const std::vector<float> &b) {
        double diff = 0, power = 0;
        for (std::size_t n = 24000; n < 48000; ++n) { diff += std::pow(a[n] - b[n], 2); power += double(b[n]) * b[n]; }
        return 10 * std::log10(diff / power + 1e-30);
    };
    const auto fine = crushed(48000, 16);
    const double coarse = apart(crushed(48000, 1), fine), close = apart(crushed(48000, 12), fine);
    std::printf("  3 kHz image: rate 4 kHz %.1f dB, 48 kHz %.1f dB; 1 / 12 bits from 16: %.1f / %.1f dB\n", imageLow, imageHigh,
                coarse, close);
    CHECK(imageLow > -20 && imageHigh < -60 && coarse > -20 && close < -50);
    // (6) A 60 Hz note at full drive, everything driven.
    const double crossover = driveDistortion("drive.m007", 60, .1f, {set("drive", 10), set("blend", 100)});
    const double fullBand = driveDistortion("drive.m045", 60, .1f, {set("drive", 10), set("blend", 100)});
    std::printf("  60 Hz at full drive: crossover %.2e, full band %.2e\n", crossover, fullBand);
    CHECK(crossover * 10 < fullBand);
    // (7) Quiet: 100 Hz passes at about its level, 3 kHz is driven up.
    const double low = driveToneAt("drive.m074", 100, {set("drive", 5), set("tone", 100), set("level", 0)}, 1e-4f);
    const double high = driveToneAt("drive.m074", 3000, {set("drive", 5), set("tone", 100), set("level", 0)}, 1e-4f);
    std::printf("  op-amp loop, quiet: 3 kHz %.1f dB over 100 Hz\n", high - low);
    CHECK(high - low > 10);
    // (8)
    const double loose = driveToneAt("drive.m034", 80, {set("attack", 0), set("drive", 0)}, 1e-4f) -
                         driveToneAt("drive.m034", 1000, {set("attack", 0), set("drive", 0)}, 1e-4f);
    const double tight = driveToneAt("drive.m034", 80, {set("attack", 5), set("drive", 0)}, 1e-4f) -
                         driveToneAt("drive.m034", 1000, {set("attack", 5), set("drive", 0)}, 1e-4f);
    CHECK(tight < loose - 6);
    const double open = driveToneAt("drive.m034", 440, {set("gate", 0)}, 2e-4f), gated = driveToneAt("drive.m034", 440, {set("gate", 8)}, 2e-4f);
    std::printf("  attack 6 vs 1 at 80 Hz: %.1f dB; gate 8 on a quiet tone: %.1f dB\n", tight - loose, gated - open);
    CHECK(gated < open - 30);
    // (9) Quiet, lowest drive.
    const auto bright = [](float mode) {
        return driveToneAt("drive.m013", 6000, {set("drive", 0), set("hp_lp", mode)}, 2e-4f) -
               driveToneAt("drive.m013", 500, {set("drive", 0), set("hp_lp", mode)}, 2e-4f);
    };
    CHECK(bright(1) > bright(0) + 4);
    // (10) Quiet, lowest distortion, Low and High up.
    const auto peaks = [](double hz) {
        return driveToneAt("drive.m072", hz, {set("distortion", 0), set("low_peak", 10), set("high_peak", 10)}, 1e-4f);
    };
    CHECK(peaks(100) > peaks(400) + 10 && peaks(1200) > peaks(400) + 10);
}

// What the first review found (12-02): (1) a clean part blended with an oversampled driven part
// does not comb: quiet and at the lowest drive, the treble and the crossover region at Blend 50
// (the dual-gang drive at a low Gain) are not below both ends; (2) the bass preamps keep a low E at the level of 1 kHz when
// their driven part is out; (3) the bit crusher at its fewest bits still sounds a guitar's level.
BESSEL_TEST(topology_drives_blend_without_combing_and_keep_their_low_end, "drives") {
    for (const double hz : {100.0, 200.0, 250.0, 300.0, 400.0, 3000.0, 5000.0, 6000.0, 7000.0, 8000.0}) { // Crossover and treble.
        for (const char *type : {"drive.m007", "drive.m045"}) {
            const auto at = [&](float blend) { return driveToneAt(type, hz, {set("drive", 0), set("blend", blend)}, 1e-4f); };
            const double half = at(50), ends = std::min(at(0), at(100));
            if (!(half > ends - 3)) std::printf("  %s at %g Hz: blend 50 %.1f dB, ends %.1f dB\n", type, hz, half, ends);
            CHECK(half > ends - 3);
        }
        const auto gang = [&](float gain) { return driveToneAt("drive.m037", hz, {set("gain", gain)}, 1e-4f); };
        const double low = gang(.5f), ends = std::min(gang(0), gang(10));
        if (!(low > ends - 3)) std::printf("  dual-gang at %g Hz: gain 0.5 %.1f dB, ends %.1f dB\n", hz, low, ends);
        CHECK(low > ends - 3);
    }
    for (const char *type : {"drive.m007", "drive.m045"}) {
        const std::vector<ParameterEvent> clean{set("blend", 0)};
        const double e = driveToneAt(type, 41.2, clean, .05f), mid = driveToneAt(type, 1000, clean, .05f);
        std::printf("  %s, blend 0: 41 Hz %.2f dB from 1 kHz\n", type, e - mid);
        CHECK(std::abs(e - mid) < .5);
    }
    // The Expert low cut moved up and back while playing sounds as a fresh one (no hidden state).
    {
        Rendered moved("drive.m045");
        const auto e = sine(41.2, 48000, 48000, .05f);
        moved.run({e}, {set("blend", 0), {"fx", "ex_low_cut", 300, 0, 64}});
        moved.run({e}, {{"fx", "ex_low_cut", 20, 0, 64}});
        const auto after = moved.run({e})[0];
        const auto fresh = headRun("drive.m045", e, {set("blend", 0)});
        const double a = goertzel(after, 24000, 48000, 41.2), b = goertzel(fresh, 24000, 48000, 41.2);
        CHECK(std::abs(10 * std::log10(a / b)) < .05);
    }
    double quiet = 0;
    const auto y = headRun("drive.m006", sine(440, 48000, 24000, driveReferencePeak), {set("bits", 1)});
    for (std::size_t n = 12000; n < y.size(); ++n) quiet = std::max(quiet, double(std::abs(y[n])));
    CHECK(quiet > driveReferencePeak / 2);
}

// (1) The dual-gang drive's clean share falls with Gain: with the clipped part saturated (a loud
// 1 kHz tone, doubled), the output still grows with the input by its clean share, much less at Gain
// 10 than at 3; the op-amp loop keeps its whole clean signal at any Drive. (2) No catalogue drive
// leaves a DC offset on an uneven tone (a guitar note's halves differ: here 110 Hz with its second
// harmonic), at its defaults or with its drive control up.
BESSEL_TEST(topology_drives_keep_their_clean_share_and_no_dc, "drives") {
    const auto growth = [](const char *type, const char *id, float value) {
        const auto at = [&](float amplitude) {
            const auto y = headRun(type, sine(1000, 48000, 24000, amplitude), {set(id, value)});
            return std::sqrt(goertzel(y, 12000, 24000, 1000));
        };
        return at(.8f) / at(.4f); // 2 when wholly clean, 1 when wholly saturated.
    };
    const double gang3 = growth("drive.m037", "gain", 3), gang10 = growth("drive.m037", "gain", 10);
    const double loop3 = growth("drive.m074", "drive", 3), loop10 = growth("drive.m074", "drive", 10);
    std::printf("  output growth for a doubled loud input: dual-gang %.2f at 3, %.2f at 10; op-amp loop %.2f, %.2f\n", gang3, gang10,
                loop3, loop10);
    CHECK(gang3 - gang10 > .2 && std::abs(loop3 - loop10) < .05);
    std::vector<float> uneven(96000);
    for (std::size_t n = 0; n < uneven.size(); ++n)
        uneven[n] = .2f * static_cast<float>(std::sin(2 * std::numbers::pi * 110 * n / 48000) +
                                             .6 * std::sin(2 * std::numbers::pi * 220 * n / 48000));
    for (const auto &type : catalogueDrives())
        for (const bool driven : {false, true}) {
            std::vector<ParameterEvent> up;
            if (driven)
                for (const char *id : {"gain", "drive", "distortion", "fuzz", "sustain", "boost", "saturation"})
                    if (defaultOf(type.c_str(), id) > -1000) up.push_back(set(id, 10));
            if (driven && type == "drive.m006") up.push_back(set("bits", 1));
            const auto y = headRun(type.c_str(), uneven, up);
            double mean = 0, power = 0;
            for (std::size_t n = 48000; n < y.size(); ++n) { mean += y[n]; power += double(y[n]) * y[n]; }
            mean /= 48000;
            const double rms = std::sqrt(power / 48000);
            if (!(std::abs(mean) < .01 * rms)) std::printf("  %s%s: mean %.2e, rms %.2e\n", type.c_str(), driven ? " driven" : "", mean, rms);
            CHECK(std::abs(mean) < .01 * rms);
        }
}

// Every knob and switch of every catalogue drive, changed while it plays, does not click (as the
// editor sends them: knobs with their smoothing, switches without); switches also back. Not the
// bit crusher's Bits and Sample rate (their steps are its sound), nor a knob's way back (it
// glides the same both ways).
BESSEL_TEST(topology_drives_change_without_clicks, "drives") {
    const auto largestStep = [](const std::vector<float> &x, std::size_t from, std::size_t to) {
        float worst = 0;
        for (std::size_t n = from + 1; n < to; ++n) worst = std::max(worst, std::abs(x[n] - x[n - 1]));
        return worst;
    };
    std::size_t clicks = 0;
    for (const auto &type : catalogueDrives())
        for (const auto &d : effectParameters(type)) {
            if (d.id == "bypass") continue;
            for (const auto [from, value] : {std::pair{d.defaultValue, d.maximum}, {d.defaultValue, d.minimum},
                                              {d.maximum, d.defaultValue}, {d.minimum, d.defaultValue}}) {
                if (value == from || (from != d.defaultValue && d.smoothingFrames > 0)) continue;
                if (d.id == "bits" || d.id == "sample_rate") continue; // Steps are the crusher's sound.
                Rendered r(type);
                const auto before = r.run({sine(220, 48000, 12000, .1f)}, {{"fx", d.id, from, 0, 0}})[0];
                const auto after = r.run({sine(220, 48000, 12000, .1f)}, {{"fx", d.id, value, 0, d.smoothingFrames}})[0];
                const float baseline = std::max(largestStep(before, 6000, before.size()), largestStep(after, 6000, after.size()));
                float settled = 0, peak = 0;
                for (std::size_t n = 0; n < before.size(); ++n) settled = std::max({settled, std::abs(before[n]), n >= 6000 ? std::abs(after[n]) : 0.f});
                for (std::size_t n = 0; n < 6000; ++n) peak = std::max(peak, std::abs(after[n]));
                const bool ok = largestStep(after, 0, 6000) < baseline * 8 + 1e-4f && peak < settled * 1.5f + 1e-4f;
                if (!ok) std::fprintf(stderr, "%s %s=%g: step %g baseline %g peak %g settled %g\n", type.c_str(), d.id.c_str(), value,
                                      largestStep(after, 0, 6000), baseline, peak, settled);
                clicks += ok ? 0 : 1;
            }
        }
    CHECK(clicks == 0);
}

// After a loud burst, five seconds of silence: no catalogue drive puts out a subnormal number
// (every filter, clipping loop and gate state is flushed), on two channels; the gate open.
BESSEL_TEST(topology_drives_leave_no_subnormals_on_silence, "drives") {
    std::size_t bad = 0;
    for (const auto &type : catalogueDrives()) {
        Rendered r(type, 2);
        std::vector<float> x(48000 * 5, 0.f);
        for (std::size_t n = 0; n < 4800; ++n) x[n] = .8f * static_cast<float>(std::sin(n * .05));
        const auto y = r.run({x, x});
        bool normal = true;
        for (const auto &c : y) for (const float v : c) normal = normal && (v == 0 || std::abs(v) >= 1.17549435e-38f);
        if (!normal) std::fprintf(stderr, "%s puts out a subnormal\n", type.c_str());
        bad += normal ? 0 : 1;
    }
    CHECK(bad == 0);
}

// ---------------------------------------------------------------- focus effects (3C, schema 10)
namespace {
// Compiles a migrated document as the program does (the engine's parameter limit).
bool compiles(const RigPreset &p, std::optional<ControlFrame> restore = std::nullopt) {
    ControlLimits limits;
    limits.maxParameters = 512;
    const auto c = compileControl(p, makeBuiltinCatalog(p), limits, restore ? RigLoadMode::restoreDaw : RigLoadMode::replaceRig,
                                  std::move(restore));
    for (const auto &d : c.diagnostics) std::printf("  compile: %s\n", d.message.c_str());
    return static_cast<bool>(c);
}
// The 3C models whose controls changed (their own cores or panels).
const std::vector<std::string> &changed3C() {
    static const std::vector<std::string> types = [] {
        std::vector<std::string> out;
        for (const auto &m : presetModels()) if (isTopologyEffect(m.typeId)) out.emplace_back(m.typeId);
        for (const auto *t : {"modulation.phaser.m003", "modulation.phaser.m004", "modulation.phaser.m006",
                              "modulation.phaser.m017", "reverb.m071", "reverb.m077", "reverb.m046", "reverb.m042"})
            out.emplace_back(t);
        return out;
    }();
    return types;
}
} // namespace

// Schema-9 projects with these modules (tests/fixtures/v9-effects, written by the b9d3fdf build
// as the program saves: every value stored, defaults included; a DAW state with its readback; one
// dropped model per changed module): they open at schema 10 on each model's own controls, compile,
// and keep every Scene, binding, macro, Modifier, host slot, Channel, Stomp and Performance control
// on a parameter that still exists; chosen values follow their control; old defaults become the
// new design's.
BESSEL_TEST(schema9_effects_open_on_their_own_controls, "fxcores") {
    const auto dir = std::filesystem::path(__FILE__).parent_path().parent_path() / "fixtures" / "v9-effects";
    const auto read = [&](const char *name) {
        std::ifstream in(dir / name, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const auto preset = decodePreset(read("effects.preset"));
    if (!preset) for (const auto &x : preset.diagnostics) std::printf("  %s %s\n", x.code.c_str(), x.message.c_str());
    const auto daw = decodeDawState(read("effects.dawstate"));
    if (!daw) for (const auto &x : daw.diagnostics) std::printf("  %s %s\n", x.code.c_str(), x.message.c_str());
    CHECK(preset && preset.migrated && daw && daw.migrated);
    if (!preset || !daw) return;
    const auto &p = *preset.value;
    std::map<std::string, std::string> types;
    for (const auto &n : p.graph.nodes) types[n.instanceId] = n.typeId;
    CHECK(types["c7"] == "dynamics.compressor.m005" && types["p4"] == "modulation.phaser.m017" && types["e5"] == "delay.m011" &&
          types["r4"] == "reverb.m071");
    const auto exists = [&](const ParameterAddress &a) {
        for (const auto &d : effectParameters(types[a.instanceId])) if (d.id == a.parameterId) return true;
        return false;
    };
    const auto value = [&](const ControlDocument &c, const char *instance, const char *id) -> std::optional<float> {
        for (const auto &v : c.baseValues) if (v.address.instanceId == instance && v.address.parameterId == id) return v.value;
        return std::nullopt;
    };
    const auto at = [&](const ControlDocument &c, const char *instance, const char *id) {
        return value(c, instance, id).value_or(defaultOf(types[instance].c_str(), id));
    };
    for (const ControlDocument *c : {&p.controls, &daw.value->applied.document}) {
        for (const auto &v : c->baseValues) CHECK(exists(v.address));
        // Chosen values follow their control; dropped ones are gone.
        CHECK(at(*c, "c1", "threshold") == -24 && at(*c, "c1", "ratio") == 6);
        // (An old Makeup is not carried onto the other compressors' retuned output controls.)
        CHECK(at(*c, "c2", "output") == defaultOf("dynamics.compressor.m014", "output") && !value(*c, "c2", "attack") && !value(*c, "c2", "makeup"));
        CHECK(at(*c, "c3", "gain") == defaultOf("dynamics.compressor.m016", "gain") && !value(*c, "c3", "threshold"));
        CHECK(at(*c, "c4", "release") == 600 && at(*c, "c5", "output") == defaultOf("dynamics.compressor.m009", "output"));
        CHECK(at(*c, "c6", "level") == defaultOf("dynamics.compressor.m019", "level"));
        CHECK(!value(*c, "c7", "ratio"));
        CHECK(at(*c, "t1", "rate") == 4.5f && at(*c, "t1", "depth") == 70 && !value(*c, "t1", "mode") && !value(*c, "t1", "phase"));
        CHECK(at(*c, "t2", "waveform") == 1);
        CHECK(std::abs(at(*c, "p1", "speed") - .8f) < 1e-6f && at(*c, "p1", "ex_mix") == 60 && !value(*c, "p1", "stages"));
        CHECK(at(*c, "p2", "speed") == 2 && at(*c, "p2", "intensity") == 70 && !value(*c, "p4", "feedback"));
        CHECK(at(*c, "e1", "feedback") == 45 && at(*c, "e2", "time") == 420 && at(*c, "e5", "high_cut") == 3000);
        CHECK(at(*c, "r1", "decay") == 2.5f && at(*c, "r1", "ex_predelay") == 8 && !value(*c, "r2", "early"));
        CHECK(at(*c, "r3", "mix") == 30 && at(*c, "r4", "ex_low_cut") == 200);
        // Saved at the old defaults: the new design's defaults (the FET's output, the vibe's mode).
        CHECK(at(*c, "c2", "input") == defaultOf("dynamics.compressor.m014", "input"));
        CHECK(at(*c, "c5", "sensitivity") == defaultOf("dynamics.compressor.m009", "sensitivity"));
        CHECK(at(*c, "p2", "mode") == 0 && at(*c, "r1", "dwell") == defaultOf("reverb.m077", "dwell"));
        // Every owner on a parameter that exists.
        for (const auto &s : c->scenes) {
            for (const auto &v : s.values) CHECK(exists(v.address));
            for (const auto &b : s.bindings) if (!b.target.address.parameterId.empty()) CHECK(exists(b.target.address));
        }
        for (const auto &b : c->bindings) if (b.macroId.empty()) CHECK(exists(b.target.address));
        for (const auto &m : c->macros) for (const auto &t : m.targets) CHECK(exists(t.address));
        for (const auto &m : c->modifiers) for (const auto &t : m.targets) CHECK(exists(t.address));
        for (const auto &h : c->hostSlots) if (h.targetValid) CHECK(exists(h.address));
        for (const auto &ch : c->channels) for (const auto &l : ch.values) for (const auto &v : l) CHECK(exists(v.address));
        for (const auto &pc : c->performance) CHECK(exists(pc.address));
        // Renamed owners kept: the MIDI map on the one-knob phaser's rate is on its Speed, its range kept.
        bool speedMap = false;
        for (const auto &b : c->bindings)
            if (b.target.address == ParameterAddress{"p1", "speed"}) speedMap = std::abs(b.target.minimum - .2f) < 1e-6f && b.target.maximum == 3;
        CHECK(speedMap);
        bool exMix = false, exPredelay = false, dropped = false;
        for (const auto &h : c->hostSlots) {
            exMix = exMix || (h.slot == 2 && h.targetValid && h.address == ParameterAddress{"p1", "ex_mix"});
            exPredelay = exPredelay || (h.slot == 3 && h.targetValid && h.address == ParameterAddress{"r1", "ex_predelay"});
            dropped = dropped || (h.slot == 1 && !h.targetValid);
        }
        CHECK(exMix && exPredelay && dropped);
        bool intensity = false;
        for (const auto &m : c->modifiers) for (const auto &t : m.targets) intensity = intensity || t.address == ParameterAddress{"p2", "intensity"};
        CHECK(intensity);
    }
    // The DAW state's readback agrees with its document.
    for (const auto &r : daw.value->applied.state.parameters) {
        CHECK(exists(r.address));
        if (const auto v = value(daw.value->applied.document, r.address.instanceId.c_str(), r.address.parameterId.c_str()))
            CHECK(r.baseValue == *v);
    }
    // Both compile, the DAW state restored from its frame.
    CHECK(compiles(p));
    CHECK(compiles(daw.value->committed, daw.value->applied));
}

// Every changed model (and a dropped ID of each changed module) saved at its schema-9 defaults
// opens exactly as a freshly added one, in a preset and a DAW state (whose readback agrees), and
// the migrated document compiles.
BESSEL_TEST(schema9_effects_saved_at_their_defaults_open_as_fresh, "fxcores") {
    std::vector<std::pair<std::string, std::string>> nodes; // instance, saved type
    for (std::size_t i = 0; i < changed3C().size(); ++i) nodes.push_back({"x" + std::to_string(i), changed3C()[i]});
    for (const auto &r : retiredEffectModels())
        if (std::find(changed3C().begin(), changed3C().end(), std::string(r.replacement)) != changed3C().end())
            nodes.push_back({"old" + std::to_string(nodes.size()), std::string(r.typeId)});
    RigPreset p;
    p.schemaVersion = 9;
    p.graph.rigId = "r";
    ControlState readback;
    for (const auto &[instance, type] : nodes) {
        p.graph.nodes.push_back({instance, type});
        const std::string kept = retiredModelReplacement(type).empty() ? type : std::string(retiredModelReplacement(type));
        // The schema-9 parameters and defaults: the base module's, with the model's own settings.
        std::vector<std::pair<std::string, float>> all;
        if (const auto *m = findPresetModel(kept)) {
            const std::string_view base = m->base;
            if (base == "dynamics.compressor") all = {{"threshold", -18}, {"ratio", 3}, {"attack", 20}, {"release", 100}, {"makeup", 0}};
            else all = {{"mode", 0}, {"rate", 4}, {"waveform", 0}, {"depth", 50}, {"phase", 0}};
            for (const auto &v : m->values) for (auto &a : all) if (a.first == v.id) a.second = v.value;
        } else if (const auto *ph = findPhaserModel(kept))
            all = {{"stages", ph->stages}, {"rate", ph->rate}, {"centre", ph->centre}, {"depth", ph->depth}, {"feedback", ph->feedback}, {"mix", ph->mix}};
        else if (const auto *rv = findReverbModel(kept))
            all = {{"predelay", rv->predelay}, {"decay", rv->decay}, {"damping", rv->damping}, {"early", rv->early}, {"low_cut", rv->lowCut}, {"mix", rv->mix}};
        all.push_back({"bypass", 0});
        for (const auto &[id, v] : all) {
            p.controls.baseValues.push_back({{instance, id}, v});
            readback.parameters.push_back({{instance, id}, v, v, std::nullopt, ControlSource::base});
        }
    }
    DawState d;
    d.schemaVersion = 9;
    d.committed = p;
    d.applied.document = p.controls;
    d.applied.state = readback;
    CHECK(migratePreset(p));
    CHECK(migrateDawState(d));
    for (const auto &n : p.graph.nodes)
        for (const auto &def : effectParameters(n.typeId)) {
            if (def.id == "bypass") continue;
            float doc = def.defaultValue;
            for (const auto &v : p.controls.baseValues)
                if (v.address.instanceId == n.instanceId && v.address.parameterId == def.id) doc = v.value;
            if (doc != def.defaultValue) std::fprintf(stderr, "%s %s opens at %g, new default %g\n", n.typeId.c_str(), def.id.c_str(), doc, def.defaultValue);
            CHECK(doc == def.defaultValue);
            for (const auto &r : d.applied.state.parameters)
                if (r.address.instanceId == n.instanceId && r.address.parameterId == def.id) CHECK(r.baseValue == def.defaultValue);
        }
    CHECK(compiles(p));
}

// The changed models show their own panels: a parameter ID means one thing within the compressors
// and within the tremolos (one range and unit), the FET's attack, release and ratio are its own IDs.
BESSEL_TEST(topology_effects_show_their_own_controls, "fxcores") {
    const auto ids = [](const char *type) {
        std::vector<std::string> out;
        for (const auto &d : effectParameters(type)) if (d.id != "bypass") out.push_back(d.id);
        return out;
    };
    CHECK((ids("dynamics.compressor.m016") == std::vector<std::string>{"peak_reduction", "gain"}));
    CHECK((ids("dynamics.compressor.m014") == std::vector<std::string>{"input", "output", "fet_attack", "fet_release", "fet_ratio"}));
    CHECK((ids("dynamics.compressor.m009") == std::vector<std::string>{"sensitivity", "output"}));
    CHECK((ids("dynamics.compressor.m019") == std::vector<std::string>{"level"}));
    CHECK((ids("dynamics.compressor.m001") == std::vector<std::string>{"threshold", "ratio", "attack", "release", "makeup", "knee"}));
    CHECK((ids("modulation.phaser.m004") == std::vector<std::string>{"speed", "ex_mix"}));
    CHECK((ids("modulation.phaser.m006") == std::vector<std::string>{"speed", "intensity", "mode", "volume"}));
    CHECK(effectParameterChoices("modulation.phaser.m006", "mode").size() == 2);
    CHECK((ids("reverb.m071") == std::vector<std::string>{"dwell", "tone", "decay", "mix", "ex_predelay", "ex_damping", "ex_low_cut"}));
    CHECK((ids("reverb.m046") == std::vector<std::string>{"predelay", "decay", "damping", "low_cut", "mix"}));
    CHECK((ids("delay.m008").size() == 8 && ids("delay.m008")[6] == "wow_flutter" && ids("delay.m008")[7] == "saturation"));
    CHECK((ids("delay.m027")[6] == "mod_rate" && ids("delay.m019")[6] == "threshold" && ids("delay.m001").size() == 6));
    std::set<EffectCore> cores;
    std::map<std::string, ParameterDefinition> seen[2];
    for (const auto &m : presetModels()) {
        if (!isTopologyEffect(m.typeId)) continue;
        cores.insert(topologyEffectCore(m.typeId));
        auto &family = seen[m.base == "dynamics.compressor" ? 0 : 1];
        for (const auto &d : effectParameters(m.typeId)) {
            CHECK(d.minimum <= d.defaultValue && d.defaultValue <= d.maximum);
            auto [at, fresh] = family.emplace(d.id, d);
            if (!fresh) CHECK(at->second.minimum == d.minimum && at->second.maximum == d.maximum && at->second.unit == d.unit);
        }
    }
    CHECK(cores.size() == 8);
    for (const char *base : {"dynamics.compressor", "modulation.tremolo"}) CHECK(!isTopologyEffect(base));
}

namespace {
// Output level (dB) of a quiet steady tone over [from, to) seconds, after a loud burst of `burst` s.
std::vector<double> levelsAfterBurst(const char *type, std::vector<ParameterEvent> events, double burst,
                                     const std::vector<std::pair<double, double>> &windows) {
    std::vector<float> x(48000 * 4);
    for (std::size_t n = 0; n < x.size(); ++n)
        x[n] = static_cast<float>((n < burst * 48000 ? .5 : .01) * std::sin(2 * std::numbers::pi * 1000 * n / 48000));
    const auto y = headRun(type, x, std::move(events));
    std::vector<double> out;
    for (const auto &[a, b] : windows) {
        double p = 0;
        const auto from = static_cast<std::size_t>(a * 48000), to = static_cast<std::size_t>(b * 48000);
        for (std::size_t n = from; n < to; ++n) p += double(y[n]) * y[n];
        out.push_back(10 * std::log10(p / double(to - from) + 1e-30));
    }
    return out;
}
// The level envelope of y in 5 ms windows.
std::vector<double> envelope(const std::vector<float> &y, std::size_t from) {
    std::vector<double> out;
    for (std::size_t n = from; n + 240 <= y.size(); n += 240) {
        double p = 0;
        for (std::size_t k = n; k < n + 240; ++k) p += double(y[k]) * y[k];
        out.push_back(std::sqrt(p / 240));
    }
    return out;
}
double correlation(const std::vector<double> &a, const std::vector<double> &b) {
    double ma = 0, mb = 0;
    for (std::size_t i = 0; i < a.size(); ++i) { ma += a[i]; mb += b[i]; }
    ma /= a.size(); mb /= b.size();
    double ab = 0, aa = 0, bb = 0;
    for (std::size_t i = 0; i < a.size(); ++i) { ab += (a[i] - ma) * (b[i] - mb); aa += (a[i] - ma) * (a[i] - ma); bb += (b[i] - mb) * (b[i] - mb); }
    return ab / std::sqrt(aa * bb + 1e-30);
}
} // namespace

// The cores do what their circuits are designed to (each against another core):
// (1) the optical compressor recovers in two stages (a quick part, then a slow tail: much of the
// reduction left at 0.1 s is still there at 1 s) where the VCA's single release is nearly done; (2) the FET grabs a loud attack within 2 ms where
// the vari-mu is still letting it through; (3) the pedal lets each attack snap through, then
// squashes; (4) the harmonic tremolo swings the lows against the highs, the classic one together,
// and at depth 0 it is flat; (5) the optical tremolo's level falls faster than it rises (the
// classic one's both ways alike); (6) the bias tremolo swings deeper the harder it is played;
// (7) the vibe in vibrato mode does not notch the level, in chorus mode it does; (8) the tape
// delay's Wow / Flutter makes the repeats' pitch wobble, the modulated one's depth 0 keeps them steady;
// the ducking one is quieter while playing; (9) the spring's Dwell adds harmonics to the tail and
// its Tone brightens it.
BESSEL_TEST(topology_effects_follow_their_design, "fxcores") {
    // (1) Gain reduction left: the quiet tone's level after the burst against its level at 3.5 s.
    const std::vector<std::pair<double, double>> w{{1.10, 1.15}, {2.0, 2.05}, {3.5, 3.9}};
    const auto opto = levelsAfterBurst("dynamics.compressor.m016", {set("peak_reduction", 80)}, 1, w);
    const auto vca = levelsAfterBurst("dynamics.compressor.m001", {set("release", 300), set("threshold", -30)}, 1, w);
    std::printf("  reduction left 0.1 s / 1 s after: opto %.1f / %.1f dB, VCA %.1f / %.1f dB\n", opto[2] - opto[0], opto[2] - opto[1],
                vca[2] - vca[0], vca[2] - vca[1]);
    // The share of the reduction still there at 1 s against 0.1 s: a slow tail, against one exponential.
    const double optoTail = (opto[2] - opto[1]) / (opto[2] - opto[0]), vcaTail = (vca[2] - vca[1]) / (vca[2] - vca[0]);
    std::printf("  share left at 1 s of that at 0.1 s: opto %.2f, VCA %.2f\n", optoTail, vcaTail);
    CHECK(optoTail > .3 && vcaTail < .1);
    // (2) The first 2 ms of a loud step against the settled level.
    const auto grab = [](const char *type, std::vector<ParameterEvent> e) {
        std::vector<float> x(48000);
        for (std::size_t n = 0; n < x.size(); ++n) x[n] = static_cast<float>((n < 24000 ? .005 : .5) * std::sin(2 * std::numbers::pi * 1000 * n / 48000));
        const auto y = headRun(type, x, std::move(e));
        double early = 0, late = 0;
        for (std::size_t n = 24000; n < 24096; ++n) early = std::max(early, double(std::abs(y[n])));
        for (std::size_t n = 40000; n < 48000; ++n) late = std::max(late, double(std::abs(y[n])));
        return 20 * std::log10(early / late);
    };
    const double fet = grab("dynamics.compressor.m014", {set("fet_attack", 7), set("input", 30)});
    const double mu = grab("dynamics.compressor.m017", {set("input", 30)});
    const double pedal = grab("dynamics.compressor.m009", {set("sensitivity", 8)});
    std::printf("  overshoot of a loud step in its first 2 ms: FET %.1f, vari-mu %.1f, pedal %.1f dB\n", fet, mu, pedal);
    CHECK(fet < 6 && mu > fet + 10 && pedal > 3);
    // (4) A 200 Hz and a 3 kHz tone together: their envelopes through the tremolo.
    std::vector<float> two(48000 * 2);
    for (std::size_t n = 0; n < two.size(); ++n)
        two[n] = static_cast<float>(.1 * std::sin(2 * std::numbers::pi * 200 * n / 48000) + .1 * std::sin(2 * std::numbers::pi * 3000 * n / 48000));
    const auto bands = [&](const char *type, std::vector<ParameterEvent> e) {
        const auto y = headRun(type, two, std::move(e));
        std::vector<float> low(y.size()), high(y.size());
        fx::Biquad l, h; l.lowpass(48000, 700, .7); h.highpass(48000, 1500, .7);
        fx::Biquad l2 = l, h2 = h;
        for (std::size_t n = 0; n < y.size(); ++n) { low[n] = l2.tick(l.tick(y[n], 0), 0); high[n] = h2.tick(h.tick(y[n], 0), 0); }
        return correlation(envelope(low, 24000), envelope(high, 24000));
    };
    const double harmonic = bands("modulation.tremolo.m003", {}), classic = bands("modulation.tremolo.m001", {});
    std::printf("  low against high band envelope: harmonic %.2f, classic %.2f\n", harmonic, classic);
    CHECK(harmonic < -.8 && classic > .8);
    for (const double hz : {100.0, 800.0, 5000.0}) {
        const double flat = toneAt("modulation.tremolo.m003", hz, {set("depth", 0)}, .1f) - toneAt("utility.gain", hz, {}, .1f);
        CHECK(std::abs(flat) < .1);
    }
    // (5) Steepest fall and rise of the level of a steady tone.
    const auto slopes = [](const char *type) {
        const auto y = headRun(type, sine(1000, 48000, 96000, .1f), {set("rate", 3), set("depth", 80)});
        const auto e = envelope(y, 24000);
        double fall = 0, rise = 0;
        for (std::size_t i = 1; i < e.size(); ++i) { fall = std::max(fall, e[i - 1] - e[i]); rise = std::max(rise, e[i] - e[i - 1]); }
        return fall / rise;
    };
    const double optical = slopes("modulation.tremolo.m006"), sineSlopes = slopes("modulation.tremolo.m001");
    std::printf("  steepest fall over steepest rise: optical %.2f, classic %.2f\n", optical, sineSlopes);
    CHECK(optical > 1.5 && std::abs(sineSlopes - 1) < .2);
    // (6) Depth of the swing (max over min envelope) quiet and loud.
    const auto swing = [](const char *type, float amplitude) {
        const auto e = envelope(headRun(type, sine(1000, 48000, 96000, amplitude), {}), 24000);
        return 20 * std::log10(*std::max_element(e.begin(), e.end()) / *std::min_element(e.begin(), e.end()));
    };
    const double biasQuiet = swing("modulation.tremolo.m002", .005f), biasLoud = swing("modulation.tremolo.m002", .3f);
    const double classicQuiet = swing("modulation.tremolo.m001", .005f), classicLoud = swing("modulation.tremolo.m001", .3f);
    std::printf("  swing quiet / loud: bias %.1f / %.1f dB, classic %.1f / %.1f dB\n", biasQuiet, biasLoud, classicQuiet, classicLoud);
    CHECK(biasLoud > biasQuiet + 2 && std::abs(classicLoud - classicQuiet) < .1);
    // (7)
    const auto vibeSwing = [](float mode) {
        const auto e = envelope(headRun("modulation.phaser.m006", sine(1000, 48000, 96000, .1f), {set("mode", mode)}), 24000);
        return 20 * std::log10(*std::max_element(e.begin(), e.end()) / *std::min_element(e.begin(), e.end()));
    };
    const double chorus = vibeSwing(0), vibrato = vibeSwing(1);
    std::printf("  vibe level swing: chorus %.1f dB, vibrato %.1f dB\n", chorus, vibrato);
    CHECK(chorus > 3 && vibrato < 1);
    // (8) The repeats of a steady 1 kHz tone, wet only: how much their period wobbles (the spread
    // of the zero-crossing intervals against their mean).
    const auto wobble = [](const char *type, std::vector<ParameterEvent> e) {
        e.push_back(set("mix", 100));
        e.push_back(set("feedback", 0));
        const auto y = headRun(type, sine(1000, 48000, 96000, .1f), std::move(e));
        std::vector<double> crossings;
        for (std::size_t n = 48001; n < 96000; ++n)
            if (y[n - 1] < 0 && y[n] >= 0) crossings.push_back(double(n - 1) + y[n - 1] / (y[n - 1] - y[n]));
        double mean = 0, spread = 0;
        for (std::size_t i = 1; i < crossings.size(); ++i) mean += crossings[i] - crossings[i - 1];
        mean /= double(crossings.size() - 1);
        for (std::size_t i = 1; i < crossings.size(); ++i) spread += std::pow(crossings[i] - crossings[i - 1] - mean, 2);
        return std::sqrt(spread / double(crossings.size() - 1)) / mean;
    };
    const double still = wobble("delay.m008", {set("wow_flutter", 0)}), wobbly = wobble("delay.m008", {set("wow_flutter", 100)});
    const double flat = wobble("delay.m027", {set("mod_depth", 0)}), swung = wobble("delay.m027", {set("mod_depth", 5)});
    std::printf("  repeats' period wobble: tape wow 0 %.2e, 100 %.2e; modulated depth 0 %.2e, 5 ms %.2e\n", still, wobbly, flat, swung);
    CHECK(wobbly > 10 * still && swung > 10 * flat);
    const auto duckRatio = [](float amount) {
        std::vector<float> x(48000 * 2, 0.f);
        for (std::size_t n = 0; n < 48000; ++n) x[n] = .2f * static_cast<float>(std::sin(2 * std::numbers::pi * 440 * n / 48000));
        const auto y = headRun("delay.m019", x, {set("ducking", amount), set("feedback", 80), set("mix", 50), set("time", 200)});
        double playing = 0, after = 0;
        for (std::size_t n = 30000; n < 48000; ++n) playing += std::pow(y[n] - x[n], 2);
        playing += 1e-12; // Fully ducked repeats are exactly silent.
        for (std::size_t n = 50000; n < 68000; ++n) after += double(y[n]) * y[n];
        return 10 * std::log10(after / playing);
    };
    const double ducked = duckRatio(100), open = duckRatio(0);
    std::printf("  repeats after playing over while playing: ducking 100 %.1f dB, 0 %.1f dB\n", ducked, open);
    CHECK(ducked > open + 6);
    // (9) The spring's tail, wet only, of a loud 440 Hz tone.
    const auto tail = [](std::vector<ParameterEvent> e) {
        e.push_back(set("mix", 100));
        const auto y = headRun("reverb.m071", sine(440, 48000, 48000, .3f), std::move(e));
        return std::pair{(goertzel(y, 24000, 48000, 880) + goertzel(y, 24000, 48000, 1320)) / goertzel(y, 24000, 48000, 440),
                         10 * std::log10(goertzel(y, 24000, 48000, 3000) / goertzel(y, 24000, 48000, 440) + 1e-30)};
    };
    const auto [cleanH, cleanTop] = tail({set("dwell", 0)});
    const auto [pushedH, pushedTop] = tail({set("dwell", 10)});
    std::printf("  spring harmonics: dwell 0 %.4f, 10 %.4f\n", cleanH, pushedH);
    CHECK(pushedH > 3 * cleanH);
    // Its Tone, in the tail after the tone stops (the reverb adds its wet sound to the dry one).
    const auto tailAt = [](float tone, double hz) {
        std::vector<float> x(48000 * 2, 0.f);
        for (std::size_t n = 0; n < 24000; ++n) x[n] = .05f * static_cast<float>(std::sin(2 * std::numbers::pi * hz * n / 48000));
        const auto y = headRun("reverb.m071", x, {set("tone", tone), set("mix", 100)});
        return 10 * std::log10(goertzel(y, 25000, 40000, hz) + 1e-30);
    };
    const double dark = tailAt(0, 5000) - tailAt(0, 500), bright = tailAt(100, 5000) - tailAt(100, 500);
    std::printf("  spring tail 5 kHz vs 500 Hz: tone 0 %.1f, 100 %.1f dB\n", dark, bright);
    CHECK(bright > dark + 6);
}

// Every knob and switch of every changed model, changed while it plays, does not click (as the
// editor sends them); switches also back.
BESSEL_TEST(topology_effects_change_without_clicks, "fxcores") {
    const auto largestStep = [](const std::vector<float> &x, std::size_t from, std::size_t to) {
        float worst = 0;
        for (std::size_t n = from + 1; n < to; ++n) worst = std::max(worst, std::abs(x[n] - x[n - 1]));
        return worst;
    };
    std::vector<std::string> types = changed3C();
    for (const auto *t : {"delay.m008", "delay.m011", "delay.m006", "delay.m027", "delay.m025", "delay.m021", "delay.m019"}) types.emplace_back(t);
    std::size_t clicks = 0;
    for (const auto &type : types)
        for (const auto &d : effectParameters(type)) {
            if (d.id == "bypass") continue;
            // A delay: only the controls 3C added (its others, and the time crossfade a Mode switch
            // brings, are the original delay's, tested with it).
            if (type.starts_with("delay.") &&
                !(d.id == "wow_flutter" || d.id == "saturation" || d.id == "mod_rate" || d.id == "mod_depth" || d.id == "threshold" || d.id == "ducking"))
                continue;
            for (const auto [from, value] : {std::pair{d.defaultValue, d.maximum}, {d.defaultValue, d.minimum},
                                              {d.maximum, d.defaultValue}, {d.minimum, d.defaultValue}}) {
                if (value == from || (from != d.defaultValue && d.smoothingFrames > 0)) continue;
                // A delay: a short time, a loud tone and its repeats alone, so a change in them is heard.
                const bool delay = type.starts_with("delay.");
                const float amplitude = delay ? .5f : .1f;
                Rendered r(type);
                std::vector<ParameterEvent> start{{"fx", d.id, from, 0, 0}};
                if (delay) { start.push_back({"fx", "time", 60, 0, 0}); start.push_back({"fx", "mix", 100, 0, 0}); }
                const auto before = r.run({sine(220, 48000, 12000, amplitude)}, start)[0];
                const auto after = r.run({sine(220, 48000, 12000, amplitude)}, {{"fx", d.id, value, 0, d.smoothingFrames}})[0];
                const float baseline = std::max(largestStep(before, 6000, before.size()), largestStep(after, 6000, after.size()));
                float settled = 0, peak = 0;
                for (std::size_t n = 0; n < before.size(); ++n) settled = std::max({settled, std::abs(before[n]), n >= 6000 ? std::abs(after[n]) : 0.f});
                for (std::size_t n = 0; n < 6000; ++n) peak = std::max(peak, std::abs(after[n]));
                // An LFO rate (sent at once, its phase continuous) is judged by its steps alone: a slow
                // LFO's own swing does not fit in the window the steady level is read from.
                const bool lfoRate = d.id == "speed" || d.id == "rate" || d.id == "mod_rate";
                const bool ok = largestStep(after, 0, 6000) < baseline * 8 + 1e-4f && (lfoRate || peak < settled * 1.5f + 1e-4f);
                if (!ok) std::fprintf(stderr, "%s %s=%g: step %g baseline %g peak %g settled %g\n", type.c_str(), d.id.c_str(), value,
                                      largestStep(after, 0, 6000), baseline, peak, settled);
                clicks += ok ? 0 : 1;
            }
        }
    CHECK(clicks == 0);
}

// After a loud burst, silence: no changed compressor, tremolo or spring puts out a subnormal number.
BESSEL_TEST(topology_effects_leave_no_subnormals_on_silence, "fxcores") {
    std::size_t bad = 0;
    for (const auto &type : changed3C()) {
        if (type.starts_with("modulation.phaser") || type.starts_with("reverb.m04")) continue; // Unchanged sound.
        Rendered r(type, 2);
        std::vector<float> x(48000 * 5, 0.f);
        for (std::size_t n = 0; n < 4800; ++n) x[n] = .8f * static_cast<float>(std::sin(n * .05));
        const auto y = r.run({x, x});
        bool normal = true;
        for (const auto &c : y) for (const float v : c) normal = normal && (v == 0 || std::abs(v) >= 1.17549435e-38f);
        if (!normal) std::fprintf(stderr, "%s puts out a subnormal\n", type.c_str());
        bad += normal ? 0 : 1;
    }
    CHECK(bad == 0);
}

// Every catalogue compressor at its defaults is about as loud (within 1.5 dB) as its schema-9
// settings on the base compressor, for a 220 Hz tone at a guitar's level (-26 dBFS).
BESSEL_TEST(topology_compressors_keep_their_level, "fxcores") {
    for (const auto &m : presetModels()) {
        if (m.base != "dynamics.compressor") continue;
        const auto level = [&](bool old, double dbfs) {
            const float a = static_cast<float>(std::pow(10, dbfs / 20));
            std::vector<ParameterEvent> e;
            if (old) for (const auto &v : m.values) e.push_back({"fx", v.id, v.value, 0, 0}); // (Static IDs.)
            const auto y = headRun(old ? "dynamics.compressor" : std::string(m.typeId).c_str(), sine(220, 48000, 48000, a), e);
            double p = 0;
            for (std::size_t n = 24000; n < 48000; ++n) p += double(y[n]) * y[n];
            return 10 * std::log10(p / 24000) - (dbfs - 3.0103);
        };
        const double before = level(true, -26), after = level(false, -26);
        if (!(std::abs(after - before) < 1.5)) std::printf("  %s at -26 dBFS: schema 9 %+.1f dB, now %+.1f dB\n", std::string(m.typeId).c_str(), before, after);
        CHECK(std::abs(after - before) < 1.5);
    }
}

// The harmonic tremolo mixed with a dry path (a parallel track, its own bypass fade) cancels
// nothing: still, its two bands add up to the input exactly.
BESSEL_TEST(topology_harmonic_tremolo_mixes_with_dry, "fxcores") {
    for (const double hz : {200.0, 700.0, 800.0, 900.0, 3000.0}) {
        const auto x = sine(hz, 48000, 24000, .1f);
        const auto y = headRun("modulation.tremolo.m003", x, {set("depth", 0)});
        double sum = 0, dry = 0;
        for (std::size_t n = 12000; n < 24000; ++n) { sum += std::pow(.5 * (x[n] + y[n]), 2); dry += double(x[n]) * x[n]; }
        CHECK(std::abs(10 * std::log10(sum / dry)) < .01);
    }
}

// Turning the FET's or vari-mu's Input up while playing never blooms: the output reaches its new
// level without overshooting it (the cell's reduction follows Input at once).
BESSEL_TEST(topology_compressors_input_never_blooms, "fxcores") {
    for (const char *type : {"dynamics.compressor.m017", "dynamics.compressor.m014"})
        for (const float to : {20.f, 40.f}) {
            Rendered r(type);
            const auto x = sine(220, 48000, 96000, .1f);
            r.run({x}, {set("input", 0)});
            const auto y = r.run({x}, {{"fx", "input", to, 0, 64}})[0];
            float early = 0, late = 0;
            for (std::size_t n = 0; n < 48000; ++n) early = std::max(early, std::abs(y[n]));
            for (std::size_t n = 72000; n < 96000; ++n) late = std::max(late, std::abs(y[n]));
            if (!(early < late * 1.12f)) std::printf("  %s input 0 -> %g: peak %.3f, settled %.3f\n", type, to, early, late);
            CHECK(early < late * 1.12f);
        }
}

// Catalogue cabs (Phase 4): numbered 01-14 with names under the 12-01 rules (new, ASCII, at most
// 23 characters, no brand words), grouped by size, with the Cab's own controls plus each
// microphone's voicing and placement; listed after the amp heads; the Custom IR is number 15.
BESSEL_TEST(catalogue_cabs_are_named_and_listed, "effects") {
    std::set<std::string> names;
    int number = 0;
    for (const auto &m : cabModels()) {
        CHECK(m.typeId == "cab.m" + std::string(number < 9 ? "00" : "0") + std::to_string(number + 1));
        CHECK(modelNumber(m.title) == ++number && m.title[2] == ' ');
        const auto name = modelName(m.title);
        if (hasBrandWord(name)) std::printf("  brand word in %s\n", std::string(m.title).c_str());
        CHECK(!name.empty() && name.size() <= 23 && !hasBrandWord(name));
        for (const char c : name) CHECK(static_cast<unsigned char>(c) < 128);
        CHECK(names.insert(std::string(name)).second);
        CHECK(m.group < cabModelGroups.size());
    }
    CHECK(modelNumber(cabCustomIrTitle) == 15);
    for (const auto mic : cabMicNames) CHECK(!hasBrandWord(mic) && mic.size() <= 23);
    std::size_t at = 0;
    while (at < effectTypes().size() && effectTypes()[at].category != "Cab") ++at;
    CHECK(at > 0 && effectTypes()[at - 1].category == "Amp");
    for (std::size_t i = 0; i < cabModels().size(); ++i)
        CHECK(effectTypes()[at + i].typeId == cabModels()[i].typeId && effectTypes()[at + i].caption == "SPKR");
    const auto own = effectParameters("cab.m001");
    std::vector<std::string> ids;
    for (const auto &d : own) ids.push_back(d.id);
    for (const auto &d : effectParameters("cab.ir")) CHECK(std::find(ids.begin(), ids.end(), d.id) != ids.end());
    for (const char *id : {"mic_a", "mic_a_axis", "mic_a_distance", "mic_b", "mic_b_axis", "mic_b_distance"})
        CHECK(std::find(ids.begin(), ids.end(), id) != ids.end());
    CHECK(effectParameterChoices("cab.m001", "mic_b").size() == cabMicNames.size());
    CHECK(effectParameterChoices("cab.m014", "mode").size() == 2);
}
