// Drive topologies (Phase 3B): eight circuit cores for the 20 catalogue drives, each model with
// its own panel. Circuit and voicing designs only: none is an emulation of, or has been compared
// with, any particular pedal.
//
// Signal flow (per channel): Expert input (instrument / line) -> Expert low cut (a one-pole
// high-pass, 20 Hz at its lowest) -> the core's linear pre stages -> its gain and clipping at 4x
// (8x for the hard clippers), with the filters that sit inside a clipping loop or between
// clipping stages running at that rate -> the core's tone and post stages -> DC block -> output
// level. A clipping core's output is scaled so a driveReferencePeak sine leaves at about its own
// peak whatever the drive (worked out on the static curves, the fixed filters not counted); the
// boosts get louder with their gain.
#include "bessel/modules/drive_topologies.hpp"
#include "bessel/modules/drive_models.hpp"
#include "bessel/modules/effects.hpp"
#include "effect_core.hpp"

#include <cmath>
#include <stdexcept>
#include <string>

namespace bessel {
namespace {
using namespace fx;

// ---------------------------------------------------------------- controls
enum Ctl : std::uint8_t {
    cGain, cDrive, cDistortion, cFuzz, cSustain, cBoost, // How hard the clipper (or boost) is driven.
    cLevel, cVolume, cOutput,                              // Output level.
    cTone, cFilter, cBass, cTreble, cBassCut, cTrebleCut, cLow, cLowPeak, cHighPeak, cLoMid, cHiMid, cPresence, cBright,
    cAttack, cGate, cHpLp, cGrunt, cAttackSw, cBlend, cSaturation, cSampleRate, cBits, cMix, ctlCount
};
struct CtlDef {
    std::string_view id, unit;
    float minimum, maximum, defaultValue;
    bool discrete, logarithmic;
};
constexpr std::array<CtlDef, ctlCount> ctls{{
    {"gain", "ratio", 0, 10, 5, false, false},       {"drive", "ratio", 0, 10, 5, false, false},
    {"distortion", "ratio", 0, 10, 5, false, false}, {"fuzz", "ratio", 0, 10, 5, false, false},
    {"sustain", "ratio", 0, 10, 5, false, false},    {"boost", "ratio", 0, 10, 5, false, false},
    {"level", "dB", driveLevelMinimumDb, driveLevelMaximumDb, 0, false, false},
    {"volume", "dB", driveLevelMinimumDb, driveLevelMaximumDb, 0, false, false},
    {"output", "dB", driveLevelMinimumDb, driveLevelMaximumDb, 0, false, false},
    {"tone", "%", 0, 100, 50, false, false},         {"filter", "ratio", 0, 10, 5, false, false},
    {"bass", "ratio", 0, 10, 5, false, false},       {"treble", "ratio", 0, 10, 5, false, false},
    {"bass_cut", "ratio", 0, 10, 3, false, false},   {"treble_cut", "ratio", 0, 10, 3, false, false},
    {"low", "ratio", 0, 10, 5, false, false},        {"low_peak", "ratio", 0, 10, 7, false, false},
    {"high_peak", "ratio", 0, 10, 7, false, false},
    {"lo_mid", "ratio", 0, 10, 5, false, false},     {"hi_mid", "ratio", 0, 10, 5, false, false},
    {"presence", "ratio", 0, 10, 5, false, false},   {"bright", "ratio", 0, 10, 5, false, false},
    {"attack", "choice", 0, 5, 2, true, false},      {"gate", "ratio", 0, 10, 0, false, false},
    {"hp_lp", "choice", 0, 1, 1, true, false},       {"grunt", "choice", 0, 2, 1, true, false},
    {"attack_sw", "choice", 0, 2, 1, true, false},   {"blend", "%", 0, 100, 50, false, false},
    {"saturation", "ratio", 0, 10, 5, false, false}, {"sample_rate", "Hz", 1000, 48000, 16000, false, true},
    {"bits", "bits", 1, 16, 8, false, false},        {"mix", "%", 0, 100, 100, false, false},
}};
// Per position of the six-way Attack switch: the high-pass ahead of the clipper (tighter as it rises).
constexpr std::array<double, 6> attackHz{60, 90, 130, 180, 250, 350};

// ---------------------------------------------------------------- models
enum class Voice : std::uint8_t {
    cleanEq, trebleBoost, dualGang, loopSym, loopAsym, loopTight, transparentOpen, transparentBritish, tubeCascade,
    gbwHard, tiltHard, mosfet, twinPeak, inputFuzz, cascadeFuzz, octave, crossoverBass, tubeBass, tape, crusher
};
using D = DriveCore;
struct Row {
    std::string_view typeId;
    DriveCore core;
    Voice voice;
    std::uint8_t count;
    std::array<Ctl, 9> panel;
};
constexpr std::array<Row, 20> rows{{
    {"drive.m019", D::cleanBoost, Voice::cleanEq, 4, {cGain, cBass, cTreble, cVolume}},
    {"drive.m080", D::cleanBoost, Voice::trebleBoost, 1, {cBoost}},
    {"drive.m037", D::dualGang, Voice::dualGang, 3, {cGain, cTreble, cOutput}},
    {"drive.m008", D::transparent, Voice::transparentBritish, 3, {cGain, cTone, cVolume}},
    {"drive.m076", D::transparent, Voice::transparentOpen, 4, {cGain, cBassCut, cTrebleCut, cVolume}},
    {"drive.m074", D::opAmpLoop, Voice::loopSym, 3, {cDrive, cTone, cLevel}},
    {"drive.m071", D::opAmpLoop, Voice::loopAsym, 3, {cDrive, cTone, cLevel}},
    {"drive.m034", D::opAmpLoop, Voice::loopTight, 5, {cDrive, cBright, cAttack, cGate, cVolume}},
    {"drive.m083", D::transparent, Voice::tubeCascade, 3, {cDrive, cTone, cOutput}},
    {"drive.m015", D::distortion, Voice::tiltHard, 3, {cDistortion, cTone, cLevel}},
    {"drive.m059", D::distortion, Voice::gbwHard, 3, {cDistortion, cFilter, cVolume}},
    {"drive.m013", D::distortion, Voice::mosfet, 4, {cDrive, cTone, cHpLp, cVolume}},
    {"drive.m072", D::distortion, Voice::twinPeak, 4, {cDistortion, cLowPeak, cHighPeak, cLevel}},
    {"drive.m021", D::fuzz, Voice::inputFuzz, 2, {cFuzz, cVolume}},
    {"drive.m053", D::fuzz, Voice::cascadeFuzz, 3, {cSustain, cTone, cVolume}},
    {"drive.m048", D::fuzz, Voice::octave, 2, {cBoost, cLevel}},
    {"drive.m007", D::bassPreamp, Voice::crossoverBass, 9,
     {cBlend, cLevel, cDrive, cGrunt, cAttackSw, cLow, cLoMid, cHiMid, cTreble}},
    {"drive.m045", D::bassPreamp, Voice::tubeBass, 6, {cDrive, cBlend, cPresence, cBass, cTreble, cLevel}},
    {"drive.m075", D::special, Voice::tape, 4, {cDrive, cSaturation, cTone, cLevel}},
    {"drive.m006", D::special, Voice::crusher, 4, {cSampleRate, cBits, cMix, cLevel}},
}};
const Row *findRow(std::string_view typeId) {
    for (const auto &r : rows)
        if (r.typeId == typeId) return &r;
    return nullptr;
}
bool has(const Row &r, Ctl c) {
    for (std::uint8_t i = 0; i < r.count; ++i)
        if (r.panel[i] == c) return true;
    return false;
}
// The control that takes the drive amount, the output level, and their defaults.
constexpr std::array<Ctl, 6> amountCtls{cGain, cDrive, cDistortion, cFuzz, cSustain, cBoost};
constexpr std::array<Ctl, 3> outputCtls{cLevel, cVolume, cOutput};
float defaultOf(const Row &r, Ctl c) {
    if (std::find(amountCtls.begin(), amountCtls.end(), c) != amountCtls.end())
        if (const auto *m = findDriveModel(r.typeId)) return m->drive;
    return ctls[c].defaultValue;
}

// ---------------------------------------------------------------- building blocks
float hard(float v) noexcept { return v / std::sqrt(std::sqrt(1 + v * v * v * v)); }
float uneven(float v, float negative) noexcept { return v > 0 ? std::tanh(v) : negative * std::tanh(v / negative); }
float triode(float u) noexcept { return u > 0 ? std::tanh(u) : std::tanh(.7f * u) / .7f; }
float onePoleAt(double hz, double rate) noexcept { return static_cast<float>(1 - std::exp(-2 * std::numbers::pi * hz / rate)); }
float flush(float v) noexcept { return std::abs(v) < 1e-20f ? 0.f : v; }
struct OnePole { // y += a (x - y): a low-pass; x - y: the matching high-pass.
    std::array<float, maxChannels> y{};
    float low(float x, float a, std::size_t c) noexcept { return y[c] = flush(y[c] + a * (x - y[c])); }
    float high(float x, float a, std::size_t c) noexcept { return x - low(x, a, c); }
    void clear() noexcept { y = {}; }
};
struct Oversampler {
    std::array<Biquad, 4> up, down;
    std::uint32_t factor{driveOversampling};
    void design(double rate, std::uint32_t f) noexcept {
        factor = f;
        constexpr std::array<double, 4> q{0.50979558, 0.60134489, 0.89997622, 2.56291545};
        const double cutoff = std::min(20000.0, rate * 0.45);
        for (std::size_t k = 0; k < q.size(); ++k) { up[k].lowpass(rate * f, cutoff, q[k]); down[k] = up[k]; }
    }
    void clear() noexcept { for (auto &b : up) b.clear(); for (auto &b : down) b.clear(); }
};
constexpr std::uint32_t fadeMs = 20;        // A knob or switch moves over at least this long once audio has arrived.
constexpr std::uint32_t redesignFrames = 4; // Filters following a gliding knob are redesigned this often.

// ---------------------------------------------------------------- the module
class TopologyDrive final : public Effect {
  public:
    TopologyDrive(const NodeSpec &node, const ProcessSpec &spec, const Row &row)
        : Effect(node, spec), row_(row), rate_(spec.sampleRate) {
        const bool hardClip = row.core == D::distortion || row.voice == Voice::dualGang;
        os_.design(rate_, hardClip ? 2 * driveOversampling : driveOversampling);
        fast_ = rate_ * os_.factor;
        for (std::size_t c = 0; c < ctlCount; ++c) value_[c].snap(ctls[c].defaultValue);
        for (std::uint8_t i = 0; i < row.count; ++i) value_[row.panel[i]].snap(defaultOf(row, row.panel[i]));
        lowCut_.snap(20);
        line_.snap(1);
        // DC block: 5 Hz keeps the low end; the octave's rectified part carries a large average that
        // follows the playing, so its block is faster (its lowest content is an octave up).
        // (The crossover preamp's driven band starts at 250 Hz: its block is fast too.)
        block_ = onePoleAt(row.voice == Voice::octave || row.voice == Voice::crossoverBass ? 30 : 5, rate_);
        dryOs_ = os_;
        design();
    }

