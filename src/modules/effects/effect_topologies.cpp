// Effect topologies (Phase 3C): the catalogue compressors and tremolos on cores of their own, each
// model with its own panel. Circuit and voicing designs only: none is an emulation of, or has been
// compared with, any particular unit.
//
// Compressors (stereo-linked; the gain reduction is worked out in dB and smoothed by the core's
// attack and release, so a change of a setting never steps the gain):
//   VCA      RMS detector (10 ms) -> soft-knee gain computer -> attack / release -> makeup.
//   FET      Input into a fixed -10 dBFS threshold; attack 0.8 ms-20 us and release 1.1 s-50 ms
//            (knobs 1-7, faster clockwise); the release slows after long reduction (program
//            dependent); a slight symmetric saturation (odd harmonics) after the gain cell.
//   Opto     Peak Reduction drives the cell; reduction rises over 10 ms and falls in two stages: half
//            over about 60 ms, half over 0.5-4.5 s, the slow part longer the more the cell was lit.
//   Vari-mu  A 24 dB-wide soft knee whose ratio rises to 8:1 with the level.
//   Pedal    A fixed fast peak detector into a high ratio: the attack lags, so each pick attack
//            snaps through before the squash.
// Tremolos: the level swings 1 - depth * u (u 0-1 from the LFO), with the core's shape:
//   classic (sine), bias (squashed shape, depth following the playing), optical (a lamp driving a
//   photocell: quick rise, slower fall), chopper (square with 1 ms edges); harmonic (a 12 dB/oct
//   low-pass at 800 Hz and what it leaves, swung in opposite phase: still, they add up to the input
//   exactly, so a parallel dry path never cancels against it);
//   panner (as the base tremolo's auto-pan, waveform switchable).
#include "bessel/modules/effect_topologies.hpp"
#include "bessel/modules/effect_models.hpp"
#include "effect_core.hpp"

#include <cmath>
#include <stdexcept>
#include <string>

