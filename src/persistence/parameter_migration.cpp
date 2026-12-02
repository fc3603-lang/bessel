#include "parameter_migration.hpp"
#include "bessel/modules/amp_topologies.hpp"
#include "bessel/modules/drive_topologies.hpp"
#include "bessel/modules/effect_topologies.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/modules/retired_models.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace bessel {
namespace {
// A parameter's range and default as one schema defined it. Each step keeps both sides, so a
// module that changes again later still converts through the definitions of its time.
struct Definition {
    std::string_view id;
    float minimum, maximum, defaultValue;
    bool logarithmic{}; // Host positions on a log scale (ParameterDefinition::logarithmic).
};
// One module's parameter values, keyed by parameter ID.
using Values = std::map<std::string, float, std::less<>>;
struct TypeChange {
    std::string_view typeId;
    std::vector<Definition> before, after; // every parameter, older and newer schema
    // Turns a complete set of older values into a complete set of newer ones (rename, split,
    // unit change, new parameters). Null keeps the values.
    void (*convert)(Values &) = nullptr;
    // Older ID -> newer ID for parameters that only changed name (and maybe unit): host slots,
    // bindings and readback entries follow them instead of losing their target.
    std::vector<std::pair<std::string_view, std::string_view>> renamed{};
    // The module type after the step: empty keeps it. The node, its manifest entry and every
    // later step see the new one.
    std::string_view newType{};
    // As convert, for a change that depends on the type the values end on (schema 9 -> 10).
    void (*convertTo)(Values &, std::string_view type) = nullptr;
    std::string_view newId(std::string_view id) const {
        for (const auto &[from, to] : renamed)
            if (from == id)
                return to;
        return id;
    }
};

// The schema-2 drive parameters (drive starting at `amount`).
std::vector<Definition> driveAfter(float amount) {
    return {{"drive", 0, 10, amount}, {"low_cut", 20, 1000, 20}, {"tone", 0, 100, 50},
            {"level", -60, 24, 0},     {"input", 0, 1, 0},       {"bypass", 0, 1, 0}};
}
// Fraction -> percent, kept inside the newer range against float rounding.
void percent(Values &v, std::string_view id, float lo, float hi) {
    auto &x = v.at(std::string{id});
    x = std::clamp(x * 100, lo, hi);
}

// The catalogue heads' schema-9 defaults for the controls that differed by model (frozen: the
// live tables may change). Every other schema-9 head parameter had one default for all.
struct FrozenHead {
    std::string_view typeId;
    float gain, master, sag;
    int speaker;
};
constexpr std::array<FrozenHead, 57> frozenHeads{{
    {"head.m012", 2.5f, 4.0f, 35.0f, 1},
    {"head.m109", 2.5f, 4.0f, 35.0f, 1},
    {"head.m124", 2.5f, 4.0f, 35.0f, 1},
    {"head.m226", 2.5f, 4.0f, 35.0f, 1},
    {"head.m274", 2.5f, 4.0f, 35.0f, 1},
    {"head.m105", 4.0f, 4.0f, 35.0f, 1},
    {"head.m187", 4.0f, 4.0f, 35.0f, 1},
    {"head.m001", 4.0f, 6.0f, 55.0f, 1},
    {"head.m107", 4.0f, 6.0f, 55.0f, 1},
    {"head.m003", 4.0f, 6.0f, 55.0f, 1},
    {"head.m009", 5.0f, 6.0f, 55.0f, 1},
    {"head.m277", 5.0f, 6.0f, 55.0f, 1},
    {"head.m117", 2.5f, 6.0f, 45.0f, 1},
    {"head.m095", 4.0f, 6.0f, 45.0f, 1},
    {"head.m100", 4.0f, 6.0f, 45.0f, 1},
    {"head.m099", 5.0f, 6.0f, 45.0f, 1},
    {"head.m198", 4.0f, 6.0f, 45.0f, 1},
    {"head.m201", 5.0f, 6.0f, 45.0f, 1},
    {"head.m176", 2.5f, 6.0f, 35.0f, 2},
    {"head.m056", 4.0f, 6.0f, 35.0f, 2},
    {"head.m014", 5.0f, 6.0f, 35.0f, 2},
    {"head.m058", 5.5f, 6.0f, 35.0f, 2},
    {"head.m093", 5.5f, 6.0f, 35.0f, 2},
    {"head.m048", 6.5f, 6.0f, 35.0f, 2},
    {"head.m335", 6.0f, 6.0f, 35.0f, 2},
    {"head.m065", 6.5f, 6.0f, 35.0f, 2},
    {"head.m204", 2.5f, 5.0f, 30.0f, 2},
    {"head.m205", 5.5f, 5.0f, 30.0f, 2},
    {"head.m281", 2.5f, 5.0f, 30.0f, 1},
    {"head.m289", 5.5f, 5.0f, 30.0f, 1},
    {"head.m067", 5.0f, 5.0f, 30.0f, 1},
    {"head.m069", 6.5f, 5.0f, 30.0f, 2},
    {"head.m112", 5.0f, 5.0f, 25.0f, 2},
    {"head.m329", 5.0f, 5.0f, 25.0f, 2},
    {"head.m130", 5.5f, 5.0f, 25.0f, 2},
    {"head.m254", 5.5f, 5.0f, 25.0f, 1},
    {"head.m156", 6.5f, 5.0f, 25.0f, 2},
    {"head.m162", 6.5f, 5.0f, 25.0f, 2},
    {"head.m262", 6.5f, 5.0f, 25.0f, 2},
    {"head.m177", 6.5f, 5.0f, 25.0f, 2},
    {"head.m239", 5.5f, 3.0f, 25.0f, 2},
    {"head.m245", 5.5f, 3.0f, 15.0f, 2},
    {"head.m240", 6.5f, 3.0f, 15.0f, 2},
    {"head.m299", 6.5f, 3.0f, 15.0f, 2},
    {"head.m313", 6.5f, 3.0f, 15.0f, 2},
    {"head.m227", 6.5f, 3.0f, 15.0f, 2},
    {"head.m234", 6.5f, 3.0f, 15.0f, 2},
    {"head.m020", 6.5f, 3.0f, 15.0f, 2},
    {"head.m133", 6.5f, 3.0f, 15.0f, 2},
    {"head.m119", 6.5f, 3.0f, 15.0f, 2},
    {"head.m128", 6.5f, 3.0f, 15.0f, 2},
    {"head.m279", 2.5f, 5.0f, 25.0f, 0},
    {"head.m223", 2.5f, 5.0f, 25.0f, 0},
    {"head.m092", 2.5f, 5.0f, 25.0f, 0},
    {"head.m291", 2.5f, 5.0f, 25.0f, 0},
    {"head.m178", 2.5f, 5.0f, 0.0f, 1},
    {"head.m288", 2.5f, 5.0f, 30.0f, 1},
}};
const FrozenHead *frozenHead(std::string_view typeId) {
    for (const auto &h : frozenHeads)
        if (h.typeId == typeId) return &h;
    return nullptr;
}
std::vector<Definition> schema9Head(const FrozenHead &h) {
    return {{"input", -24, 24, 0},       {"gain", 0, 10, h.gain},     {"bass", 0, 10, 5},
            {"mid", 0, 10, 5},           {"treble", 0, 10, 5},        {"bright", 0, 1, 0},
            {"power", 0, 1, 1},          {"master", 0, 10, h.master}, {"presence", 0, 10, 5},
            {"depth", 0, 10, 3},         {"feedback", 0, 100, 50},    {"bias", -100, 100, 0},
            {"sag", 0, 100, h.sag},      {"speaker", 0, 2, static_cast<float>(h.speaker)},
            {"level", -60, 12, 0},       {"bypass", 0, 1, 0}};
}
// Definition IDs are views: the newer heads' IDs are kept for the program's life.
std::string_view storedId(const std::string &id) {
    static std::set<std::string, std::less<>> ids;
    return *ids.insert(id).first;
}
// Stored schema-9 head values onto a topology head (only chosen ones arrive: see Change::newer):
// a control the model has keeps its value; one it has not is dropped; every other control takes
// its default. Old Gain on a model with two jumped volumes sets both.
void headTo10(Values &v, std::string_view type) {
    if (!frozenHead(type)) return;
    const auto defs = topologyHeadParameters(type);
    Values out;
    for (const auto &p : defs) out[p.id] = p.defaultValue;
    const auto put = [&](std::string_view to, float value) {
        for (const auto &p : defs)
            if (p.id == to) out[p.id] = std::clamp(value, p.minimum, p.maximum);
    };
    for (const auto &[id, value] : v) {
        const auto to = topologyHeadParameterFrom9(type, id);
        if (to.empty()) continue;
        put(to, value);
        if (id == "gain" && to == "normal") put("bright_vol", value);
    }
    v = std::move(out);
}

// The catalogue drives' schema-9 defaults (frozen: the live tables may change). Every other
// schema-9 drive parameter had one default for all (Low cut off, Level 0 dB, Instrument input).
struct FrozenDrive {
    std::string_view typeId;
    float drive, tone;
};
constexpr std::array<FrozenDrive, 20> frozenDrives{{
    {"drive.m019", 3, 60}, {"drive.m080", 3, 60}, {"drive.m037", 4, 50}, {"drive.m008", 4, 50}, {"drive.m076", 4, 50},
    {"drive.m074", 5, 50}, {"drive.m071", 5, 50}, {"drive.m034", 5, 50}, {"drive.m083", 5, 50}, {"drive.m015", 6, 50},
    {"drive.m059", 6, 50}, {"drive.m013", 6, 50}, {"drive.m072", 6, 50}, {"drive.m021", 7, 50}, {"drive.m053", 7, 50},
    {"drive.m048", 7, 50}, {"drive.m007", 4, 50}, {"drive.m045", 4, 50}, {"drive.m075", 4, 50}, {"drive.m006", 4, 50},
}};
const FrozenDrive *frozenDrive(std::string_view typeId) {
    for (const auto &d : frozenDrives)
        if (d.typeId == typeId) return &d;
    return nullptr;
}
std::vector<Definition> schema9Drive(const FrozenDrive &d) {
    return {{"drive", 0, 10, d.drive}, {"low_cut", 20, 1000, 20}, {"tone", 0, 100, d.tone},
            {"level", -60, 24, 0},     {"input", 0, 1, 0},        {"bypass", 0, 1, 0}};
}
// Stored schema-9 drive values onto a topology drive, as headTo10 does for heads.
void driveTo10(Values &v, std::string_view type) {
    if (!frozenDrive(type)) return;
    const auto defs = topologyDriveParameters(type);
    Values out;
    for (const auto &p : defs) out[p.id] = p.defaultValue;
    for (const auto &[id, value] : v) {
        const auto to = topologyDriveParameterFrom9(type, id);
        for (const auto &p : defs)
            if (!to.empty() && p.id == to) out[p.id] = std::clamp(value, p.minimum, p.maximum);
    }
    v = std::move(out);
}

// The catalogue compressors, tremolos, phasers and reverbs whose controls changed in 3C: their
// schema-9 parameters and defaults (frozen: the preset and model tables may change).
struct FrozenEffect {
    std::string_view typeId;
    std::array<float, 6> defaults; // In the order of schema9Effect's parameters for its module.
};
constexpr std::array<FrozenEffect, 25> frozenEffects{{
    {"dynamics.compressor.m001", {-20, 4, 10, 120, 4}}, {"dynamics.compressor.m006", {-14, 2, 30, 300, 2}},
    {"dynamics.compressor.m008", {-26, 3, 2, 80, 6}},   {"dynamics.compressor.m014", {-20, 8, .5f, 60, 6}},
    {"dynamics.compressor.m016", {-20, 4, 10, 800, 4}}, {"dynamics.compressor.m017", {-18, 3, 25, 900, 4}},
    {"dynamics.compressor.m009", {-35, 20, 3, 600, 14}}, {"dynamics.compressor.m015", {-28, 6, 6, 350, 8}},
    {"dynamics.compressor.m019", {-30, 8, 10, 250, 9}}, {"dynamics.compressor.m005", {-32, 12, 15, 500, 12}},
    {"modulation.tremolo.m001", {0, 3.5f, 0, 55, 0}},   {"modulation.tremolo.m002", {0, 5, 0, 40, 0}},
    {"modulation.tremolo.m003", {0, 3.5f, 1, 60, 180}}, {"modulation.tremolo.m004", {1, 1, 0, 80, 0}},
    {"modulation.tremolo.m005", {0, 4.5f, 1, 60, 0}},   {"modulation.tremolo.m006", {0, 6, 2, 50, 0}},
    {"modulation.tremolo.m007", {0, 5, 2, 70, 0}},
    {"modulation.phaser.m003", {0, .5f, 600, 70, 0, 50}}, {"modulation.phaser.m004", {1, .5f, 650, 70, 0, 50}},
    {"modulation.phaser.m006", {1, 3, 500, 55, 0, 50}},  {"modulation.phaser.m017", {1, 3.5f, 600, 60, 15, 50}},
    {"reverb.m071", {4, 2, 45, -20, 150, 25}},  {"reverb.m077", {4, 2, 57, -20, 150, 25}},
    {"reverb.m046", {10, 1.3f, 30, -18, 120, 22}}, {"reverb.m042", {10, 2, 15, -18, 120, 22}},
}};
const FrozenEffect *frozenEffect(std::string_view typeId) {
    for (const auto &e : frozenEffects)
        if (e.typeId == typeId) return &e;
    return nullptr;
}
std::vector<Definition> schema9Effect(const FrozenEffect &e) {
    const auto &d = e.defaults;
    if (e.typeId.starts_with("dynamics.compressor"))
        return {{"threshold", -80, 0, d[0]}, {"ratio", 1, 20, d[1]}, {"attack", .1f, 200, d[2]},
                {"release", 5, 2000, d[3]},  {"makeup", -24, 24, d[4]}, {"bypass", 0, 1, 0}};
    if (e.typeId.starts_with("modulation.tremolo"))
        return {{"mode", 0, 1, d[0]}, {"rate", .05f, 20, d[1]}, {"waveform", 0, 2, d[2]},
                {"depth", 0, 100, d[3]}, {"phase", 0, 180, d[4]}, {"bypass", 0, 1, 0}};
    if (e.typeId.starts_with("modulation.phaser"))
        return {{"stages", 0, 4, d[0]}, {"rate", .05f, 10, d[1]}, {"centre", 100, 4000, d[2]},
                {"depth", 0, 100, d[3]}, {"feedback", -90, 90, d[4]}, {"mix", 0, 100, d[5]}, {"bypass", 0, 1, 0}};
    return {{"predelay", 0, 250, d[0]}, {"decay", .2f, 20, d[1]}, {"damping", 0, 100, d[2]},
            {"early", -60, 0, d[3]},  {"low_cut", 20, 500, d[4]}, {"mix", 0, 100, d[5]}, {"bypass", 0, 1, 0}};
}
// Stored schema-9 values onto the model's 3C controls, as headTo10 does for heads.
void effectTo10(Values &v, std::string_view type) {
    if (!frozenEffect(type)) return;
    const auto defs = effectParameters(type);
    Values out;
    for (const auto &p : defs) out[p.id] = p.defaultValue;
    for (const auto &[id, value] : v) {
        const auto to = catalogueEffectParameterFrom9(type, id);
        for (const auto &p : defs)
            if (!to.empty() && p.id == to) out[p.id] = std::clamp(value, p.minimum, p.maximum);
    }
    v = std::move(out);
}

// Changes made by the step from `from` to `from + 1`.
const std::vector<TypeChange> &step(std::uint32_t from) {
    // 1 -> 2: Compressor takes the parameter index ranges and defaults. Every schema-1 value
    // fits the wider ranges, so values stay; only defaults and host positions move.
    static const std::vector<TypeChange> one{
        {"dynamics.compressor",
         {{"threshold", -60, 0, -24},
          {"ratio", 1, 20, 4},
          {"attack", .1f, 100, 10},
          {"release", 10, 1000, 150},
          {"makeup", 0, 24, 0},
          {"bypass", 0, 1, 0}},
         {{"threshold", -80, 0, -18},
          {"ratio", 1, 20, 3},
          {"attack", .1f, 200, 20},
          {"release", 5, 2000, 100},
          {"makeup", -24, 24, 0},
          {"bypass", 0, 1, 0}}}};
    // 2 -> 3: the other modules take the parameter index.
    static const std::vector<TypeChange> two{
        // Gate gains an Expander mode (the new default); old gates stay gates.
        {"dynamics.gate",
         {{"threshold", -90, 0, -55}, {"attack", .1f, 50, 1}, {"hold", 0, 500, 50},
          {"release", 5, 1000, 120}, {"bypass", 0, 1, 0}},
         {{"mode", 0, 1, 1}, {"threshold", -90, 0, -55}, {"ratio", 1, 20, 4},
          {"attack", .1f, 100, 2}, {"hold", 0, 1000, 40}, {"release", 1, 3000, 150},
          {"bypass", 0, 1, 0}},
         [](Values &v) {
             v["mode"] = 0;
             v["ratio"] = 4;
         }},
        // Delay: "sync" (0 off, 1/4, 1/8 dotted, 1/8, 1/8 triplet, 1/16) splits into a Free/Sync
        // mode and a division (1/16, 1/8, 1/8 dotted, 1/4, 1/2, 1/8 triplet); fractions become
        // percent; the new repeat high cut starts off (its top value).
        {"delay.digital",
         {{"time", 1, 2000, 350}, {"feedback", 0, .95f, .35f}, {"mix", 0, 1, .3f},
          {"sync", 0, 5, 0}, {"bypass", 0, 1, 0}},
         {{"mode", 0, 1, 0}, {"time", 1, 4000, 375}, {"division", 0, 5, 2},
          {"feedback", 0, 98, 30}, {"high_cut", 200, 20000, 6000}, {"mix", 0, 100, 20},
          {"bypass", 0, 1, 0}},
         [](Values &v) {
             constexpr float division[] = {2, 3, 2, 1, 5, 0};
             const auto sync = static_cast<int>(std::lround(std::clamp(v.at("sync"), 0.f, 5.f)));
             v.erase("sync");
             v["mode"] = sync > 0 ? 1.f : 0.f;
             v["division"] = division[sync];
             percent(v, "feedback", 0, 98);
             percent(v, "mix", 0, 100);
             v["high_cut"] = 20000;
         }},
        // Chorus gains voices and a left/right phase; the old one is one voice at 90 degrees.
        // Depth in ms becomes percent of 5 ms.
        {"modulation.chorus",
         {{"rate", .05f, 10, .8f}, {"depth", 0, 5, 2}, {"mix", 0, 1, .5f}, {"bypass", 0, 1, 0}},
         {{"voices", 1, 4, 2}, {"rate", .05f, 10, .6f}, {"depth", 0, 100, 25},
          {"phase", 0, 180, 90}, {"mix", 0, 100, 25}, {"bypass", 0, 1, 0}},
         [](Values &v) {
             v["voices"] = 1;
             v["phase"] = 90;
             v.at("depth") = std::clamp(v.at("depth") * 20, 0.f, 100.f);
             percent(v, "mix", 0, 100);
         }},
        // Phaser gains a stage count (index 1 = four, as before) and a mix (50 % as before).
        {"modulation.phaser",
         {{"rate", .05f, 10, .5f}, {"depth", 0, 1, .7f}, {"centre", 200, 2000, 600},
          {"feedback", 0, .9f, .3f}, {"bypass", 0, 1, 0}},
         {{"stages", 0, 4, 1}, {"rate", .05f, 10, .4f}, {"centre", 100, 4000, 800},
          {"depth", 0, 100, 60}, {"feedback", -90, 90, 20}, {"mix", 0, 100, 50},
          {"bypass", 0, 1, 0}},
         [](Values &v) {
             v["stages"] = 1;
             v["mix"] = 50;
             percent(v, "depth", 0, 100);
             percent(v, "feedback", -90, 90);
         }},
        // Flanger gains a mix (50 % as before).
        {"modulation.flanger",
         {{"rate", .05f, 5, .3f}, {"depth", 0, 1, .7f}, {"delay", .5f, 5, 2},
          {"feedback", -.9f, .9f, .5f}, {"bypass", 0, 1, 0}},
         {{"delay", .2f, 15, 3}, {"rate", .02f, 10, .2f}, {"depth", 0, 100, 40},
          {"feedback", -95, 95, 25}, {"mix", 0, 100, 50}, {"bypass", 0, 1, 0}},
         [](Values &v) {
             v["mix"] = 50;
             percent(v, "depth", 0, 100);
             percent(v, "feedback", -95, 95);
         }},
        // Reverb: damping in Hz becomes percent on the 20 kHz -> 1 kHz log scale; the new early
        // reflections and wet low cut start off (their bottom values); mix becomes percent.
        {"reverb.room",
         {{"decay", .2f, 10, 1.8f}, {"damping", 1000, 16000, 6000}, {"predelay", 0, 200, 10},
          {"mix", 0, 1, .25f}, {"bypass", 0, 1, 0}},
         {{"predelay", 0, 250, 20}, {"decay", .2f, 20, 1.8f}, {"damping", 0, 100, 45},
          {"early", -60, 0, -9}, {"low_cut", 20, 500, 100}, {"mix", 0, 100, 20},
          {"bypass", 0, 1, 0}},
         [](Values &v) {
             auto &d = v.at("damping");
             d = std::clamp(static_cast<float>(100 * std::log(d / 20000.0) / std::log(1000.0 / 20000.0)), 0.f, 100.f);
             v["early"] = -60;
             v["low_cut"] = 20;
             percent(v, "mix", 0, 100);
         }},
        // Tremolo gains auto-pan, waveform and phase; the old one is a sine tremolo at 0 degrees.
        {"modulation.tremolo",
         {{"rate", .5f, 20, 5}, {"depth", 0, 1, .6f}, {"bypass", 0, 1, 0}},
         {{"mode", 0, 1, 0}, {"rate", .05f, 20, 4}, {"waveform", 0, 2, 0}, {"depth", 0, 100, 50},
          {"phase", 0, 180, 0}, {"bypass", 0, 1, 0}},
         [](Values &v) {
             v["mode"] = 0;
             v["waveform"] = 0;
             v["phase"] = 0;
             percent(v, "depth", 0, 100);
         }},
        // Drive models share drive 0-10, low cut (new, off at 20 Hz), tone 0-100 % dark to bright
        // and level -60..+24 dB. Overdrive drive was 0-36 dB (3.6 dB a step) and tone
        // 500 Hz-12 kHz (log); the mid boost's tone was 0-10; the hard clipper's "distortion" and
        // "filter" (0-10, dark at 10) become drive and tone; the fuzz's "fuzz" becomes drive and its
        // tone 1-10 kHz (log) percent.
        {"drive.overdrive",
         {{"drive", 0, 36, 15}, {"tone", 500, 12000, 4000}, {"level", -30, 6, 0}, {"input", 0, 1, 0},
          {"bypass", 0, 1, 0}},
         driveAfter(3),
         [](Values &v) {
             v.at("drive") = std::clamp(v.at("drive") / 3.6f, 0.f, 10.f);
             auto &t = v.at("tone");
             t = std::clamp(static_cast<float>(100 * std::log(t / 500.0) / std::log(24.0)), 0.f, 100.f);
             v["low_cut"] = 20;
         }},
        {"drive.mid_boost",
         {{"drive", 0, 10, 5}, {"tone", 0, 10, 5}, {"level", -30, 6, 0}, {"input", 0, 1, 0},
          {"bypass", 0, 1, 0}},
         driveAfter(5),
         [](Values &v) {
             v.at("tone") = std::clamp(v.at("tone") * 10, 0.f, 100.f);
             v["low_cut"] = 20;
         }},
        {"drive.hard_clip",
         {{"distortion", 0, 10, 6}, {"filter", 0, 10, 4}, {"level", -30, 6, 0}, {"input", 0, 1, 0},
          {"bypass", 0, 1, 0}},
         driveAfter(6),
         [](Values &v) {
             v["drive"] = v.at("distortion");
             v["tone"] = std::clamp(100 - v.at("filter") * 10, 0.f, 100.f);
             v.erase("distortion");
             v.erase("filter");
             v["low_cut"] = 20;
         },
         {{"distortion", "drive"}, {"filter", "tone"}}},
        {"drive.fuzz",
         {{"fuzz", 0, 10, 7}, {"tone", 1000, 10000, 5000}, {"level", -30, 6, 0}, {"input", 0, 1, 0},
          {"bypass", 0, 1, 0}},
         driveAfter(7),
         [](Values &v) {
             v["drive"] = v.at("fuzz");
             v.erase("fuzz");
             auto &t = v.at("tone");
             t = std::clamp(static_cast<float>(100 * std::log10(t / 1000.0)), 0.f, 100.f);
             v["low_cut"] = 20;
         },
         {{"fuzz", "drive"}}}};
    // 4 -> 5: the 3-band EQ becomes a Parametric EQ that sounds the same: band 1 its low shelf
    // (150 Hz), band 2 its mid peak (Q 0.8), band 3 its high shelf (4 kHz), bands 4-5 off.
    static const std::vector<Definition> peq = [] {
        static const std::array<std::array<std::string, 6>, 5> names = [] {
            std::array<std::array<std::string, 6>, 5> n;
            for (int b = 0; b < 5; ++b)
                for (int k = 0; k < 6; ++k)
                    n[b][k] = "b" + std::to_string(b + 1) + "_" +
                              std::array<const char *, 6>{"on", "type", "freq", "q", "gain", "slope"}[k];
            return n;
        }();
        constexpr std::array<float, 5> hz{80, 250, 800, 2500, 8000};
        std::vector<Definition> d;
        for (int b = 0; b < 5; ++b) {
            d.push_back({names[b][0], 0, 1, 1});
            d.push_back({names[b][1], 0, 4, 0});
            d.push_back({names[b][2], 20, 20000, hz[b], true});
            d.push_back({names[b][3], .2f, 16, 1});
            d.push_back({names[b][4], -18, 18, 0});
            d.push_back({names[b][5], 0, 1, 0});
        }
        d.push_back({"bypass", 0, 1, 0});
        return d;
    }();
    static const std::vector<TypeChange> four{
        {"eq.three_band",
         {{"low", -15, 15, 0}, {"mid", -15, 15, 0}, {"mid_freq", 200, 5000, 800}, {"high", -15, 15, 0},
          {"bypass", 0, 1, 0}},
         peq,
         [](Values &v) {
             const float low = v.at("low"), mid = v.at("mid"), midHz = v.at("mid_freq"), high = v.at("high");
             for (const auto *old : {"low", "mid", "mid_freq", "high"}) v.erase(old);
             const std::array<std::array<float, 6>, 5> bands{{{1, 1, 150, 1, low, 0},
                                                              {1, 0, midHz, .8f, mid, 0},
                                                              {1, 2, 4000, 1, high, 0},
                                                              {0, 0, 2500, 1, 0, 0},
                                                              {0, 0, 8000, 1, 0, 0}}};
             constexpr std::array<const char *, 6> names{"on", "type", "freq", "q", "gain", "slope"};
             for (std::size_t b = 0; b < 5; ++b)
                 for (std::size_t k = 0; k < 6; ++k)
                     v["b" + std::to_string(b + 1) + "_" + names[k]] = bands[b][k];
         },
         {{"low", "b1_gain"}, {"mid", "b2_gain"}, {"mid_freq", "b2_freq"}, {"high", "b3_gain"}},
         "eq.parametric"}};
    // 9 -> 10: the catalogue heads, drives and (3C) compressors, tremolos, phasers and reverbs
    // take their own controls (amp_topologies.hpp, drive_topologies.hpp, effect_topologies.hpp). A
    // dropped model of theirs (retired_models.hpp) changes type here too, to the kept model it
    // opened as.
    static const std::vector<TypeChange> nine = [] {
        std::vector<TypeChange> out;
        const auto add = [&](std::string_view from, std::string_view to) {
            const auto *f = frozenHead(to);
            if (!f || !isTopologyHead(to)) return;
            TypeChange c{from, schema9Head(*f), {}, nullptr, {}, from == to ? std::string_view{} : to, headTo10};
            for (const auto &p : topologyHeadParameters(to)) {
                const auto *d = &p;
                c.after.push_back({storedId(d->id), d->minimum, d->maximum, d->defaultValue, d->logarithmic});
            }
            for (const auto &d : c.before)
                if (const auto id = topologyHeadParameterFrom9(to, d.id); !id.empty() && id != d.id) c.renamed.push_back({d.id, id});
            out.push_back(std::move(c));
        };
        for (const auto &h : frozenHeads) add(h.typeId, h.typeId);
        for (const auto &r : retiredHeadModels()) add(r.typeId, r.replacement);
        // The catalogue drives likewise (3B); a dropped drive model changes type here too.
        const auto addDrive = [&](std::string_view from, std::string_view to) {
            const auto *f = frozenDrive(to);
            if (!f || !isTopologyDrive(to)) return;
            TypeChange c{from, schema9Drive(*f), {}, nullptr, {}, from == to ? std::string_view{} : to, driveTo10};
            for (const auto &p : topologyDriveParameters(to))
                c.after.push_back({storedId(p.id), p.minimum, p.maximum, p.defaultValue, p.logarithmic});
            for (const auto &d : c.before)
                if (const auto id = topologyDriveParameterFrom9(to, d.id); !id.empty() && id != d.id) c.renamed.push_back({d.id, id});
            out.push_back(std::move(c));
        };
        for (const auto &d : frozenDrives) addDrive(d.typeId, d.typeId);
        for (const auto &r : retiredDriveModels()) addDrive(r.typeId, r.replacement);
        // The catalogue compressors, tremolos, phasers and reverbs with their own controls (3C);
        // a dropped model of theirs changes type here too. (The delays only gained controls.)
        const auto addEffect = [&](std::string_view from, std::string_view to) {
            const auto *f = frozenEffect(to);
            if (!f) return;
            TypeChange c{from, schema9Effect(*f), {}, nullptr, {}, from == to ? std::string_view{} : to, effectTo10};
            for (const auto &p : effectParameters(to))
                c.after.push_back({storedId(p.id), p.minimum, p.maximum, p.defaultValue, p.logarithmic});
            for (const auto &d : c.before)
                if (const auto id = catalogueEffectParameterFrom9(to, d.id); !id.empty() && id != d.id) c.renamed.push_back({d.id, id});
            out.push_back(std::move(c));
        };
        for (const auto &e : frozenEffects) addEffect(e.typeId, e.typeId);
        for (const auto &r : retiredEffectModels()) addEffect(r.typeId, r.replacement);
        return out;
    }();
    static const std::vector<TypeChange> none;
    // 3 -> 4 adds the Control Map (ControlDocument::bindings), read as empty: no value changes.
    // 5 -> 6 adds AssetReference::role, read as empty (every older file is a node's main one).
    // 6 -> 7 adds Channels, Scene Ignore / Revert, Modifiers, macro maps and Scene MIDI; 7 -> 8
    // the Performance page: all read as empty or off. 8 -> 9 adds the IN / OUT rows
    // (RigDocument::inputRows / outputRows), read as each pair on its own row.
    return from == 1 ? one : from == 2 ? two : from == 4 ? four : from == 9 ? nine : none;
}

const Definition *find(const std::vector<Definition> &defs, std::string_view id) {
    auto d = std::find_if(defs.begin(), defs.end(), [&](const Definition &x) { return x.id == id; });
    return d == defs.end() ? nullptr : &*d;
}

using Types = std::map<std::string, std::string, std::less<>>; // instance ID -> type ID
Types typesOf(const RigPreset &p) {
    Types types;
    for (const auto &n : p.graph.nodes)
        types.emplace(n.instanceId, n.typeId);
    return types;
}

// Stored values for one instance, taken out of a value list, and put back.
Values take(const std::vector<ParameterValue> &list, std::string_view instance) {
    Values out;
    for (const auto &v : list)
        if (v.address.instanceId == instance)
            out[v.address.parameterId] = v.value;
    return out;
}
void put(std::vector<ParameterValue> &list, std::string_view instance, const Values &values) {
    std::erase_if(list, [&](const ParameterValue &v) { return v.address.instanceId == instance; });
    for (const auto &[id, value] : values)
        list.push_back({{std::string{instance}, id}, value});
}

// One instance's conversion through one TypeChange.
struct Change {
    const TypeChange &c;
    std::string_view instance;
    Values base; // older stored base values
    // Older stored values over older defaults, converted to a complete newer set.
    // A change by type (schema 9 -> 10 heads) sees only what was chosen: a value not stored, or
    // stored at the older default (saved files hold every value), takes the newer design's
    // default. `literal` (a binding end, a host position) converts as stored, so ranges keep
    // their order.
    Values newer(const Values &stored, std::string_view literal = {}) const {
        Values all;
        if (!c.convertTo)
            for (const auto &d : c.before)
                all[std::string{d.id}] = d.defaultValue;
        for (const auto &[id, v] : stored) {
            const auto *d = c.convertTo && id != literal ? find(c.before, id) : nullptr;
            if (!d || d->defaultValue != v)
                all[id] = v;
        }
        if (c.convert)
            c.convert(all);
        if (c.convertTo)
            c.convertTo(all, c.newType.empty() ? c.typeId : c.newType);
        return all;
    }
    Values over(const Values &stored, std::string_view literal = {}) const {
        auto merged = base;
        for (const auto &[id, v] : stored)
            merged[id] = v;
        return newer(merged, literal);
    }
    // What a partial set (a Scene, a Stomp) keeps after conversion: values that now differ
    // from the converted base, those it stored before, or all of them if it was complete.
    Values partial(const Values &stored) const {
        if (stored.empty())
            return {};
        const auto b = newer(base), all = over(stored);
        const bool complete = std::all_of(c.before.begin(), c.before.end(), [&](const Definition &d) {
            return stored.contains(d.id);
        });
        // IDs the partial set stored, under their newer names; a stored older parameter that a
        // step splits pins everything the split produced from it (mode and division from sync).
        Values pinned;
        for (const auto &[id, v] : stored)
            pinned[std::string{c.newId(id)}] = v;
        // (A head control a model drops is not a split: nothing is pinned for it.)
        const bool split = !c.convertTo && std::any_of(stored.begin(), stored.end(), [&](const auto &e) {
            return !find(c.after, c.newId(e.first));
        });
        Values out;
        for (const auto &[id, v] : all)
            if (complete || pinned.contains(id) || b.at(id) != v || (split && !find(c.before, id)))
                out[id] = v;
        return out;
    }
    // One parameter set to `value`, the rest at the base, read under its newer ID; nothing
    // if the step removes it.
    std::optional<float> one(std::string_view id, float value) const {
        const auto all = over({{std::string{id}, value}}, id);
        auto v = all.find(c.newId(id));
        return v == all.end() ? std::nullopt : std::optional{v->second};
    }
    // A binding range on a parameter the step removes is dropped.
    bool target(BindingTarget &t) const {
        if (t.address.instanceId != instance)
            return true;
        auto lo = one(t.address.parameterId, t.minimum);
        auto hi = one(t.address.parameterId, t.maximum);
        if (!lo || !hi)
            return false;
        t.minimum = *lo;
        t.maximum = *hi;
        // Onto a log parameter from a linear one: keep the linear sweep.
        const auto *before = find(c.before, t.address.parameterId);
        const auto *after = find(c.after, c.newId(t.address.parameterId));
        if (after && after->logarithmic && !(before && before->logarithmic)) t.linear = true;
        t.address.parameterId = std::string{c.newId(t.address.parameterId)};
        return true;
    }
    // A Performance-page control's limits convert as a binding range does.
    bool range(PerformanceControl &pc) const {
        if (pc.address.instanceId != instance)
            return true;
        auto lo = one(pc.address.parameterId, pc.minimum);
        auto hi = one(pc.address.parameterId, pc.maximum);
        if (!lo || !hi)
            return false;
        pc.minimum = std::min(*lo, *hi);
        pc.maximum = std::max(*lo, *hi);
        pc.address.parameterId = std::string{c.newId(pc.address.parameterId)};
        return true;
    }
    // A host position is a 0-1 place on the parameter's range; keep the value it pointed at.
    // A slot on a parameter the step removes keeps its place but loses its target.
    void position(HostSlot &slot) const {
        const auto &id = slot.address.parameterId;
        const float n = slot.normalizedValue;
        const auto *old = find(c.before, id);
        if (slot.address.instanceId != instance || !old || !(n >= 0 && n <= 1))
            return; // An invalid position is left for validation to reject.
        const auto *d = find(c.after, c.newId(id));
        auto value = one(id, old->logarithmic ? old->minimum * std::pow(old->maximum / old->minimum, n)
                                              : old->minimum + n * (old->maximum - old->minimum));
        if (!d || !value) {
            slot.targetValid = false;
            return;
        }
        slot.address.parameterId = std::string{d->id};
        if (d->logarithmic && d->minimum > 0 && *value > 0)
            slot.normalizedValue = std::clamp(
                static_cast<float>(std::log(*value / d->minimum) / std::log(d->maximum / d->minimum)), 0.f, 1.f);
        else if (d->maximum != d->minimum)
            slot.normalizedValue =
                std::clamp((*value - d->minimum) / (d->maximum - d->minimum), 0.f, 1.f);
    }
    // Stored values plus any converted value that differs from the newer default.
    Values stored() const {
        Values out;
        for (const auto &[id, v] : newer(base)) {
            const auto *d = find(c.after, id);
            if (base.contains(id) || (d && d->defaultValue != v))
                out[id] = v;
        }
        return out;
    }
};

struct Step {
    const std::vector<TypeChange> &changes;
    const Types &types;
    const TypeChange *changeFor(std::string_view type) const {
        for (const auto &c : changes)
            if (c.typeId == type)
                return &c;
        return nullptr;
    }
    void document(ControlDocument &doc) const {
        for (const auto &[instance, type] : types) {
            const auto *c = changeFor(type);
            if (!c)
                continue;
            // A host slot on a parameter the step removes can no longer drive it; its value goes
            // into the base first, so the converted parameters keep the sound it set.
            // It also overrode every Scene and Stomp value of that parameter, so those go too.
            auto base = take(doc.baseValues, instance);
            std::vector<std::string> folded;
            for (const auto &slot : doc.hostSlots) {
                const auto *old = find(c->before, slot.address.parameterId);
                const float n = slot.normalizedValue;
                if (slot.occupied && slot.targetValid && slot.address.instanceId == instance && old &&
                    !find(c->after, c->newId(old->id)) && n >= 0 && n <= 1) {
                    base[slot.address.parameterId] = old->logarithmic
                        ? old->minimum * std::pow(old->maximum / old->minimum, n)
                        : old->minimum + n * (old->maximum - old->minimum);
                    folded.push_back(slot.address.parameterId);
                }
            }
            const auto unfolded = [&](Values v) {
                for (const auto &id : folded)
                    v.erase(id);
                return v;
            };
            const Change change{*c, instance, base};
            for (auto &scene : doc.scenes) {
                put(scene.values, instance, change.partial(unfolded(take(scene.values, instance))));
                std::erase_if(scene.bindings,
                              [&](ControlBinding &b) { return !change.target(b.target); });
            }
            for (auto &stomp : doc.stomps)
                put(stomp.onValues, instance, change.partial(unfolded(take(stomp.onValues, instance))));
            for (auto &m : doc.macros)
                std::erase_if(m.targets, [&](BindingTarget &t) { return !change.target(t); });
            // Channels (schema 7) are partial sets like Scenes; Modifier targets are binding
            // targets; a Performance-page control follows its parameter or goes with it.
            for (auto &set : doc.channels)
                if (set.instanceId == instance)
                    for (auto &list : set.values) put(list, instance, change.partial(unfolded(take(list, instance))));
            for (auto &m : doc.modifiers)
                std::erase_if(m.targets, [&](BindingTarget &t) { return !change.target(t); });
            std::erase_if(doc.performance, [&](PerformanceControl &pc) { return !change.range(pc); });
            std::erase_if(doc.bindings, [&](ControlBinding &b) { return !change.target(b.target); });
            for (auto &slot : doc.hostSlots)
                change.position(slot);
            put(doc.baseValues, instance, change.stored());
        }
    }
    // Readback values; a parameter the step adds is left out and takes the document's value.
    void state(ControlState &s) const {
        for (const auto &[instance, type] : types) {
            const auto *c = changeFor(type);
            if (!c)
                continue;
            Values base, effective, scene;
            for (const auto &p : s.parameters)
                if (p.address.instanceId == instance) {
                    base[p.address.parameterId] = p.baseValue;
                    effective[p.address.parameterId] = p.effectiveValue;
                    if (p.sceneValue)
                        scene[p.address.parameterId] = *p.sceneValue;
                }
            const Change change{*c, instance, base};
            const auto newBase = change.newer(base), newEffective = change.newer(effective),
                       newScene = change.over(scene);
            std::erase_if(s.parameters, [&](ParameterReadback &p) {
                if (p.address.instanceId != instance)
                    return false;
                const auto id = std::string{c->newId(p.address.parameterId)};
                if (!newEffective.contains(id))
                    return true;
                p.address.parameterId = id;
                p.baseValue = newBase.at(id);
                p.effectiveValue = newEffective.at(id);
                if (p.sceneValue)
                    *p.sceneValue = newScene.at(id);
                return false;
            });
            // Binding readback follows renames; one on a removed parameter went with its binding.
            std::erase_if(s.bindings, [&](BindingReadback &b) {
                if (b.address.instanceId != instance)
                    return false;
                const auto id = std::string{c->newId(b.address.parameterId)};
                if (!find(c->after, id))
                    return true;
                b.address.parameterId = id;
                return false;
            });
        }
    }
};
bool known(std::uint32_t schema) { return schema >= 1 && schema < currentPresetSchema; }

// The types after one step: renamed types in the map (for the next step), and on the nodes and
// manifest of a preset when one is given.
void retype(const std::vector<TypeChange> &changes, Types &types, RigPreset *p) {
    for (const auto &c : changes) {
        if (c.newType.empty()) continue;
        for (auto &[instance, type] : types)
            if (type == c.typeId) type = std::string{c.newType};
        if (!p) continue;
        for (auto &n : p->graph.nodes)
            if (n.typeId == c.typeId) n.typeId = std::string{c.newType};
        for (auto &m : p->modules)
            if (m.typeId == c.typeId) m.typeId = std::string{c.newType};
    }
}
} // namespace