  private:
    // ---- knobs as the circuit uses them
    float v(Ctl c) const noexcept { return value_[c].current; }
    float amount() const noexcept {
        for (const auto c : amountCtls)
            if (has(row_, c)) return v(c) / 10.f;
        return 0;
    }
    float outputDb() const noexcept {
        for (const auto c : outputCtls)
            if (has(row_, c)) return v(c);
        return 0;
    }
    static float span(float d, float low, float high) noexcept { return dbToGain(low + d * (high - low)); }
    // The gain ahead of the clipper at drive amount d (0-1).
    float gainAt(float d) const noexcept {
        switch (row_.voice) {
        case Voice::cleanEq: return span(d, 0, 20);
        case Voice::trebleBoost: return span(d, 8, 28);
        case Voice::dualGang: return span(d, 6, 46);
        case Voice::loopSym: case Voice::loopAsym: case Voice::loopTight:
            return 1 + (51e3f + d * 500e3f) / 4.7e3f; // The loop's resistors: 1 + Rf / Rg.
        case Voice::transparentOpen: case Voice::transparentBritish: return span(d, 6, 36);
        case Voice::tubeCascade: return span(d, 3, 18); // Each of the two stages.
        case Voice::gbwHard: return span(d, 20, 60);
        case Voice::tiltHard: return span(d, 18, 54);
        case Voice::mosfet: return span(d, 15, 52);
        case Voice::twinPeak: return span(d, 20, 60);
        case Voice::inputFuzz: return span(d, 12, 40);
        case Voice::cascadeFuzz: return span(d, 10, 34); // Each of the two clipping stages.
        case Voice::octave: return span(d, 10, 40);
        case Voice::crossoverBass: return span(d, 6, 46);
        case Voice::tubeBass: return span(d, 6, 40);
        case Voice::tape: return span(d, 0, 24);
        case Voice::crusher: return 1;
        }
        return 1;
    }
    // A fixed output trim where the core's fixed boosts are not counted by makeup(): the twin
    // peaks start about 9 dB up.
    float trimDb() const noexcept { return row_.voice == Voice::twinPeak ? -6.f : 0.f; }
    // The dual-gang pot: the clean share left at drive amount d.
    static float cleanShare(float d) noexcept { return 1 - .92f * std::pow(d, .6f); }
    // The core's static curve (no filters, no state).
    float curve(float x, float gain) const noexcept {
        switch (row_.voice) {
        case Voice::cleanEq: return .9f * std::tanh(gain * x / .9f); // Clean until near the rail.
        case Voice::trebleBoost: return uneven(gain * x, .6f);
        case Voice::loopSym: case Voice::loopTight: return x + std::tanh((gain - 1) * x);
        case Voice::loopAsym: return x + uneven((gain - 1) * x, 1.6f);
        case Voice::transparentOpen: return .2f * gain * x / (1 + .2f * gain) + std::tanh(gain * x) * .8f;
        case Voice::transparentBritish: return std::tanh(gain * x);
        case Voice::tubeCascade: return triode(gain * triode(gain * x));
        case Voice::dualGang: case Voice::gbwHard: case Voice::tiltHard: case Voice::twinPeak: return hard(gain * x);
        case Voice::mosfet: return gain * x > 0 ? hard(gain * x) : 1.4f * hard(gain * x / 1.4f);
        case Voice::inputFuzz: return uneven(gain * x, .45f);
        case Voice::cascadeFuzz: return std::tanh(gain * std::tanh(gain * x));
        case Voice::octave: { const float y = std::tanh(gain * x); return .4f * y + std::abs(y); }
        case Voice::crossoverBass: return uneven(gain * x, 1.3f);
        case Voice::tubeBass: return triode(gain * x);
        case Voice::tape: { const float b = .06f * v(cSaturation); return std::tanh(gain * x + b) - std::tanh(b); }
        default: return x;
        }
    }
    // Output scale: a driveReferencePeak sine leaves at about its own peak (the boosts: at drive 0).
    float makeup(float d) const noexcept {
        constexpr float r = driveReferencePeak;
        if (row_.voice == Voice::crusher) return 1;
        const bool boost = row_.voice == Voice::cleanEq || row_.voice == Voice::trebleBoost;
        const float g = gainAt(boost ? 0 : d);
        float swing = .5f * (curve(r, g) - curve(-r, g));
        if (row_.voice == Voice::octave) swing = .7f * std::tanh(g * r);
        if (row_.voice == Voice::dualGang) swing = cleanShare(d) * r + (1 - cleanShare(d)) * hard(g * r);
        return r / std::max(1e-6f, swing);
    }

