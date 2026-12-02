// Saved states from before parameter schema 2 must still open and sound the same.
//
// The files in tests/fixtures/v1-state* were written by schema-1 code (c0560d7) and those in
// v2-state by the schema-2 build a0b8ee8 (only Compressor converted), v3-state by the
// schema-3 build f0902ea (before the Control Map field of schema 4), v4-state by the schema-4
// build of step 3 (with a Control Map entry a CC moves), each with
// BESSEL_WRITE_V1_FIXTURES=<directory>. Later versions cannot regenerate them: the writer
// produces states of whatever schema the code it runs in has.
#include "BesselProcessor.hpp"
#include "HostState.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/test_harness.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <thread>
#include <chrono>
#include <fstream>
#include <iterator>
using namespace bessel;
using namespace bessel::desktop;

namespace {
[[maybe_unused]] const int idleApplyOff =
    (bessel::desktop::BesselProcessor::idleApplyMilliseconds.store(-1), 0);

constexpr int blockFrames = 256, blocks = 48;
const std::filesystem::path fixtureDir =
    std::filesystem::path(BESSEL_SOURCE_DIR) / "tests" / "fixtures" / "v1-state";

// Schema-1 types whose saved states are kept. Asset-backed types (NAM, Cab) need files and
// are covered when their parameters change.
constexpr std::array<std::string_view, 13> legacyTypes{
    "dynamics.gate",     "dynamics.compressor", "drive.overdrive",    "drive.mid_boost",
    "drive.hard_clip",   "drive.fuzz",          "eq.three_band",      "modulation.chorus",
    "modulation.tremolo", "modulation.phaser",  "modulation.flanger", "delay.digital",
    "reverb.room"};

// The 31 effect types of the schema-5 build of step 8 (v5-state): fixed, so types added later
// do not look for samples that build never wrote.
constexpr std::array<std::string_view, 31> schema5Types{
    "head.clean",        "head.edge",          "head.high_gain",     "dynamics.gate",      "dynamics.compressor",
    "drive.overdrive",   "drive.mid_boost",    "drive.hard_clip",    "drive.fuzz",         "eq.parametric",
    "eq.graphic",        "filter.basic",       "filter.wah",         "filter.formant",     "dynamics.multiband",
    "distortion.dynamic", "stereo.enhancer",   "volume.pan",         "delay.multitap",     "delay.tentap",
    "delay.dense",       "delay.matrix",       "modulation.ring",    "modulation.rotary",  "filter.resonator",
    "modulation.chorus", "modulation.tremolo", "modulation.phaser",  "modulation.flanger", "delay.digital",
    "reverb.room"};
std::string fileName(std::string_view type, std::string_view suffix) {
    std::string name{type};
    for (auto &c : name)
        if (c == '.') c = '_';
    return name + std::string{suffix};
}
std::string readFile(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void writeFile(const std::filesystem::path &path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}
float along(const ParameterDefinition &d, float position) {
    auto v = d.minimum + (d.maximum - d.minimum) * position;
    return d.discrete ? std::round(v) : v;
}

// in -> g -> fx -> out, stereo. The parameters take turns: every third is stored, the next is
// driven by a host slot, the next relies on the schema-1 default; `rotation` shifts the turns so
// each parameter is seen in every role. Scene A overrides the first; with `macro`, a macro at
// mid travel drives the first parameter left at its default.
// The DAW state comes from a control snapshot (which stores every value); the preset-library
// file is the rig as written, so it keeps the defaults implicit.
struct Legacy {
    HostState daw;
    RigPreset library;
};
Legacy legacyState(std::string_view type, std::size_t rotation = 0, bool macro = false, bool map = false) {
    RigPreset p;
    p.graph.rigId = "legacy-" + std::string{type};
    p.graph.nodes = {{"in", "utility.input", 2},
                     {"g", "utility.gain", 2},
                     {"fx", std::string{type}, 2},
                     {"out", "utility.output", 2}};
    p.graph.connections = {
        {"in", "out", "g", "in"}, {"g", "out", "fx", "in"}, {"fx", "out", "out", "in"}};
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    std::vector<ParameterDefinition> defs;
    for (auto &d : effectParameters(type))
        if (d.id != "bypass") defs.push_back(d);
    constexpr std::array<float, 4> positions{.7f, .2f, .85f, .4f};
    std::uint32_t slot = 1;
    for (std::size_t i = 0; i < defs.size(); ++i) {
        if ((i + rotation) % 3 == 0)
            p.controls.baseValues.push_back({{"fx", defs[i].id}, along(defs[i], .3f)});
        else if ((i + rotation) % 3 == 1) {
            p.controls.hostSlots.push_back({slot, {"fx", defs[i].id}, positions[slot % 4]});
            ++slot;
        }
    }
    p.controls.scenes = {{"A", {{{"fx", defs[0].id}, along(defs[0], .65f)}}, {}}, {"B", {}, {}}};
    p.controls.defaultScene = "A";
    // The macro drives the first parameter left at its default, so no host slot owns it.
    const ParameterDefinition *free = nullptr;
    for (std::size_t i = 0; i < defs.size() && !free; ++i)
        if ((i + rotation) % 3 == 2) free = &defs[i];
    macro = macro && free;
    if (macro)
        p.controls.macros = {{"m", {{{"fx", free->id}, along(*free, .2f), along(*free, .8f), 1}}}};
    // With `map` (schema 4 on): a Control Map entry on the last stored parameter other than the
    // first, which a CC then moves to 60 % of its range.
    const ParameterDefinition *mapped = nullptr;
    for (std::size_t i = 1; map && i < defs.size(); ++i)
        if ((i + rotation) % 3 == 0) mapped = &defs[i];
    if (mapped)
        p.controls.bindings = {{"map", midiCcSourceId(1, 20), {{"fx", mapped->id}, mapped->minimum, mapped->maximum, 1},
                                "", TakeoverPolicy::immediate}};
    auto control = compileControl(p, makeBuiltinCatalog(p));
    CHECK(control);
    control.control->activate(3, nullptr);
    if (macro) {
        ControlCommand command;
        command.generation = 3;
        command.sequence = 1;
        command.kind = ControlCommandKind::macro;
        command.id = "m";
        command.value = .5f;
        CHECK(control.control->apply(command) == ControlOutcome::applied);
    }
    if (mapped) {
        ControlCommand command;
        command.generation = 3;
        command.sequence = 2;
        command.kind = ControlCommandKind::physical;
        command.id = midiCcSourceId(1, 20);
        command.value = .6f;
        CHECK(control.control->apply(command) == ControlOutcome::applied);
    }
    control.control->publish();
    auto frame = control.control->snapshot();
    CHECK(frame);
    HostState state{makeDawState(p, *frame)};
    for (const auto &s : p.controls.hostSlots)
        state.hostValues[s.slot] = s.normalizedValue;
    return {state, p};
}

// A decaying 220 Hz tone, then silence with a single impulse, through a stereo bus.
std::vector<float> render(const std::string &hostState, int count = blocks) {
    BesselProcessor p;
    p.setNonRealtime(true);
    p.prepareToPlay(48000, blockFrames);
    p.setStateInformation(hostState.data(), static_cast<int>(hostState.size()));
    CHECK(p.lastError().empty());
    std::vector<float> out;
    juce::AudioBuffer<float> b(2, blockFrames);
    juce::MidiBuffer midi;
    for (int block = 0; block < count; ++block) {
        for (int f = 0; f < blockFrames; ++f) {
            const int n = block * blockFrames + f;
            float x = n < 4096 ? .5f * std::sin(2 * 3.14159265f * 220 * n / 48000.f) *
                                     std::exp(-n / 2000.f)
                               : 0.f;
            if (n == 6000) x = .8f;
            b.setSample(0, f, x);
            b.setSample(1, f, -.5f * x);
        }
        p.processBlock(b, midi);
        for (int f = 0; f < blockFrames; ++f)
            for (int c = 0; c < 2; ++c)
                out.push_back(b.getSample(c, f));
    }
    return out;
}
} // namespace

namespace {
// One stored sample set. The first was written with rotation 0; the rotated sets add a macro
// and keep a separate render for the library file, which carries no macro position.
struct FixtureSet {
    const char *directory, *suffix;
    std::size_t rotation;
    bool macro, map{}, allTypes{};
};
// v5-state: every effect type of the schema-5 build of step 8 (31), before schema 6.
constexpr std::array<FixtureSet, 7> fixtureSets{{{"v1-state", "", 0, false},
                                                 {"v1-state-rotated", "-r1", 1, true},
                                                 {"v1-state-rotated", "-r2", 2, true},
                                                 {"v2-state", "", 1, true},
                                                 {"v3-state", "", 2, true},
                                                 {"v4-state", "", 2, true, true},
                                                 {"v5-state", "", 1, true, true, true}}};
// The schema-2 and later Delays render 1.7 s, long enough for two repeats of their 600 ms time.
int blocksFor(const FixtureSet &set, std::string_view type) {
    const std::string_view directory{set.directory};
    if (set.allTypes && type.rfind("delay.", 0) == 0) return 320; // Every delay: two repeats.
    return directory != "v1-state" && directory != "v1-state-rotated" && type == "delay.digital" ? 320 : blocks;
}
std::vector<float> floats(const std::string &bytes) {
    std::vector<float> out(bytes.size() / sizeof(float));
    std::memcpy(out.data(), bytes.data(), out.size() * sizeof(float));
    return out;
}
void same(std::string_view what, const std::vector<float> &audio, const std::vector<float> &golden) {
    CHECK(audio.size() == golden.size());
    CHECK(!golden.empty() && golden.size() % (blockFrames * 2) == 0);
    float worst = 0, peak = 0;
    for (std::size_t i = 0; i < std::min(audio.size(), golden.size()); ++i) {
        worst = std::max(worst, std::abs(audio[i] - golden[i]));
        peak = std::max(peak, std::abs(golden[i]));
    }
    if (worst > 1e-5f)
        std::fprintf(stderr, "%s differs by %g (peak %g)\n", std::string{what}.c_str(), worst, peak);
    CHECK(worst <= 1e-5f);
    if (!(peak > 1e-4f)) std::fprintf(stderr, "%s renders silence (peak %g)\n", std::string{what}.c_str(), peak);
    CHECK(peak > 1e-4f); // The render is not silence (some set their output level low).
}
} // namespace

// Writing: BESSEL_WRITE_V1_FIXTURES=<directory name> writes only that set, so a later run can
// never overwrite another set with states of a newer schema.
BESSEL_TEST(legacy_v1_states_open_and_sound_the_same, "legacy_state") {
    const char *writeSet = std::getenv("BESSEL_WRITE_V1_FIXTURES");
    for (const auto &set : fixtureSets) {
        const auto dir = fixtureDir.parent_path() / set.directory;
        const bool write = writeSet && std::string_view{writeSet} == set.directory;
        if (writeSet && !write)
            continue;
        if (write)
            std::filesystem::create_directories(dir);
        std::vector<std::string_view> types(legacyTypes.begin(), legacyTypes.end());
        if (set.allTypes) types.assign(schema5Types.begin(), schema5Types.end());
        for (auto type : types) {
            const auto name = [&](const char *extension) {
                return dir / fileName(type, std::string{set.suffix} + extension);
            };
            const auto what = std::string{type} + set.suffix;
            if (write) {
                const auto legacy = legacyState(type, set.rotation, set.macro, set.map);
                auto bytes = encodeHostState(legacy.daw);
                CHECK(bytes);
                writeFile(name(".hoststate"), *bytes.value);
                auto preset = encodePreset(legacy.library);
                CHECK(preset);
                writeFile(name(".preset"), *preset.value);
                HostState library{legacy.library};
                library.hostValues = legacy.daw.hostValues;
                auto libraryBytes = encodeHostState(library);
                CHECK(libraryBytes);
                for (auto [file, state] : {std::pair{".f32", &*bytes.value},
                                           std::pair{".library.f32", &*libraryBytes.value}}) {
                    if (!set.macro && std::string_view{file} == ".library.f32")
                        continue; // Without a macro the library file sounds like the DAW state.
                    auto audio = render(*state, blocksFor(set, type));
                    writeFile(name(file), {reinterpret_cast<const char *>(audio.data()),
                                           audio.size() * sizeof(float)});
                }
                continue;
            }
            const auto state = readFile(name(".hoststate"));
            CHECK(!state.empty());
            auto decoded = decodeHostState(state);
            CHECK(decoded);
            const int length = blocksFor(set, type);
            same(what, render(state, length), floats(readFile(name(".f32"))));
            // The preset-library file of the same rig, opened and handed to a fresh instance.
            auto preset = decodePreset(readFile(name(".preset")));
            CHECK(preset);
            HostState library{*preset.value};
            library.hostValues = decoded.value->hostValues;
            auto libraryBytes = encodeHostState(library);
            CHECK(libraryBytes);
            same(what + " library", render(*libraryBytes.value, length),
                 floats(readFile(name(set.macro ? ".library.f32" : ".f32"))));
        }
    }
}

// Schema 5 turned the 3-band EQ into a Parametric EQ. The schema-4 project carries a Control
// Map entry on Mid, moved by CC 20, a host slot on Mid frequency and a Scene value on Low: all
// follow onto the bands that now hold them (b2_gain, b2_freq, b1_gain), and the CC's position
// stays, so the project sounds the same (checked by the render above).
BESSEL_TEST(legacy_three_band_eq_becomes_a_parametric_eq, "legacy_state") {
    const auto bytes = readFile(fixtureDir.parent_path() / "v4-state" / "eq_three_band.hoststate");
    auto decoded = decodeHostState(bytes);
    CHECK(decoded);
    const auto &daw = std::get<DawState>(decoded.value->core);
    const auto fx = std::find_if(daw.committed.graph.nodes.begin(), daw.committed.graph.nodes.end(),
                                 [](const NodeSpec &n) { return n.instanceId == "fx"; });
    CHECK(fx != daw.committed.graph.nodes.end() && fx->typeId == "eq.parametric");
    CHECK(daw.committed.controls.bindings.size() == 1);
    const auto &map = daw.committed.controls.bindings[0];
    CHECK(map.target.address == ParameterAddress{"fx", "b2_gain"} && map.target.minimum == -15 &&
          map.target.maximum == 15);
    CHECK(std::any_of(daw.applied.state.sources.begin(), daw.applied.state.sources.end(),
                      [](const SourceReadback &s) { return s.id == midiCcSourceId(1, 20) && s.position == .6f; }));
    CHECK(std::any_of(daw.applied.document.hostSlots.begin(), daw.applied.document.hostSlots.end(),
                      [](const HostSlot &h) { return h.address == ParameterAddress{"fx", "b2_freq"} && h.targetValid; }));
    CHECK(std::any_of(daw.applied.document.scenes[0].values.begin(), daw.applied.document.scenes[0].values.end(),
                      [](const ParameterValue &v) { return v.address == ParameterAddress{"fx", "b1_gain"}; }));
    // Bands 4 and 5 are off; band 1 is the 150 Hz low shelf, band 3 the 4 kHz high shelf.
    const auto base = [&](std::string_view id) {
        for (const auto &v : daw.committed.controls.baseValues)
            if (v.address == ParameterAddress{"fx", std::string{id}}) return v.value;
        return -1000.f;
    };
    CHECK(base("b4_on") == 0 && base("b5_on") == 0);
    CHECK(base("b1_type") == 1 && base("b1_freq") == 150 && base("b3_type") == 2 && base("b3_freq") == 4000);
    CHECK(base("b2_q") == .8f);
}

// Asset rigs saved by the schema-5 build of step 8, before the Amp, NAM and Cab panels got their
// parameters: in -> g -> cab (cab.ir) -> out, and with NAM in -> g -> amp (amp.nam.lstm) -> cab
// -> out, on synthetic files kept next to the states (a 16-weight LSTM and a 512-tap IR). The
// saved paths are bare file names (no machine path is stored); reading points them at the
// fixture directory. Every parameter added later must leave these renders unchanged at its
// default. Written with BESSEL_WRITE_V1_FIXTURES=v5-assets in a build with NAM.
namespace {
const std::filesystem::path assetDir = fixtureDir.parent_path() / "v5-assets";
void little(std::string &bytes, std::uint32_t v, unsigned n) {
    for (unsigned i = 0; i < n; ++i) bytes.push_back(static_cast<char>(v >> (8 * i)));
}
std::string syntheticIr() {
    std::vector<float> samples(512);
    for (std::size_t n = 0; n < samples.size(); ++n)
        samples[n] = (n == 0 ? .5f : 0.f) +
                     .3f * std::exp(-static_cast<float>(n) / 60) * std::cos(2 * 3.14159265f * .05f * static_cast<float>(n));
    const auto size = static_cast<std::uint32_t>(samples.size() * 4);
    std::string bytes = "RIFF";
    little(bytes, 36 + size, 4);
    bytes += "WAVEfmt ";
    little(bytes, 16, 4); little(bytes, 3, 2); little(bytes, 1, 2); little(bytes, 48000, 4);
    little(bytes, 48000 * 4, 4); little(bytes, 4, 2); little(bytes, 32, 2);
    bytes += "data";
    little(bytes, size, 4);
    for (const float v : samples) little(bytes, std::bit_cast<std::uint32_t>(v), 4);
    return bytes;
}
std::string syntheticLstm() {
    return "{\"version\":\"0.5.0\",\"architecture\":\"LSTM\",\"sample_rate\":48000,\"config\":"
           "{\"input_size\":1,\"hidden_size\":1,\"num_layers\":1},\"weights\":"
           "[0.2,0.3,-0.1,0.4,0.7,-0.2,0.5,0.1,0.1,0.2,-0.1,0.3,0.4,-0.6,0.8,0.05]}";
}
RigPreset assetRig(bool nam) {
    RigPreset p;
    p.graph.rigId = nam ? "legacy-nam-cab" : "legacy-cab";
    p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}};
    if (nam) p.graph.nodes.push_back({"amp", "amp.nam.lstm", 2});
    p.graph.nodes.push_back({"cab", "cab.ir", 2});
    p.graph.nodes.push_back({"out", "utility.output", 2});
    p.graph.connections = {{"in", "out", "g", "in"}, {nam ? "amp" : "cab", "out", nam ? "cab" : "out", "in"}};
    p.graph.connections.push_back({"g", "out", nam ? "amp" : "cab", "in"});
    if (nam) p.graph.connections.push_back({"cab", "out", "out", "in"});
    p.controls.baseValues = {{{"g", "gain"}, 1}, {{"cab", "bypass"}, 0}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}, {1, {"cab", "bypass"}, 0}};
    p.controls.scenes = {{"A", {{{"cab", "bypass"}, 0}}, {}}, {"B", {}, {}}};
    p.controls.defaultScene = "A";
    const auto ir = syntheticIr();
    p.assets.push_back({"cab", "cab.wav", sha256(ir)});
    if (nam) {
        p.controls.baseValues.push_back({{"amp", "bypass"}, 0});
        p.assets.push_back({"amp", "model.nam", sha256(syntheticLstm())});
    }
    return p;
}
// Saved paths are file names; these point them at `dir`.
void relocate(RigPreset &p, const std::filesystem::path &dir) {
    for (auto &a : p.assets) a.path = (dir / std::filesystem::path(a.path).filename()).string();
}
std::string relocated(const std::string &bytes, const std::filesystem::path &dir) {
    auto decoded = decodeHostState(bytes);
    CHECK(decoded);
    auto state = *decoded.value;
    if (auto *daw = std::get_if<DawState>(&state.core)) {
        relocate(daw->committed, dir);
        if (daw->recoveryDraft) relocate(*daw->recoveryDraft, dir);
    } else relocate(std::get<RigPreset>(state.core), dir);
    auto encoded = encodeHostState(state);
    CHECK(encoded);
    return *encoded.value;
}
} // namespace