namespace bessel {
namespace {
using namespace fx;

enum Ctl : std::uint8_t {
    cThreshold, cRatio, cAttack, cRelease, cMakeup, cKnee, cInput, cOutput, cFetAttack, cFetRelease, cFetRatio,
    cPeakReduction, cGain, cSensitivity, cSustain, cLevel, cRate, cDepth, cWaveform, ctlCount
};
struct CtlDef {
    std::string_view id, unit;
    float minimum, maximum, defaultValue;
    bool discrete, logarithmic;
};
constexpr std::array<CtlDef, ctlCount> ctls{{
    {"threshold", "dB", -80, 0, -18, false, false},   {"ratio", "ratio", 1, 20, 3, false, false},
    {"attack", "ms", .1f, 200, 20, false, false},     {"release", "ms", 5, 2000, 100, false, false},
    {"makeup", "dB", -24, 24, 0, false, false},       {"knee", "dB", 0, 24, 6, false, false},
    {"input", "dB", 0, 40, 18, false, false},         {"output", "dB", -24, 24, 0, false, false},
    {"fet_attack", "ratio", 1, 7, 4, false, false},   {"fet_release", "ratio", 1, 7, 4, false, false},
    {"fet_ratio", "choice", 0, 3, 1, true, false},    {"peak_reduction", "%", 0, 100, 50, false, false},
    {"gain", "dB", -24, 24, 0, false, false},         {"sensitivity", "ratio", 0, 10, 5, false, false},
    {"sustain", "ratio", 0, 10, 5, false, false},     {"level", "dB", -24, 24, 0, false, false},
    {"rate", "Hz", .05f, 20, 4, false, false},        {"depth", "%", 0, 100, 50, false, false},
    {"waveform", "choice", 0, 2, 0, true, false},
}};
constexpr std::array<float, 4> fetRatios{4, 8, 12, 20};

enum class Voice : std::uint8_t {
    vca, fet, opto, variMu, dyno, squeezer, jfet, sustainer, classic, bias, harmonic, panner, optical1, optical2, chopper
};
using E = EffectCore;
struct Default { Ctl ctl; float value; };
struct Row {
    std::string_view typeId;
    EffectCore core;
    Voice voice;
    std::uint8_t count;
    std::array<Default, 6> panel;
};
// Output defaults: about as loud as the schema-9 settings of the same model at a guitar's level
// (-26 dBFS); the compression itself is the core's own.
constexpr std::array<Row, 17> rows{{
    {"dynamics.compressor.m001", E::vca, Voice::vca, 6,
     {{{cThreshold, -20}, {cRatio, 4}, {cAttack, 10}, {cRelease, 120}, {cMakeup, 4}, {cKnee, 6}}}},
    {"dynamics.compressor.m006", E::vca, Voice::vca, 6,
     {{{cThreshold, -14}, {cRatio, 2}, {cAttack, 30}, {cRelease, 300}, {cMakeup, 2}, {cKnee, 10}}}},
    {"dynamics.compressor.m008", E::vca, Voice::vca, 6,
     {{{cThreshold, -26}, {cRatio, 3}, {cAttack, 2}, {cRelease, 80}, {cMakeup, 6}, {cKnee, 3}}}},
    {"dynamics.compressor.m014", E::fet, Voice::fet, 5,
     {{{cInput, 18}, {cOutput, -10}, {cFetAttack, 4}, {cFetRelease, 4}, {cFetRatio, 1}}}},
    {"dynamics.compressor.m016", E::opto, Voice::opto, 2, {{{cPeakReduction, 50}, {cGain, 6}}}},
    {"dynamics.compressor.m017", E::variMu, Voice::variMu, 4, {{{cInput, 10}, {cOutput, -3}, {cAttack, 25}, {cRelease, 900}}}},
    {"dynamics.compressor.m009", E::pedal, Voice::dyno, 2, {{{cSensitivity, 6}, {cOutput, 16}}}},
    {"dynamics.compressor.m015", E::pedal, Voice::jfet, 3, {{{cSustain, 5}, {cAttack, 6}, {cLevel, 13}}}},
    {"dynamics.compressor.m019", E::pedal, Voice::squeezer, 1, {{{cLevel, 10}}}},
    {"dynamics.compressor.m005", E::pedal, Voice::sustainer, 2, {{{cSustain, 6}, {cLevel, 17}}}},
    {"modulation.tremolo.m001", E::amplitude, Voice::classic, 2, {{{cRate, 3.5f}, {cDepth, 55}}}},
    {"modulation.tremolo.m002", E::amplitude, Voice::bias, 2, {{{cRate, 5}, {cDepth, 40}}}},
    {"modulation.tremolo.m003", E::harmonic, Voice::harmonic, 2, {{{cRate, 3.5f}, {cDepth, 60}}}},
    {"modulation.tremolo.m004", E::panner, Voice::panner, 3, {{{cRate, 1}, {cDepth, 80}, {cWaveform, 0}}}},
    {"modulation.tremolo.m005", E::amplitude, Voice::optical1, 2, {{{cRate, 4.5f}, {cDepth, 60}}}},
    {"modulation.tremolo.m006", E::amplitude, Voice::optical2, 2, {{{cRate, 6}, {cDepth, 50}}}},
    {"modulation.tremolo.m007", E::amplitude, Voice::chopper, 2, {{{cRate, 5}, {cDepth, 70}}}},
}};
const Row *findRow(std::string_view typeId) {
    for (const auto &r : rows)
        if (r.typeId == typeId) return &r;
    return nullptr;
}
bool has(const Row &r, Ctl c) {
    for (std::uint8_t i = 0; i < r.count; ++i)
        if (r.panel[i].ctl == c) return true;
    return false;
}
float flush(float v) noexcept { return std::abs(v) < 1e-20f ? 0.f : v; }
float follow(double seconds, double rate) noexcept { return static_cast<float>(std::exp(-1.0 / (seconds * rate))); }
constexpr std::uint32_t fadeMs = 20; // A knob or switch moves over at least this long once audio has arrived.

class TopologyEffect final : public Effect {
  public:
    TopologyEffect(const NodeSpec &node, const ProcessSpec &spec, const Row &row)
        : Effect(node, spec), row_(row), rate_(spec.sampleRate) {
        for (std::size_t c = 0; c < ctlCount; ++c) value_[c].snap(ctls[c].defaultValue);
        for (std::uint8_t i = 0; i < row.count; ++i) value_[row.panel[i].ctl].snap(row.panel[i].value);
        rms_ = follow(.010, rate_);
        lampRise_ = follow(row.voice == Voice::optical2 ? .008 : .004, rate_);
        lampFall_ = follow(row.voice == Voice::optical2 ? .090 : .040, rate_);
        chopEdge_ = 1 - follow(.001, rate_);
        playing_ = follow(.15, rate_);
        low_.lowpass(rate_, 800, .5); // The highs are what is left, so the two always add up to the input.
    }