    // ---- filters (redesigned while a knob that sets them glides)
    double below(double hz) const noexcept { return std::min(hz, rate_ * .45); }
    void design() noexcept {
        const double fs = rate_;
        // Low cut: 20 Hz is off (a 1 Hz high-pass), rising continuously to the set frequency by 40 Hz.
        const double cut = lowCut_.current;
        lowCutA_ = onePoleAt(cut >= 40 ? cut : 1 + (cut - 20) * 39 / 20, fs);
        const float t = v(cTone) / 100.f;
        switch (row_.voice) {
        case Voice::cleanEq: // Active two-band EQ after the gain.
            post_[0].shelf(fs, 120, (v(cBass) - 5) * 2.4, false);
            post_[1].shelf(fs, below(3000), (v(cTreble) - 5) * 2.4, true);
            break;
        case Voice::trebleBoost: // A small input capacitor: only the treble is boosted.
            pre_[0].highpass(fs, below(1000), .6);
            post_[0].lowpass(fs, below(9000), .7);
            break;
        case Voice::dualGang:
            pre_[0].highpass(fs, 80, .7);
            pre_[1].peaking(fs, below(1000), .8, 6);
            post_[0].shelf(fs, below(2500), (v(cTreble) - 5) * 2.4, true);
            post_[1].lowpass(fs, below(12000), .7);
            break;
        case Voice::loopSym: case Voice::loopAsym: case Voice::loopTight: {
            // 4.7 k and 47 nF to ground: the driven part starts above about 720 Hz.
            loopHighA_ = onePoleAt(720, fast_);
            const double rf = 51e3 + amount() * 500e3;
            millerA_ = onePoleAt(std::min(1 / (2 * std::numbers::pi * rf * 51e-12), fast_ * .45), fast_);
            if (row_.voice == Voice::loopTight) {
                pre_[0].highpass(fs, attackHzAt(v(cAttack)), .7);
                post_[0].shelf(fs, below(2500), (v(cBright) - 5) * 1.8, true);
            } else
                toneA_ = onePoleAt(below(720 * std::pow(6000.0 / 720, t)), fs);
            post_[1].lowpass(fs, below(8000), .7);
            break;
        }
        case Voice::transparentOpen: // Bass cuts ahead of the clipper, Treble cuts after it (clockwise).
            pre_[0].highpass(fs, 20 * std::pow(30.0, v(cBassCut) / 10), .6);
            post_[0].lowpass(fs, below(16000 * std::pow(1500.0 / 16000, v(cTrebleCut) / 10)), .6);
            break;
        case Voice::transparentBritish:
            pre_[0].highpass(fs, 100, .6);
            post_[0].lowpass(fs, below(900 * std::pow(10.0, t)), .6);
            break;
        case Voice::tubeCascade:
            stageHighA_ = onePoleAt(30, fast_);
            post_[0].lowpass(fs, below(1500 * std::pow(10000.0 / 1500, t)), .6);
            break;
        case Voice::gbwHard: { // The op-amp's gain-bandwidth: the more gain, the lower its corner.
            pre_[0].highpass(fs, 60, .6);
            gbwA_ = onePoleAt(std::min(1e6 / gainAt(amount()), fast_ * .45), fast_);
            const double r = 1.5e3 + v(cFilter) / 10 * 100e3; // Filter clockwise: more resistance, darker.
            toneA_ = onePoleAt(below(1 / (2 * std::numbers::pi * r * 3.3e-9)), fs);
            break;
        }
        case Voice::tiltHard: // Tone tilts the response about 800 Hz.
            pre_[0].highpass(fs, 80, .6);
            post_[0].shelf(fs, 800, (.5 - t) * 20, false);
            post_[1].shelf(fs, 800, (t - .5) * 20, true);
            post_[2].lowpass(fs, below(8000), .7);
            break;
        case Voice::mosfet: // HP: brighter into the clipper, a wider top after it.
            pre_[0].shelf(fs, below(1500), 4 * v(cHpLp), true);
            toneA_ = onePoleAt(below(600 * std::pow(14000.0 / 600, t)), fs);
            post_[0].lowpass(fs, below(5000 + 9000 * v(cHpLp)), .7);
            break;
        case Voice::twinPeak: // Two strong peaks after the clipper (Low and High: 0 dB at 4, +9 dB at 7).
            pre_[0].highpass(fs, 60, .6);
            post_[0].peaking(fs, 100, 1, -12 + v(cLowPeak) * 3);
            post_[1].peaking(fs, below(1200), 1.2, -12 + v(cHighPeak) * 3);
            post_[2].lowpass(fs, below(7000), .7);
            break;
        case Voice::inputFuzz:
            post_[0].lowpass(fs, below(7000), .7);
            break;
        case Voice::cascadeFuzz:
            stageHighA_ = onePoleAt(100, fast_);
            stageLowA_ = onePoleAt(6000, fast_);
            scoopLowA_ = onePoleAt(250, fs);
            scoopHighA_ = onePoleAt(below(2500), fs);
            break;
        case Voice::octave:
            pre_[0].lowpass(fs, below(2500), .7);
            post_[0].lowpass(fs, below(6000), .7);
            break;
        case Voice::crossoverBass:
            for (auto &b : crossLow_) b.lowpass(fs, 250, std::numbers::sqrt2 / 2); // A 24 dB/oct split: the
            for (auto &b : crossHigh_) b.highpass(fs, 250, std::numbers::sqrt2 / 2); // two bands sum flat.
            pre_[1].shelf(fs, 300, (v(cGrunt) - 1) * 6, false); // Thin / Raw / Fat.
            pre_[2].shelf(fs, below(3000), (v(cAttackSw) - 1) * 6, true); // Cut / Flat / Boost.
            post_[4].lowpass(fs, below(7000), .7);
            post_[0].shelf(fs, 100, (v(cLow) - 5) * 2.4, false);
            post_[1].peaking(fs, 500, 1, (v(cLoMid) - 5) * 2.4);
            post_[2].peaking(fs, below(1500), 1, (v(cHiMid) - 5) * 2.4);
            post_[3].shelf(fs, below(5000), (v(cTreble) - 5) * 2.4, true);
            break;
        case Voice::tubeBass:
            post_[0].shelf(fs, 80, (v(cBass) - 5) * 2.4, false);
            post_[1].shelf(fs, below(3000), (v(cTreble) - 5) * 2.4, true);
            post_[2].peaking(fs, below(4000), .9, (v(cPresence) - 5) * 2.4);
            break;
        case Voice::tape: // Head bump; the top falls as it is driven; Tone after.
            post_[0].peaking(fs, 90, .7, 2);
            post_[1].lowpass(fs, below(16000 - 800 * v(cDrive)), .7);
            post_[2].lowpass(fs, below(2000 * std::pow(8.0, t)), .6);
            break;
        case Voice::crusher: break;
        }
    }
    static double attackHzAt(float position) noexcept { // Between the six positions while it moves.
        const auto i = static_cast<std::size_t>(std::clamp(position, 0.f, 4.999f));
        const double f = position - static_cast<float>(i);
        return attackHz[i] * std::pow(attackHz[std::min<std::size_t>(i + 1, 5)] / attackHz[i], f);
    }