BESSEL_TEST(legacy_asset_states_open_and_sound_the_same, "legacy_state") {
    const char *writeSet = std::getenv("BESSEL_WRITE_V1_FIXTURES");
    const bool write = writeSet && std::string_view{writeSet} == "v5-assets";
    if (writeSet && !write) return;
    if (write) {
        CHECK(BESSEL_ENABLE_NAM); // Both rigs are written together.
        std::filesystem::create_directories(assetDir);
        writeFile(assetDir / "cab.wav", syntheticIr());
        writeFile(assetDir / "model.nam", syntheticLstm());
    }
    for (const bool nam : {false, true}) {
        if (nam && !BESSEL_ENABLE_NAM) continue; // NAM is off in this build.
        const auto name = [&](const char *extension) { return assetDir / ((nam ? "nam_cab" : "cab") + std::string{extension}); };
        if (write) {
            auto p = assetRig(nam);
            auto control = compileControl(p, makeBuiltinCatalog(p));
            CHECK(control);
            control.control->activate(3, nullptr);
            control.control->publish();
            auto frame = control.control->snapshot();
            CHECK(frame);
            HostState state{makeDawState(p, *frame)};
            for (const auto &s : p.controls.hostSlots) state.hostValues[s.slot] = s.normalizedValue;
            auto bytes = encodeHostState(state);
            CHECK(bytes);
            writeFile(name(".hoststate"), *bytes.value);
            auto preset = encodePreset(p);
            CHECK(preset);
            writeFile(name(".preset"), *preset.value);
            const auto audio = render(relocated(*bytes.value, assetDir));
            writeFile(name(".f32"), {reinterpret_cast<const char *>(audio.data()), audio.size() * sizeof(float)});
            continue;
        }
        const auto golden = floats(readFile(name(".f32")));
        same(nam ? "nam_cab" : "cab", render(relocated(readFile(name(".hoststate")), assetDir)), golden);
        // The preset-library file of the same rig.
        auto preset = decodePreset(readFile(name(".preset")));
        CHECK(preset);
        relocate(*preset.value, assetDir);
        HostState library{*preset.value};
        library.hostValues[1] = 0;
        auto libraryBytes = encodeHostState(library);
        CHECK(libraryBytes);
        same(nam ? "nam_cab library" : "cab library", render(*libraryBytes.value), golden);
    }
}