  private:
    float v(Ctl c) const noexcept { return value_[c].current; }

    // A switch's value while it moves: between its two neighbouring positions.
    template <std::size_t N> static float between(const std::array<float, N> &at, float position) noexcept {
        const auto i = static_cast<std::size_t>(std::clamp(position, 0.f, static_cast<float>(N - 1) - 1e-3f));
        return at[i] + (position - static_cast<float>(i)) * (at[std::min(i + 1, N - 1)] - at[i]);
    }
    // ---- compressors: the wanted gain reduction (dB) for a detector level (dB)
    static float softKnee(float over, float width, float slope) noexcept {
        if (width > 0 && over > -width / 2 && over < width / 2) return slope * (over + width / 2) * (over + width / 2) / (2 * width);
        return over > 0 ? slope * over : 0.f;
    }
    float wanted(float levelDb) const noexcept {
        switch (row_.voice) {
        case Voice::vca: return softKnee(levelDb - v(cThreshold), v(cKnee), 1 - 1 / v(cRatio));
        case Voice::fet: return softKnee(levelDb + v(cInput) + 10, 2, 1 - 1 / between(fetRatios, v(cFetRatio)));
        case Voice::opto: return softKnee(levelDb + .4f * v(cPeakReduction) + 10, 6, 1 - 1 / 3.5f);
        case Voice::variMu: return softKnee(levelDb + v(cInput) + 18, 24, 1 - 1 / 8.f);
        case Voice::dyno: return softKnee(levelDb + 20 + 3 * v(cSensitivity), 4, 1 - 1 / 10.f);
        case Voice::jfet: return softKnee(levelDb + 20 + 3 * v(cSustain), 6, 1 - 1 / 6.f);
        case Voice::squeezer: return softKnee(levelDb + 32, 10, 1 - 1 / 4.f);
        case Voice::sustainer: return softKnee(levelDb + 20 + 3 * v(cSustain), 6, 1 - 1 / 12.f);
        default: return 0;
        }
    }
    // Attack and release times (seconds) as the core sets them.
    double attackSeconds() const noexcept {
        switch (row_.voice) {
        case Voice::fet: return .0008 * std::pow(.025, (v(cFetAttack) - 1) / 6); // 0.8 ms to 20 us.
        case Voice::opto: return .010;
        case Voice::dyno: case Voice::squeezer: return .003;
        case Voice::sustainer: return .015;
        default: return v(cAttack) * .001;
        }
    }
    double releaseSeconds() const noexcept {
        switch (row_.voice) {
        case Voice::fet: return 1.1 * std::pow(50.0 / 1100, (v(cFetRelease) - 1) / 6); // 1.1 s to 50 ms.
        case Voice::dyno: case Voice::jfet: return .30;
        case Voice::squeezer: return .15;
        case Voice::sustainer: return .50;
        default: return v(cRelease) * .001;
        }
    }
    // The output gain (dB); the FET's and vari-mu's Input drives the gain cell as well as the detector.
    float outputDb() const noexcept {
        if (row_.voice == Voice::fet || row_.voice == Voice::variMu) return v(cInput) + v(cOutput);
        if (has(row_, cMakeup)) return v(cMakeup);
        if (has(row_, cOutput)) return v(cOutput);
        if (has(row_, cGain)) return v(cGain);
        return v(cLevel);
    }
    float compress(float detectorDb) noexcept {
        const float target = wanted(detectorDb);
        if (row_.voice == Voice::opto) { // Two-stage release; the slow part lengthens with use.
            const float rise = optoRise_;
            if (target > fast_) fast_ = target + rise * (fast_ - target);
            else fast_ = flush(fast_ * optoFast_);
            if (target > slow_) slow_ = target + rise * (slow_ - target);
            else slow_ = flush(slow_ * follow(.5 + 4 * memory_, rate_));
            memory_ = flush(memory_ + (target > 3 ? 1.f - memory_ : -memory_) * (target > 3 ? memoryCharge_ : memoryDrain_));
            return .5f * (fast_ + slow_);
        }
        double release = releaseSeconds();
        if (row_.voice == Voice::fet) { // Program dependent: slower after a long reduction.
            sustained_ = flush(sustained_ + (reduction_ > 1 ? 1.f - sustained_ : -sustained_) * memoryCharge_);
            release *= 1 + 2 * sustained_;
        }
        if (row_.voice == Voice::fet || row_.voice == Voice::variMu) {
            // The level the cell sees is smoothed (attack / release) before Input is added, so the
            // reduction follows a change of Input at once and the output never blooms past it.
            const float c = detectorDb > level_ ? follow(attackSeconds(), rate_) : follow(release, rate_);
            level_ = detectorDb + c * (level_ - detectorDb);
            reduction_ = wanted(level_);
            return reduction_;
        }
        const float coefficient = target > reduction_ ? follow(attackSeconds(), rate_) : follow(release, rate_);
        reduction_ = target + coefficient * (reduction_ - target);
        if (reduction_ < 1e-6f) reduction_ = 0;
        return reduction_;
    }