    // ---- the clipping section at the oversampled rate (state per channel)
    float clipFast(float x, std::size_t c, float g) noexcept {
        switch (row_.voice) {
        case Voice::loopSym: case Voice::loopTight: case Voice::loopAsym: {
            // The clippers sit in the loop: the clean signal is always in the output.
            const float driven = loopHigh_.high(x, loopHighA_, c);
            const float clipped = row_.voice == Voice::loopAsym ? uneven((g - 1) * driven, 1.6f) : std::tanh((g - 1) * driven);
            return x + miller_.low(clipped, millerA_, c);
        }
        case Voice::tubeCascade: {
            float u = triode(g * x + .1f) - triode(.1f);
            u = stageHigh_.high(u, stageHighA_, c);
            return triode(g * u + .1f) - triode(.1f);
        }
        case Voice::gbwHard: return hard(gbw_.low(g * x, gbwA_, c));
        case Voice::cascadeFuzz: {
            float u = std::tanh(g * x);
            u = stageLow_.low(stageHigh_.high(u, stageHighA_, c), stageLowA_, c);
            return std::tanh(g * u);
        }
        default: return curve(x, g);
        }
    }

    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        heard_ = true;
        for (std::uint32_t f = 0; f < frames; ++f) {
            bool gliding = lowCut_.moving(), still = false;
            for (auto &r : value_) gliding = gliding || r.moving();
            lowCut_.next();
            for (auto &r : value_) { r.next(); still = still || r.moving(); }
            // Redesigned while gliding, and once more as the glide ends.
            if (gliding && (++sinceDesign_ >= redesignFrames || !(still || lowCut_.moving()))) { design(); sinceDesign_ = 0; }
            const float lineOut = line_.next(), lineIn = 1 / lineOut;
            const float d = amount(), g = gainAt(d), wet = makeup(d), outGain = dbToGain(outputDb() + trimDb()) * lineOut;
            const float share = cleanShare(d), blend = v(cBlend) / 100.f, mix = v(cMix) / 100.f, t = v(cTone) / 100.f;
            float gateTarget = 1;
            for (std::size_t c = 0; c < channels_; ++c) {
                const float x = lowCutState_.high(in[c][f] * lineIn, lowCutA_, c);
                float y = 0;
                switch (row_.voice) {
                case Voice::crusher: { // Sample and hold at the chosen rate, then fewer bits.
                    holdPhase_[c] += static_cast<float>(std::min<double>(v(cSampleRate), rate_) / rate_);
                    if (holdPhase_[c] >= 1) { holdPhase_[c] -= 1; held_[c] = x; }
                    // Full scale: the reference peak, so a guitar's level is heard at every depth (harsh at 1 bit).
                    const float steps = std::exp2(v(cBits) - 1) / driveReferencePeak;
                    y = x + mix * (std::round(held_[c] * steps) / steps - x);
                    break;
                }
                case Voice::crossoverBass: { // The low band stays clean; the rest is driven.
                    const float low = crossLow_[1].tick(crossLow_[0].tick(x, c), c);
                    const float split = crossHigh_[1].tick(crossHigh_[0].tick(x, c), c);
                    const float high = pre_[2].tick(pre_[1].tick(split, c), c);
                    // The driven band's average moved by its uneven clipper is blocked there, so the
                    // low band keeps all of its bottom; the clean parts are aligned with the driven one.
                    float driven = wet * post_[4].tick(oversampled(high, c, g), c);
                    driven -= blockState_.low(driven, block_, c);
                    // Blend moves between the clean high band and the driven one, so the two bands
                    // always sum flat (the dry signal itself would cancel at the crossover).
                    y = aligned(low + (1 - blend) * split, c) + blend * driven;
                    for (std::size_t k = 0; k < 4; ++k) y = post_[k].tick(y, c);
                    break;
                }
                case Voice::dualGang: { // The clean share fades as the clipped one comes in.
                    const float driven = oversampled(pre_[1].tick(pre_[0].tick(x, c), c), c, g);
                    y = wet * linearPost(aligned(share * x, c) + (1 - share) * driven, c, t);
                    break;
                }
                case Voice::tubeBass: // Blend first, then the EQ on both (so the EQ works at any Blend).
                    y = linearPost(aligned((1 - blend) * x, c) + blend * wet * oversampled(x, c, g), c, t);
                    break;
                default:
                    y = wet * linearPost(oversampled(linearPre(x, c), c, g), c, t);
                    if (row_.voice == Voice::loopTight && v(cGate) > 0) { // A fast gate keyed on the input.
                        envelope_[c] = flush(std::max(std::abs(x), envelope_[c] * gateRelease_));
                        gateTarget = std::min({gateTarget, 1.f, envelope_[c] / dbToGain(-74 + 4 * v(cGate))});
                    }
                }
                // DC block: any clipper moves the average of a real (uneven) waveform; 5 Hz keeps the
                // low end. The crossover preamp blocks its driven band itself.
                if (row_.voice != Voice::crossoverBass) y -= blockState_.low(y, block_, c);
                out[c][f] = y * outGain;
            }
            if (row_.voice == Voice::loopTight) { // Closes over about 2 ms, opens over about 0.3 ms.
                const float target = v(cGate) > 0 ? gateTarget * gateTarget : 1.f;
                gateGain_ = flush(gateGain_ + (target < gateGain_ ? gateClose_ : gateOpen_) * (target - gateGain_));
                for (std::size_t c = 0; c < channels_; ++c) out[c][f] *= gateGain_;
            }
        }
    }
    float linearPre(float x, std::size_t c) noexcept {
        switch (row_.voice) {
        case Voice::trebleBoost: return pre_[0].tick(x, c) + .12f * x;
        case Voice::loopTight: case Voice::transparentOpen: case Voice::transparentBritish: case Voice::gbwHard:
        case Voice::tiltHard: case Voice::mosfet: case Voice::twinPeak: case Voice::octave:
            return pre_[0].tick(x, c);
        default: return x;
        }
    }
    float linearPost(float y, std::size_t c, float t) noexcept {
        switch (row_.voice) {
        case Voice::cleanEq: case Voice::dualGang: return post_[1].tick(post_[0].tick(y, c), c);
        case Voice::trebleBoost: case Voice::transparentOpen: case Voice::transparentBritish: case Voice::tubeCascade:
        case Voice::inputFuzz: case Voice::octave:
            return post_[0].tick(y, c);
        case Voice::loopSym: case Voice::loopAsym: return post_[1].tick(tone_.low(y, toneA_, c), c);
        case Voice::loopTight: return post_[1].tick(post_[0].tick(y, c), c);
        case Voice::gbwHard: return tone_.low(y, toneA_, c);
        case Voice::tiltHard: case Voice::twinPeak: case Voice::tape: return post_[2].tick(post_[1].tick(post_[0].tick(y, c), c), c);
        case Voice::mosfet: return post_[0].tick(tone_.low(y, toneA_, c), c);
        case Voice::cascadeFuzz: { // Tone blends a low-pass and a high-pass: a mid scoop between.
            const float low = scoopLow_.low(y, scoopLowA_, c), high = scoopHigh_.high(y, scoopHighA_, c);
            return 1.4f * (low + t * (high - low)); // About 3 dB back for the blend's loss.
        }
        case Voice::tubeBass: return post_[2].tick(post_[1].tick(post_[0].tick(y, c), c), c);
        default: return y;
        }
    }
    // A clean part that is mixed with an oversampled one: through the same filters (no clipping),
    // so the two stay in phase and do not comb.
    float aligned(float x, std::size_t c) noexcept {
        float sample = 0;
        for (std::uint32_t phase = 0; phase < dryOs_.factor; ++phase) {
            float u = phase == 0 ? x * static_cast<float>(dryOs_.factor) : 0.f;
            for (auto &s : dryOs_.up) u = s.tick(u, c);
            for (auto &s : dryOs_.down) u = s.tick(u, c);
            sample = u;
        }
        return sample;
    }
    float oversampled(float x, std::size_t c, float g) noexcept {
        float sample = 0;
        for (std::uint32_t phase = 0; phase < os_.factor; ++phase) {
            float u = phase == 0 ? x * static_cast<float>(os_.factor) : 0.f;
            for (auto &s : os_.up) u = s.tick(u, c);
            u = clipFast(u, c, g);
            for (auto &s : os_.down) u = s.tick(u, c);
            sample = u;
        }
        return sample;
    }