// Schema-5 asset rigs with their panels in use, written by the build of step 8 before schema 6
// (asset roles): a Cab with every microphone A setting and both cuts on, a NAM panel, an IR
// Player. A Scene and a host slot each hold one of the values. Written with
// BESSEL_WRITE_V1_FIXTURES=v5-panels in a build with NAM.
namespace {
const std::filesystem::path panelDir = fixtureDir.parent_path() / "v5-panels";
RigPreset panelRig(std::string_view kind) {
    RigPreset p;
    p.graph.rigId = "legacy-" + std::string{kind};
    p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}};
    std::vector<std::string> chain{"g"};
    const auto add = [&](std::string id, std::string type) { p.graph.nodes.push_back({id, type, 2}); chain.push_back(id); };
    std::vector<ParameterValue> values;
    const auto value = [&](const char *node, const char *id, float v) { values.push_back({{node, id}, v}); };
    if (kind == "nam_panel") {
        add("amp", "amp.nam.lstm");
        for (auto [id, v] : std::vector<std::pair<const char *, float>>{{"input", 3}, {"gain", 6}, {"tight", 40}, {"bass", 4},
                                                                          {"mid", -3}, {"treble", 2}, {"presence", 3}, {"level", -2}})
            value("amp", id, v);
        p.assets.push_back({"amp", "model.nam", sha256(syntheticLstm())});
    }
    if (kind == "ir_player") {
        add("ir", "ir.player");
        value("ir", "channel", 0); value("ir", "level", -4);
        p.assets.push_back({"ir", "cab.wav", sha256(syntheticIr())});
    } else {
        add("cab", "cab.ir");
        if (kind == "cab_panel")
            for (auto [id, v] : std::vector<std::pair<const char *, float>>{{"a_level", -3}, {"a_pan", 30}, {"a_polarity", 1},
                                                                              {"a_delay", 2.5f}, {"low_cut", 90}, {"high_cut", 7000}})
                value("cab", id, v);
        p.assets.push_back({"cab", "cab.wav", sha256(syntheticIr())});
    }
    p.graph.nodes.push_back({"out", "utility.output", 2});
    p.graph.connections = {{"in", "out", "g", "in"}};
    for (std::size_t i = 1; i < chain.size(); ++i) p.graph.connections.push_back({chain[i - 1], "out", chain[i], "in"});
    p.graph.connections.push_back({chain.back(), "out", "out", "in"});
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    // The first value goes to Scene A, the second to host slot 1, the rest are stored.
    for (std::size_t i = 2; i < values.size(); ++i) p.controls.baseValues.push_back(values[i]);
    p.controls.baseValues.push_back(values[0]);
    p.controls.scenes = {{"A", {values[0]}, {}}, {"B", {}, {}}};
    p.controls.defaultScene = "A";
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    if (values.size() > 1) {
        const auto &d = [&] {
            for (const auto &def : effectParameters(p.graph.nodes[2].typeId)) if (def.id == values[1].address.parameterId) return def;
            return ParameterDefinition{};
        }();
        p.controls.hostSlots.push_back({1, values[1].address, (values[1].value - d.minimum) / (d.maximum - d.minimum)});
    }
    return p;
}
} // namespace