    // ---- tremolos: u 0-1 from the LFO phase
    float shape(double p, int waveform) const noexcept {
        if (p >= 2 * std::numbers::pi) p -= 2 * std::numbers::pi;
        if (waveform == 1) return static_cast<float>(p < std::numbers::pi ? p / std::numbers::pi : 2 - p / std::numbers::pi);
        if (waveform == 2) return p < std::numbers::pi ? 0.f : 1.f;
        return static_cast<float>(.5 - .5 * std::cos(p));
    }

    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        heard_ = true;
        for (std::uint32_t f = 0; f < frames; ++f) {
            for (auto &r : value_) r.next();
            const auto core = row_.core;
            if (core == E::vca || core == E::fet || core == E::opto || core == E::variMu || core == E::pedal) {
                float peak = 0, square = 0;
                for (std::size_t c = 0; c < channels_; ++c) {
                    peak = std::max(peak, std::abs(in[c][f]));
                    square = std::max(square, in[c][f] * in[c][f]);
                }
                mean_ = flush(square + rms_ * (mean_ - square));
                const float detector = row_.voice == Voice::vca ? std::sqrt(mean_) * std::numbers::sqrt2_v<float> : peak;
                const float reduction = compress(20.f * std::log10(std::max(detector, 1e-6f)));
                const float gain = dbToGain(outputDb() - reduction);
                for (std::size_t c = 0; c < channels_; ++c) {
                    float y = in[c][f] * gain;
                    if (row_.voice == Voice::fet) y = std::tanh(.5f * y) / .5f; // Slight odd harmonics.
                    if (row_.voice == Voice::squeezer) y = std::tanh(1.2f * y) / 1.2f;
                    out[c][f] = y;
                }
                continue;
            }
            // Tremolos.
            const float depth = v(cDepth) / 100.f;
            phase_ += 2 * std::numbers::pi * v(cRate) / rate_;
            if (phase_ >= 2 * std::numbers::pi) phase_ -= 2 * std::numbers::pi;
            if (core == E::panner) {
                const float w = v(cWaveform); // Between two shapes while the switch moves.
                const int lower = std::min(1, static_cast<int>(w));
                const float u = shape(phase_, lower) + (w - static_cast<float>(lower)) * (shape(phase_, lower + 1) - shape(phase_, lower));
                const float position = depth * (2 * u - 1);
                if (channels_ == 2) {
                    out[0][f] = in[0][f] * std::min(1.f, 1 - position);
                    out[1][f] = in[1][f] * std::min(1.f, 1 + position);
                } else
                    out[0][f] = in[0][f];
                continue;
            }
            float u = shape(phase_, 0);
            float d = depth;
            switch (row_.voice) {
            case Voice::bias: { // A squashed swing; deeper the harder it is played.
                float level = 0;
                for (std::size_t c = 0; c < channels_; ++c) level = std::max(level, std::abs(in[c][f]));
                envelope_ = flush(std::max(level, envelope_ * playing_));
                u = std::pow(u, .6f);
                d *= .55f + .45f * std::min(1.f, envelope_ / .1f);
                break;
            }
            case Voice::optical1: case Voice::optical2: { // The lamp (triangle / square) lights the cell.
                const float lamp = shape(phase_, row_.voice == Voice::optical1 ? 1 : 2);
                cell_ = flush(lamp + (lamp > cell_ ? lampRise_ : lampFall_) * (cell_ - lamp));
                u = cell_;
                break;
            }
            case Voice::chopper: chop_ = flush(chop_ + chopEdge_ * (shape(phase_, 2) - chop_)); u = chop_; break;
            default: break;
            }
            if (core == E::harmonic) { // Lows and highs swung against each other; still, they sum flat.
                for (std::size_t c = 0; c < channels_; ++c) {
                    const float low = flush(low_.tick(in[c][f], c)), high = in[c][f] - low;
                    out[c][f] = low * (1 - d * u) + high * (1 - d * (1 - u));
                }
                continue;
            }
            for (std::size_t c = 0; c < channels_; ++c) out[c][f] = in[c][f] * (1 - d * u);
        }
    }