    std::uint32_t fadeFor(std::uint32_t frames) const noexcept {
        return heard_ ? std::max(frames, static_cast<std::uint32_t>(fadeMs * 0.001 * rate_)) : frames;
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "ex_input") {
            if (value != 0 && value != 1) return false;
            // A level calibration, moved slowly: the input falls as the output rises (x 10), so a fast
            // move would lift the DC blocks' lag along with it.
            line_.set(value == 1 ? dbToGain(driveLineDb) : 1.f, heard_ ? std::max(frames, static_cast<std::uint32_t>(.06 * rate_)) : frames);
            return true;
        }
        if (id == "ex_low_cut") {
            if (!inside(value, 20, 1000)) return false;
            lowCut_.set(value, fadeFor(frames));
            if (!lowCut_.moving()) design();
            return true;
        }
        for (std::uint8_t i = 0; i < row_.count; ++i) {
            const auto c = row_.panel[i];
            const auto &d = ctls[c];
            if (id != d.id) continue;
            if (!inside(value, d.minimum, d.maximum) || (d.discrete && value != std::round(value))) return false;
            // Knobs and switches move over at least fadeMs (filters redesigned as they go).
            value_[c].set(value, fadeFor(frames));
            if (!value_[c].moving()) design();
            return true;
        }
        return false;
    }
    void clear() noexcept override {
        for (auto &r : value_) r.snap(r.target);
        lowCut_.snap(lowCut_.target);
        line_.snap(line_.target);
        for (auto &b : pre_) b.clear();
        for (auto &b : post_) b.clear();
        for (auto &b : crossLow_) b.clear();
        for (auto &b : crossHigh_) b.clear();
        os_.clear();
        dryOs_.clear();
        for (auto *p : {&lowCutState_, &blockState_, &loopHigh_, &miller_, &tone_, &stageHigh_, &stageLow_, &gbw_, &scoopLow_,
                        &scoopHigh_})
            p->clear();
        envelope_ = {}; held_ = {}; holdPhase_ = {};
        gateGain_ = 1;
        sinceDesign_ = 0;
        design();
    }