BESSEL_TEST(legacy_asset_panel_states_open_and_sound_the_same, "legacy_state") {
    const char *writeSet = std::getenv("BESSEL_WRITE_V1_FIXTURES");
    const bool write = writeSet && std::string_view{writeSet} == "v5-panels";
    if (writeSet && !write) return;
    if (write) {
        CHECK(BESSEL_ENABLE_NAM);
        std::filesystem::create_directories(panelDir);
        writeFile(panelDir / "cab.wav", syntheticIr());
        writeFile(panelDir / "model.nam", syntheticLstm());
    }
    for (const std::string_view kind : {"cab_panel", "nam_panel", "ir_player"}) {
        if (kind == "nam_panel" && !BESSEL_ENABLE_NAM) continue;
        const auto name = [&](const char *extension) { return panelDir / (std::string{kind} + extension); };
        if (write) {
            auto p = panelRig(kind);
            auto control = compileControl(p, makeBuiltinCatalog(p));
            CHECK(control);
            control.control->activate(3, nullptr);
            control.control->publish();
            auto frame = control.control->snapshot();
            CHECK(frame);
            HostState state{makeDawState(p, *frame)};
            for (const auto &s : p.controls.hostSlots) state.hostValues[s.slot] = s.normalizedValue;
            auto bytes = encodeHostState(state);
            CHECK(bytes);
            writeFile(name(".hoststate"), *bytes.value);
            const auto audio = render(relocated(*bytes.value, panelDir));
            writeFile(name(".f32"), {reinterpret_cast<const char *>(audio.data()), audio.size() * sizeof(float)});
            continue;
        }
        same(kind, render(relocated(readFile(name(".hoststate")), panelDir)), floats(readFile(name(".f32"))));
    }
}