bool migratePreset(RigPreset &p) {
    if (!known(p.schemaVersion))
        return false;
    auto types = typesOf(p);
    for (; known(p.schemaVersion); ++p.schemaVersion) {
        const auto &changes = step(p.schemaVersion);
        Step{changes, types}.document(p.controls);
        retype(changes, types, &p);
    }
    return true;
}
bool migrateDawState(DawState &d) {
    // The applied frame belongs to the committed rig and was written with its schema.
    auto types = typesOf(d.committed);
    const bool older = known(d.committed.schemaVersion);
    for (auto schema = d.committed.schemaVersion; known(schema); ++schema) {
        const auto &changes = step(schema);
        Step s{changes, types};
        s.document(d.applied.document);
        s.state(d.applied.state);
        retype(changes, types, nullptr);
    }
    // A control source whose every binding went with a removed parameter leaves the readback too.
    if (older) {
        std::set<std::string, std::less<>> used;
        for (const auto &scene : d.applied.document.scenes)
            for (const auto &b : scene.bindings)
                used.insert(b.sourceId);
        for (const auto &b : d.applied.document.bindings) // The Control Map's (schema 4).
            used.insert(b.sourceId);
        std::erase_if(d.applied.state.sources, [&](const SourceReadback &x) { return !used.contains(x.id); });
    }
    bool changed = migratePreset(d.committed);
    if (d.recoveryDraft)
        changed = migratePreset(*d.recoveryDraft) || changed;
    return changed;
}
} // namespace bessel