    const Row &row_;
    double rate_, fast_{};
    std::array<Ramp, ctlCount> value_{};
    Ramp lowCut_, line_; // line_: the Expert input's output gain (its input gain is the inverse).
    bool heard_{};
    std::uint32_t sinceDesign_{};
    Oversampler os_, dryOs_;
    std::array<Biquad, 3> pre_{};
    std::array<Biquad, 2> crossLow_{}, crossHigh_{};
    std::array<Biquad, 5> post_{};
    OnePole lowCutState_, blockState_, loopHigh_, miller_, tone_, stageHigh_, stageLow_, gbw_, scoopLow_, scoopHigh_;
    float lowCutA_{}, block_{}, loopHighA_{}, millerA_{}, toneA_{}, stageHighA_{}, stageLowA_{}, gbwA_{}, scoopLowA_{}, scoopHighA_{};
    std::array<float, maxChannels> envelope_{}, held_{}, holdPhase_{};
    float gateGain_{1};
    const float gateRelease_ = std::exp(-1.f / (.05f * static_cast<float>(rate_)));
    const float gateClose_ = onePoleAt(1 / (2 * std::numbers::pi * .002), rate_);
    const float gateOpen_ = onePoleAt(1 / (2 * std::numbers::pi * .0003), rate_);
};

} // namespace