    std::uint32_t fadeFor(std::uint32_t frames) const noexcept {
        return heard_ ? std::max(frames, static_cast<std::uint32_t>(fadeMs * 0.001 * rate_)) : frames;
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        for (std::uint8_t i = 0; i < row_.count; ++i) {
            const auto c = row_.panel[i].ctl;
            const auto &d = ctls[c];
            if (id != d.id) continue;
            if (!inside(value, d.minimum, d.maximum) || (d.discrete && value != std::round(value))) return false;
            // Knobs and switches move over at least fadeMs (a switch passes between its positions).
            value_[c].set(value, fadeFor(frames));
            return true;
        }
        return false;
    }
    void clear() noexcept override {
        for (auto &r : value_) r.snap(r.target);
        mean_ = reduction_ = fast_ = slow_ = memory_ = sustained_ = 0;
        level_ = -120;
        heard_ = false;
        envelope_ = cell_ = chop_ = 0;
        phase_ = 0;
        low_.clear();
    }

    const Row &row_;
    double rate_, phase_{};
    std::array<Ramp, ctlCount> value_{};
    bool heard_{};
    float rms_{}, mean_{}, reduction_{}, fast_{}, slow_{}, memory_{}, sustained_{}, level_{-120};
    const float optoRise_ = follow(.010, rate_), optoFast_ = follow(.060, rate_), memoryCharge_ = 1 - follow(2.0, rate_), memoryDrain_ = 1 - follow(10.0, rate_);
    float lampRise_{}, lampFall_{}, chopEdge_{}, playing_{}, envelope_{}, cell_{}, chop_{};
    Biquad low_{};
};

} // namespace

bool isTopologyEffect(std::string_view typeId) { return findRow(typeId) != nullptr; }
EffectCore topologyEffectCore(std::string_view typeId) { return findRow(typeId)->core; }