// Schema-6 rigs written by the build of step 8 before step 9 (ports): a Cab with both
// microphones in Dual (B on its own file at -3 dB, 1.2 ms later, panned), and a rig with drawn
// cables where two parallel branches (a drive and a chorus) sum into the output on their own.
// A Scene and a host slot each hold one value. Written with BESSEL_WRITE_V1_FIXTURES=v6-state.
namespace {
const std::filesystem::path v6Dir = fixtureDir.parent_path() / "v6-state";
std::string syntheticIrB() {
    std::vector<float> samples(256);
    for (std::size_t n = 0; n < samples.size(); ++n)
        samples[n] = .4f * std::exp(-static_cast<float>(n) / 25) * std::sin(2 * 3.14159265f * .11f * static_cast<float>(n + 1));
    const auto size = static_cast<std::uint32_t>(samples.size() * 4);
    std::string bytes = "RIFF";
    little(bytes, 36 + size, 4);
    bytes += "WAVEfmt ";
    little(bytes, 16, 4); little(bytes, 3, 2); little(bytes, 1, 2); little(bytes, 48000, 4);
    little(bytes, 48000 * 4, 4); little(bytes, 4, 2); little(bytes, 32, 2);
    bytes += "data";
    little(bytes, size, 4);
    for (const float v : samples) little(bytes, std::bit_cast<std::uint32_t>(v), 4);
    return bytes;
}
RigPreset v6Rig(std::string_view kind) {
    RigPreset p;
    p.graph.rigId = "legacy-v6-" + std::string{kind};
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    if (kind == "cab_dual") {
        p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}, {"cab", "cab.ir", 2}, {"out", "utility.output", 2}};
        p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "cab", "in"}, {"cab", "out", "out", "in"}};
        for (auto [id, v] : std::vector<std::pair<const char *, float>>{{"b_level", -3}, {"b_delay", 1.2f}, {"b_pan", 20}, {"a_pan", -20}})
            p.controls.baseValues.push_back({{"cab", id}, v});
        p.controls.scenes = {{"A", {{{"cab", "mode"}, 1}}, {}}, {"B", {{{"cab", "mode"}, 0}}, {}}};
        p.controls.hostSlots.push_back({1, {"cab", "b_level"}, (-3.f + 60) / 72});
        p.assets = {{"cab", "cab.wav", sha256(syntheticIr())}, {"cab", "cab-b.wav", sha256(syntheticIrB()), "b"}};
    } else { // Drawn cables: g feeds a drive (row 1) and a chorus (row 2); both reach the output.
        p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}, {"drive", "drive.overdrive", 2},
                         {"chorus", "modulation.chorus", 2}, {"out", "utility.output", 2}};
        p.graph.nodes[2].layoutSlot = 1;
        p.graph.nodes[3].layoutSlot = 14;
        p.graph.connections = {{"in", "out", "g", "in"},         {"g", "out", "drive", "in"}, {"g", "out", "chorus", "in"},
                               {"drive", "out", "out", "in"},    {"chorus", "out", "out", "in"}};
        p.controls.baseValues.push_back({{"drive", "drive"}, 6});
        p.controls.baseValues.push_back({{"chorus", "mix"}, 100});
        p.controls.scenes = {{"A", {{{"drive", "level"}, -12}}, {}}, {"B", {}, {}}};
        p.controls.hostSlots.push_back({1, {"chorus", "rate"}, .3f});
    }
    p.controls.defaultScene = "A";
    return p;
}
} // namespace

BESSEL_TEST(legacy_schema6_states_open_and_sound_the_same, "legacy_state") {
    const char *writeSet = std::getenv("BESSEL_WRITE_V1_FIXTURES");
    const bool write = writeSet && std::string_view{writeSet} == "v6-state";
    if (writeSet && !write) return;
    if (write) {
        std::filesystem::create_directories(v6Dir);
        writeFile(v6Dir / "cab.wav", syntheticIr());
        writeFile(v6Dir / "cab-b.wav", syntheticIrB());
    }
    for (const std::string_view kind : {"cab_dual", "parallel_cables"}) {
        const auto name = [&](const char *extension) { return v6Dir / (std::string{kind} + extension); };
        if (write) {
            auto p = v6Rig(kind);
            auto control = compileControl(p, makeBuiltinCatalog(p));
            CHECK(control);
            control.control->activate(3, nullptr);
            control.control->publish();
            auto frame = control.control->snapshot();
            CHECK(frame);
            HostState state{makeDawState(p, *frame)};
            for (const auto &s : p.controls.hostSlots) state.hostValues[s.slot] = s.normalizedValue;
            auto bytes = encodeHostState(state);
            CHECK(bytes);
            writeFile(name(".hoststate"), *bytes.value);
            auto preset = encodePreset(p);
            CHECK(preset);
            writeFile(name(".preset"), *preset.value);
            const auto audio = render(relocated(*bytes.value, v6Dir));
            writeFile(name(".f32"), {reinterpret_cast<const char *>(audio.data()), audio.size() * sizeof(float)});
            continue;
        }
        const auto golden = floats(readFile(name(".f32")));
        same(kind, render(relocated(readFile(name(".hoststate")), v6Dir)), golden);
        auto decoded = decodeHostState(readFile(name(".hoststate")));
        CHECK(decoded);
        const auto &daw = std::get<DawState>(decoded.value->core);
        if (kind == "cab_dual")
            CHECK(daw.committed.assets.size() == 2 && daw.committed.assets[1].role == "b");
        else
            CHECK(daw.committed.graph.connections.size() == 5);
    }
}

// Schema-6 rigs with step 9's ports, written by the build of step 9 before step 10: a
// crossover whose Low and High run into a mixer's A and B (B at -6 dB, panned) and on to OUT,
// and a Send / Return loop around a multitap delay (return at -12 dB). Written with
// BESSEL_WRITE_V1_FIXTURES=v6-routing.
namespace {
const std::filesystem::path routingDir = fixtureDir.parent_path() / "v6-routing";
RigPreset routingRig(std::string_view kind) {
    RigPreset p;
    p.graph.rigId = "legacy-v6-" + std::string{kind};
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    const auto add = [&](std::string id, std::string type, std::int32_t slot) {
        NodeSpec n{std::move(id), std::move(type), 2};
        n.layoutSlot = slot;
        p.graph.nodes.push_back(n);
    };
    p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}};
    if (kind == "crossover_mixer") {
        add("xover", "routing.crossover", 0);
        add("mixer", "routing.mixer", 1);
        p.graph.nodes.push_back({"out", "utility.output", 2});
        p.graph.connections = {{"in", "out", "g", "in"},          {"g", "out", "xover", "in"},
                               {"xover", "low", "mixer", "a"},    {"xover", "high", "mixer", "b"},
                               {"mixer", "out", "out", "in"}};
        p.controls.baseValues.push_back({{"xover", "freq", }, 400});
        p.controls.baseValues.push_back({{"mixer", "b_level"}, -6});
        p.controls.baseValues.push_back({{"mixer", "b_pan"}, 40});
        p.controls.scenes = {{"A", {{{"xover", "slope"}, 2}}, {}}, {"B", {}, {}}};
        p.controls.hostSlots.push_back({1, {"mixer", "a_level"}, (-3.f + 80) / 92});
    } else {
        add("ret", "routing.return", 0);
        add("mt", "delay.multitap", 1);
        add("snd", "routing.send", 2);
        p.graph.nodes.push_back({"out", "utility.output", 2});
        p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "ret", "in"}, {"ret", "out", "mt", "in"},
                               {"mt", "out", "snd", "in"}, {"snd", "out", "out", "in"}};
        for (auto [id, v] : std::vector<std::pair<const char *, float>>{{"mix", 100}, {"t1_time", 120}, {"t1_level", 0}})
            p.controls.baseValues.push_back({{"mt", id}, v});
        p.controls.baseValues.push_back({{"ret", "level"}, -12});
        p.controls.scenes = {{"A", {{{"ret", "through"}, -3}}, {}}, {"B", {}, {}}};
        p.controls.hostSlots.push_back({1, {"snd", "level"}, (-2.f + 80) / 80});
    }
    p.controls.defaultScene = "A";
    return p;
}
} // namespace