bool isTopologyDrive(std::string_view typeId) { return findRow(typeId) != nullptr; }
DriveCore topologyDriveCore(std::string_view typeId) { return findRow(typeId)->core; }

std::vector<ParameterDefinition> topologyDriveParameters(std::string_view typeId) {
    const auto *r = findRow(typeId);
    if (!r) return {};
    std::vector<ParameterDefinition> out;
    for (std::uint8_t i = 0; i < r->count; ++i) {
        const auto c = r->panel[i];
        const auto &d = ctls[c];
        out.push_back({std::string(d.id), std::string(d.unit), d.minimum, d.maximum, defaultOf(*r, c), 1,
                       d.discrete ? 0u : 64u, d.discrete, d.logarithmic});
    }
    out.push_back({"ex_input", "choice", 0, 1, 0, 1, 0, true}); // Instrument, Line.
    out.push_back({"ex_low_cut", "Hz", 20, 1000, 20, 1, 64, false, true});
    out.push_back({"bypass", "boolean", 0, 1, 0, 1, 0, true});
    return out;
}

std::span<const std::string_view> topologyDriveChoices(std::string_view id) {
    static constexpr std::array<std::string_view, 6> attack{"1", "2", "3", "4", "5", "6"};
    static constexpr std::array<std::string_view, 2> hpLp{"LP", "HP"};
    static constexpr std::array<std::string_view, 3> grunt{"Thin", "Raw", "Fat"};
    static constexpr std::array<std::string_view, 3> attackSw{"Cut", "Flat", "Boost"};
    static constexpr std::array<std::string_view, 2> input{"Instrument", "Line"};
    if (id == "attack") return attack;
    if (id == "hp_lp") return hpLp;
    if (id == "grunt") return grunt;
    if (id == "attack_sw") return attackSw;
    if (id == "ex_input") return input;
    return {};
}

ModuleDefinition makeTopologyDrive(std::string_view typeId, const NodeSpec &node, const ProcessSpec &spec) {
    const auto *r = findRow(typeId);
    if (!r) throw std::invalid_argument("not a topology drive");
    if (node.channels != 1 && node.channels != 2) throw std::invalid_argument("effects require one or two channels");
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.parameters = topologyDriveParameters(typeId);
    return ModuleDefinition{std::move(descriptor), std::make_unique<TopologyDrive>(node, spec, *r)};
}

std::string_view topologyDriveParameterFrom9(std::string_view typeId, std::string_view id) {
    const auto *r = findRow(typeId);
    if (!r) return {};
    if (id == "drive")
        for (const auto c : amountCtls)
            if (has(*r, c)) return ctls[c].id;
    if (id == "level")
        for (const auto c : outputCtls)
            if (has(*r, c)) return ctls[c].id;
    if (id == "tone" && has(*r, cTone)) return "tone";
    if (id == "low_cut") return "ex_low_cut";
    if (id == "input") return "ex_input";
    if (id == "bypass") return "bypass";
    return {};
}

} // namespace bessel