std::vector<ParameterDefinition> topologyEffectParameters(std::string_view typeId) {
    const auto *r = findRow(typeId);
    if (!r) return {};
    std::vector<ParameterDefinition> out;
    for (std::uint8_t i = 0; i < r->count; ++i) {
        const auto &d = ctls[r->panel[i].ctl];
        out.push_back({std::string(d.id), std::string(d.unit), d.minimum, d.maximum, r->panel[i].value, 1,
                       d.discrete ? 0u : 64u, d.discrete, d.logarithmic});
    }
    out.push_back({"bypass", "boolean", 0, 1, 0, 1, 0, true});
    return out;
}

std::span<const std::string_view> topologyEffectChoices(std::string_view id) {
    static constexpr std::array<std::string_view, 4> fetRatio{"4:1", "8:1", "12:1", "20:1"};
    static constexpr std::array<std::string_view, 3> waveform{"Sine", "Triangle", "Square"};
    if (id == "fet_ratio") return fetRatio;
    if (id == "waveform") return waveform;
    return {};
}

ModuleDefinition makeTopologyEffect(std::string_view typeId, const NodeSpec &node, const ProcessSpec &spec) {
    const auto *r = findRow(typeId);
    if (!r) throw std::invalid_argument("not a topology effect");
    if (node.channels != 1 && node.channels != 2) throw std::invalid_argument("effects require one or two channels");
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.parameters = topologyEffectParameters(typeId);
    return ModuleDefinition{std::move(descriptor), std::make_unique<TopologyEffect>(node, spec, *r)};
}

bool hasOwnPanelSince3C(std::string_view typeId) {
    for (const auto *t : {"modulation.phaser.m003", "modulation.phaser.m004", "modulation.phaser.m006",
                          "modulation.phaser.m017", "reverb.m071", "reverb.m077", "reverb.m046", "reverb.m042"})
        if (typeId == t) return true;
    return false;
}

std::string_view catalogueEffectParameterFrom9(std::string_view typeId, std::string_view id) {
    if (id == "bypass") return id;
    if (const auto *r = findRow(typeId)) {
        const auto ownSame = [&](Ctl c) -> std::string_view { return has(*r, c) ? ctls[c].id : std::string_view{}; };
        switch (r->voice) {
        case Voice::vca:
            for (const auto c : {cThreshold, cRatio, cAttack, cRelease, cMakeup})
                if (id == ctls[c].id) return ctls[c].id;
            return {};
        // The others' output controls are set so the model is as loud as before at a guitar's
        // level; an old Makeup is not carried over (on the FET and vari-mu Output now also adds to
        // Input), so an old project opens at that level.
        case Voice::variMu: return id == "attack" || id == "release" ? id : std::string_view{};
        case Voice::jfet: return id == "attack" ? id : std::string_view{};
        case Voice::fet: case Voice::opto: case Voice::dyno: case Voice::squeezer: case Voice::sustainer: return {};
        default: // Tremolos: rate and depth everywhere; the waveform where the panel has it.
            if (id == "rate" || id == "depth") return id;
            return id == "waveform" ? ownSame(cWaveform) : std::string_view{};
        }
    }
    const bool oneKnob = typeId == "modulation.phaser.m003" || typeId == "modulation.phaser.m004";
    const bool vibe = typeId == "modulation.phaser.m006" || typeId == "modulation.phaser.m017";
    if (oneKnob) return id == "rate" ? "speed" : id == "mix" ? "ex_mix" : std::string_view{};
    if (vibe) return id == "rate" ? "speed" : id == "depth" ? "intensity" : std::string_view{};
    const bool spring = typeId == "reverb.m071" || typeId == "reverb.m077";
    const bool plate = typeId == "reverb.m046" || typeId == "reverb.m042";
    if (spring) {
        if (id == "decay" || id == "mix") return id;
        if (id == "predelay") return "ex_predelay";
        if (id == "damping") return "ex_damping";
        if (id == "low_cut") return "ex_low_cut";
        return {};
    }
    if (plate) return id == "early" ? std::string_view{} : id;
    return {};
}

} // namespace bessel