BESSEL_TEST(legacy_routing_states_open_and_sound_the_same, "legacy_state") {
    const char *writeSet = std::getenv("BESSEL_WRITE_V1_FIXTURES");
    const bool write = writeSet && std::string_view{writeSet} == "v6-routing";
    if (writeSet && !write) return;
    if (write) std::filesystem::create_directories(routingDir);
    for (const std::string_view kind : {"crossover_mixer", "send_return"}) {
        const auto name = [&](const char *extension) { return routingDir / (std::string{kind} + extension); };
        if (write) {
            auto p = routingRig(kind);
            auto control = compileControl(p, makeBuiltinCatalog(p));
            CHECK(control);
            control.control->activate(3, nullptr);
            control.control->publish();
            auto frame = control.control->snapshot();
            CHECK(frame);
            HostState state{makeDawState(p, *frame)};
            for (const auto &s : p.controls.hostSlots) state.hostValues[s.slot] = s.normalizedValue;
            auto bytes = encodeHostState(state);
            CHECK(bytes);
            writeFile(name(".hoststate"), *bytes.value);
            const auto audio = render(*bytes.value, 160);
            writeFile(name(".f32"), {reinterpret_cast<const char *>(audio.data()), audio.size() * sizeof(float)});
            continue;
        }
        same(kind, render(readFile(name(".hoststate")), 160), floats(readFile(name(".f32"))));
        auto decoded = decodeHostState(readFile(name(".hoststate")));
        CHECK(decoded);
        const auto &daw = std::get<DawState>(decoded.value->core);
        CHECK(std::any_of(daw.committed.graph.connections.begin(), daw.committed.graph.connections.end(),
                          [](const Connection &c) { return c.sourcePort == "high" || c.destinationId == "snd"; }));
    }
}

// Schema-6 rigs with Scenes as the editor makes them (every parameter explicit in every Scene),
// written by the build of step 10 (a61bee6) before step 11 changes what a Scene holds: a drive
// and a delay, four Scenes with different drive and delay settings (the drive bypassed in the
// third), a Control Map binding with Hold takeover on the delay's feedback and a host slot on
// the drive's tone. One file per active Scene. Written with BESSEL_WRITE_V1_FIXTURES=v6-scenes.
namespace {
const std::filesystem::path scenesDir = fixtureDir.parent_path() / "v6-scenes";
RigPreset sceneRig(int active) {
    RigPreset p;
    p.graph.rigId = "legacy-v6-scenes";
    p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}, {"drive", "drive.overdrive", 2},
                     {"delay", "delay.digital", 2}, {"out", "utility.output", 2}};
    p.graph.nodes[2].layoutSlot = 0;
    p.graph.nodes[3].layoutSlot = 1;
    p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "drive", "in"}, {"drive", "out", "delay", "in"},
                           {"delay", "out", "out", "in"}};
    p.controls.baseValues = {{{"g", "gain"}, 1}, {{"drive", "drive"}, 3}, {{"delay", "mix"}, 20}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}, {1, {"drive", "tone"}, .7f}};
    const std::array<std::array<float, 4>, 4> sceneSettings{{// drive, level, delay time, mix
                                                             {2, -3, 250, 15},
                                                             {6, -6, 375, 25},
                                                             {8, -9, 500, 35},
                                                             {4, 0, 125, 50}}};
    for (int s = 0; s < 4; ++s) {
        SceneDefinition scene{"scene" + std::to_string(s + 1), {}, {}};
        const auto &v = sceneSettings[static_cast<std::size_t>(s)];
        for (const auto &definition : effectParameters("drive.overdrive")) {
            float value = definition.defaultValue;
            if (definition.id == "drive") value = v[0];
            if (definition.id == "level") value = v[1];
            if (definition.id == "bypass") value = s == 2 ? 1.f : 0.f;
            scene.values.push_back({{"drive", definition.id}, value});
        }
        for (const auto &definition : effectParameters("delay.digital")) {
            float value = definition.defaultValue;
            if (definition.id == "mode") value = 0; // Time in ms.
            if (definition.id == "time") value = v[2];
            if (definition.id == "mix") value = v[3];
            scene.values.push_back({{"delay", definition.id}, value});
        }
        scene.values.push_back({{"g", "gain"}, 1});
        p.controls.scenes.push_back(std::move(scene));
    }
    p.controls.defaultScene = "scene" + std::to_string(active);
    ControlBinding map;
    map.id = "map1";
    map.sourceId = midiCcSourceId(1, 11);
    map.target = {{"delay", "feedback"}, 0, 98, 1};
    map.takeover = TakeoverPolicy::hold;
    p.controls.bindings = {map};
    return p;
}
} // namespace

BESSEL_TEST(legacy_scene_states_open_and_sound_the_same, "legacy_state") {
    const char *writeSet = std::getenv("BESSEL_WRITE_V1_FIXTURES");
    const bool write = writeSet && std::string_view{writeSet} == "v6-scenes";
    if (writeSet && !write) return;
    if (write) std::filesystem::create_directories(scenesDir);
    std::vector<std::vector<float>> renders;
    for (int active = 1; active <= 4; ++active) {
        const auto name = [&](const char *extension) { return scenesDir / ("scene_" + std::to_string(active) + extension); };
        if (write) {
            auto p = sceneRig(active);
            auto control = compileControl(p, makeBuiltinCatalog(p));
            CHECK(control);
            control.control->activate(3, nullptr);
            control.control->publish();
            auto frame = control.control->snapshot();
            CHECK(frame);
            HostState state{makeDawState(p, *frame)};
            for (const auto &s : p.controls.hostSlots) state.hostValues[s.slot] = s.normalizedValue;
            auto bytes = encodeHostState(state);
            CHECK(bytes);
            writeFile(name(".hoststate"), *bytes.value);
            auto preset = encodePreset(p);
            CHECK(preset);
            writeFile(name(".preset"), *preset.value);
            const auto audio = render(*bytes.value, 160);
            writeFile(name(".f32"), {reinterpret_cast<const char *>(audio.data()), audio.size() * sizeof(float)});
            renders.push_back(audio);
            continue;
        }
        const auto audio = render(readFile(name(".hoststate")), 160);
        same("scene_" + std::to_string(active), audio, floats(readFile(name(".f32"))));
        renders.push_back(audio);
        auto decoded = decodeHostState(readFile(name(".hoststate")));
        CHECK(decoded);
        const auto &daw = std::get<DawState>(decoded.value->core);
        CHECK(daw.committed.controls.scenes.size() == 4 && daw.committed.controls.bindings.size() == 1);
        CHECK(daw.committed.controls.bindings[0].takeover == TakeoverPolicy::hold);
        // Opened as schema 6 (migrated): Revert off (edits stay, as Scenes behaved); no Channels or Ignore.
        CHECK(decoded.migrated);
        CHECK(!daw.committed.controls.sceneRevert); // Revert off: edits stay, as Scenes behaved.
        CHECK(!daw.applied.document.sceneRevert);
        CHECK(daw.committed.controls.channels.empty() && daw.committed.controls.sceneIgnore.empty());
        const auto preset = decodePreset(readFile(name(".preset")));
        CHECK(preset && preset.value->controls.defaultScene == "scene" + std::to_string(active));
        CHECK(preset.migrated && !preset.value->controls.sceneRevert && preset.value->controls.channels.empty());
    }
    for (std::size_t a = 0; a < renders.size(); ++a)
        for (std::size_t b = a + 1; b < renders.size(); ++b) CHECK(renders[a] != renders[b]); // Each Scene sounds different.
}

// Schema-7 rigs as step 11 left them (cfa5659), recorded before step 12 adds schema 8: a drive
// with two Channels (the Scenes pick A and B), the gain set to Scene Ignore, Scene Revert on, an
// LFO on the delay's mix, a macro on the drive's tone and the delay's feedback with a Control Map
// entry, and Scene MIDI on the second Scene. One file per active Scene. Written with
// BESSEL_WRITE_V1_FIXTURES=v7-controls.
namespace {
const std::filesystem::path v7Dir = fixtureDir.parent_path() / "v7-controls";
RigPreset v7Rig(int active) {
    RigPreset p;
    p.graph.rigId = "legacy-v7-controls";
    p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}, {"drive", "drive.overdrive", 2},
                     {"delay", "delay.digital", 2}, {"out", "utility.output", 2}};
    p.graph.nodes[2].layoutSlot = 0;
    p.graph.nodes[3].layoutSlot = 1;
    p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "drive", "in"}, {"drive", "out", "delay", "in"},
                           {"delay", "out", "out", "in"}};
    p.controls.baseValues = {{{"g", "gain"}, 1}, {{"drive", "drive"}, 3}, {{"delay", "mix"}, 30},
                             {{"delay", "mode"}, 0}, {{"delay", "time"}, 200}};
    p.controls.channels = {{"drive", 0, {{{{"drive", "drive"}, 2}, {{"drive", "level"}, -3}},
                                         {{{"drive", "drive"}, 8}, {{"drive", "level"}, -9}}}}};
    p.controls.sceneIgnore = {"g"};
    p.controls.sceneRevert = true;
    p.controls.scenes = {{"scene1", {{{"delay", "time"}, 250}}, {}, {{"drive", 0}}, {}},
                         {"scene2", {{{"delay", "time"}, 400}}, {}, {{"drive", 1}},
                          {{SceneMidiKind::programChange, 2, 5, 0}, {SceneMidiKind::controlChange, 1, 20, 100}}}};
    p.controls.defaultScene = "scene" + std::to_string(active);
    ModifierDefinition lfo;
    lfo.id = "mod1";
    lfo.rateHz = 40; // Fast enough to move within the render.
    lfo.targets = {{{"delay", "mix"}, 10, 60, 1}};
    p.controls.modifiers = {lfo};
    p.controls.macros = {{"macro1", {{{"drive", "tone"}, 0, 10, 1}, {{"delay", "feedback"}, 0, 80, 1}}}};
    ControlBinding map;
    map.id = "map1";
    map.sourceId = midiCcSourceId(1, 12);
    map.macroId = "macro1";
    p.controls.bindings = {map};
    return p;
}
} // namespace

BESSEL_TEST(legacy_v7_control_states_open_and_sound_the_same, "legacy_state") {
    const char *writeSet = std::getenv("BESSEL_WRITE_V1_FIXTURES");
    const bool write = writeSet && std::string_view{writeSet} == "v7-controls";
    if (writeSet && !write) return;
    if (write) std::filesystem::create_directories(v7Dir);
    std::vector<std::vector<float>> renders;
    for (int active = 1; active <= 2; ++active) {
        const auto name = [&](const char *extension) { return v7Dir / ("scene_" + std::to_string(active) + extension); };
        if (write) {
            auto p = v7Rig(active);
            auto control = compileControl(p, makeBuiltinCatalog(p));
            CHECK(control);
            control.control->activate(3, nullptr);
            control.control->publish();
            auto frame = control.control->snapshot();
            CHECK(frame);
            HostState state{makeDawState(p, *frame)};
            auto bytes = encodeHostState(state);
            CHECK(bytes);
            writeFile(name(".hoststate"), *bytes.value);
            auto preset = encodePreset(p);
            CHECK(preset);
            writeFile(name(".preset"), *preset.value);
            const auto audio = render(*bytes.value, 160);
            writeFile(name(".f32"), {reinterpret_cast<const char *>(audio.data()), audio.size() * sizeof(float)});
            renders.push_back(audio);
            continue;
        }
        const auto audio = render(readFile(name(".hoststate")), 160);
        same("v7 scene_" + std::to_string(active), audio, floats(readFile(name(".f32"))));
        renders.push_back(audio);
        auto decoded = decodeHostState(readFile(name(".hoststate")));
        CHECK(decoded);
        const auto &c = std::get<DawState>(decoded.value->core).committed.controls;
        const auto expected = v7Rig(active).controls;
        CHECK(decoded.migrated && c.performance.empty()); // Schema 7: no Performance page.
        CHECK(c.channels == expected.channels && c.sceneIgnore == expected.sceneIgnore && c.sceneRevert);
        CHECK(c.modifiers == expected.modifiers && c.macros == expected.macros && c.bindings == expected.bindings);
        CHECK(c.scenes == expected.scenes);
        const auto preset = decodePreset(readFile(name(".preset")));
        CHECK(preset && preset.migrated && preset.value->controls == expected);
    }
    CHECK(renders.size() == 2 && renders[0] != renders[1]);
}

// Routing saved by the 66e56cc build (tests/fixtures/v9-routing, written through its own edit
// paths before tracks; the writer is kept in outputs/2026-12-01-phase2/v9-writer.cpp). Each
// opens and plays exactly as written, its state is given back unchanged until an edit, and the
// editor shows it on tracks (the same cables) or, where it does not fit, as it is with its routing
// locked (edits refused, saying why). On tracks, the first routing edit that keeps the order (a
// module one empty cell further along its track) still sounds the same.
namespace {
std::vector<float> v9Render(const std::string &hostState) {
    BesselProcessor p;
    p.setNonRealtime(true);
    p.prepareToPlay(48000, 128);
    p.setStateInformation(hostState.data(), static_cast<int>(hostState.size()));
    CHECK(p.lastError().empty());
    std::vector<float> out;
    juce::AudioBuffer<float> b(2, 128);
    juce::MidiBuffer midi;
    for (int block = 0; block < 120; ++block) {
        for (int f = 0; f < 128; ++f) {
            const int n = block * 128 + f;
            float x = n < 4096 ? .5f * std::sin(2 * 3.14159265f * 220 * n / 48000.f) * std::exp(-n / 2000.f) : 0.f;
            if (n == 6000) x = .8f;
            b.setSample(0, f, x);
            b.setSample(1, f, -.5f * x);
        }
        p.processBlock(b, midi);
        for (int f = 0; f < 128; ++f) for (int c = 0; c < 2; ++c) out.push_back(b.getSample(c, f));
    }
    return out;
}
} // namespace
BESSEL_TEST(legacy_v9_routing_opens_plays_and_reads_as_tracks, "legacy_state") {
    const auto dir = std::filesystem::path(BESSEL_SOURCE_DIR) / "tests" / "fixtures" / "v9-routing";
    const auto read = [](const std::filesystem::path &file) {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const std::set<std::string> locked{"free_cables", "shunt_two_inputs"};
    std::size_t count = 0;
    for (const auto &entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".hoststate") continue;
        ++count;
        const auto name = entry.path().stem().string();
        const auto bytes = read(entry.path());
        const auto golden = read(dir / (name + ".f32"));
        std::vector<float> expected(golden.size() / sizeof(float));
        std::memcpy(expected.data(), golden.data(), golden.size());
        const auto rendered = v9Render(bytes);
        CHECK(rendered.size() == expected.size());
        bool same = rendered.size() == expected.size();
        for (std::size_t i = 0; same && i < rendered.size(); ++i) same = rendered[i] == expected[i];
        if (!same) std::fprintf(stderr, "  %s: render differs\n", name.c_str());
        CHECK(same);
        // Opened (no audio): shown on tracks or locked; its state given back unchanged.
        BesselProcessor p;
        p.setStateInformation(bytes.data(), static_cast<int>(bytes.size()));
        CHECK(p.lastError().empty());
        juce::MemoryBlock given; p.getStateInformation(given);
        // The same document; only its schema number is the current one now (schema 10: amp head
        // controls; these routing fixtures have no catalogue head, so nothing else moves).
        const auto givenState = decodeHostState(std::string(static_cast<const char *>(given.getData()), given.getSize()));
        const auto savedState = decodeHostState(bytes);
        CHECK(givenState && savedState);
        const auto a = encodeDawState(std::get<DawState>(givenState.value->core));
        const auto b = encodeDawState(std::get<DawState>(savedState.value->core));
        CHECK(a && b && *a.value == *b.value);
        const auto shown = p.readEditorState();
        CHECK(shown.routingLocked.empty() != locked.contains(name));
        if (locked.contains(name)) {
            CHECK(shown.editToken);
            const auto refused = shown.editToken &&
                !p.requestEditorGraphEdit({EditorGraphEdit::Kind::remove, shown.nodes.back().instanceId, {}, -1, {}, {}}, *shown.editToken);
            CHECK(refused && p.lastError().find("does not fit on four tracks") != std::string::npos);
            // A file request that adds or removes nothing is not a routing edit: not refused.
            CHECK(p.requestEditorAssets("", ""));
            for (int i = 0; i < 20000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            CHECK(!p.readEditorState().editorBusy && p.lastError().empty());
            continue;
        }
        CHECK(std::none_of(shown.nodes.begin(), shown.nodes.end(), [](const EditorNode &n) { return n.typeId == "utility.shunt"; }));
        // A module one empty cell further along its track (the order unchanged): the first edit.
        // (One that would leave its Split's range is refused, rightly: the next is tried.)
        std::vector<std::pair<std::string, std::int32_t>> candidates;
        for (const auto &n : shown.nodes) {
            if (n.slot < 0 || gridColumn(n.slot) + 1 >= gridColumns) continue;
            const auto next = gridSlot(gridRow(n.slot), gridColumn(n.slot) + 1);
            const bool free = std::none_of(shown.nodes.begin(), shown.nodes.end(), [&](const EditorNode &o) { return o.slot == next; });
            const bool junctionThere = std::any_of(shown.junctions.begin(), shown.junctions.end(), [&](const EditorJunction &j) {
                return j.row == gridRow(n.slot) && j.gap == gridColumn(n.slot) + 1;
            });
            if (free && !junctionThere) candidates.push_back({n.instanceId, next});
        }
        if (candidates.empty() && name != "join_points") continue; // Nothing to move (the blank preset): its render was checked above.
        p.prepareToPlay(48000, 128);
        CHECK(p.lastError().empty());
        {
            juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
            for (int i = 0; i < 3; ++i) { audio.clear(); p.processBlock(audio, midi); }
        }
        bool accepted = false;
        // Split / Merge only shown (made from the older cables): Convert saves them, the same sound.
        const bool shownOnly = std::any_of(shown.junctions.begin(), shown.junctions.end(), [](const EditorJunction &j) { return !j.stored; });
        if (name == "join_points") {
            CHECK(shownOnly);
            const auto token = p.readEditorState().editToken;
            accepted = token && p.requestEditorGraphEdit({EditorGraphEdit::Kind::convert, {}, {}, -1, {}, {}}, *token);
            candidates.clear();
        }
        for (const auto &[moved, to] : candidates) {
            const auto token = p.readEditorState().editToken;
            if (token && p.requestEditorGraphEdit({EditorGraphEdit::Kind::place, moved, {}, to, {}, {}}, *token)) { accepted = true; break; }
        }
        // Else a Merge with no module after it on its track, moved to the track's end (the same sound).
        for (const auto &j : shown.junctions) {
            if (accepted || j.split || j.gap >= gridColumns) continue;
            const bool after = std::any_of(shown.nodes.begin(), shown.nodes.end(), [&](const EditorNode &n) {
                return n.slot >= 0 && gridRow(n.slot) == j.row && gridColumn(n.slot) >= j.gap;
            });
            if (after) continue;
            EditorGraphEdit edit{EditorGraphEdit::Kind::junction, j.instanceId, {}, -1, {}, {}};
            edit.gap = gridColumns;
            const auto token = p.readEditorState().editToken;
            accepted = token && p.requestEditorGraphEdit(edit, *token);
        }
        if (!accepted) std::fprintf(stderr, "  %s: no first edit accepted: %s\n", name.c_str(), p.lastError().c_str());
        CHECK(accepted);
        for (int i = 0; i < 2000 && p.readEditorState().editorBusy; ++i) {
            juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
            audio.clear(); p.processBlock(audio, midi);
        }
        {
            juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
            for (int i = 0; i < 3; ++i) { audio.clear(); p.processBlock(audio, midi); }
        }
        CHECK(p.lastError().empty());
        if (name == "join_points") {
            const auto now = p.readEditorState();
            CHECK(!now.junctions.empty());
            for (const auto &j : now.junctions) CHECK(j.stored);
            const auto again = now.editToken && !p.requestEditorGraphEdit({EditorGraphEdit::Kind::convert, {}, {}, -1, {}, {}}, *now.editToken);
            CHECK(again && p.lastError().find("already on tracks") != std::string::npos);
        }
        juce::MemoryBlock edited; p.getStateInformation(edited);
        const auto after = v9Render(std::string(static_cast<const char *>(edited.getData()), edited.getSize()));
        bool kept = after.size() == expected.size();
        for (std::size_t i = 0; kept && i < after.size(); ++i) kept = after[i] == expected[i];
        if (!kept) std::fprintf(stderr, "  %s: render after the first edit differs\n", name.c_str());
        CHECK(kept);
        // The saved routing is on tracks now: no shunt left.
        const auto decoded = decodeHostState(std::string(static_cast<const char *>(edited.getData()), edited.getSize()));
        CHECK(decoded);
        for (const auto &n : std::get<DawState>(decoded.value->core).committed.graph.nodes) CHECK(n.typeId != "utility.shunt");
        p.releaseResources();
    }
    CHECK(count == 9);
}
