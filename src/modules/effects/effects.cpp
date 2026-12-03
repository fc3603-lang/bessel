#include "bessel/modules/effects.hpp"
#include "effect_core.hpp"
#include "bessel/modules/amp_topologies.hpp"
#include "bessel/modules/drive_topologies.hpp"
#include "bessel/modules/effect_topologies.hpp"
#include "bessel/modules/cab_models.hpp"
#include "bessel/engine/signal_tap.hpp"
#include "bessel/engine/pitch.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <complex>
#include <numbers>
#include <optional>
#include <stdexcept>

namespace bessel {
namespace {
using namespace fx;

// eq.parametric (24): five bands in series, each Peak, Low shelf, High shelf
// (slope 1), High-pass or Low-pass (Butterworth, 12 or 24 dB/oct), each
// switchable; frequency, Q (peak only) and gain glide, and the filters are
// redesigned every `chunk` frames while they do. Frequencies stay below
// 0.45 x the sample rate.
// One band's filters (second: the other half of a 24 dB/oct pass filter); hz already limited.
void designPeqBand(Biquad &first, Biquad &second, int type, int slope, double rate, double hz, double q, double gain) noexcept {
    switch (type) {
    case 0: first.peaking(rate, hz, q, gain); break;
    case 1: first.shelf(rate, hz, gain, false); break;
    case 2: first.shelf(rate, hz, gain, true); break;
    default: {
        const bool high = type == 3;
        // Butterworth: one section of Q 1/sqrt(2), or two of 0.5412 and 1.3066.
        const double q1 = slope ? 0.54119610 : 0.70710678, q2 = 1.30656296;
        if (high) first.highpass(rate, hz, q1); else first.lowpass(rate, hz, q1);
        if (slope) { if (high) second.highpass(rate, hz, q2); else second.lowpass(rate, hz, q2); }
    }
    }
}
class ParametricEq final : public Effect {
  public:
    ParametricEq(const NodeSpec &node, const ProcessSpec &spec, std::shared_ptr<SignalTap> tap = nullptr)
        : Effect(node, spec), rate_(spec.sampleRate), tap_(std::move(tap)) {
        for (std::size_t b = 0; b < peqBands; ++b) {
            auto &band = bands_[b];
            band.freq.snap(peqDefaultHz[b]); band.q.snap(1); band.gain.snap(0);
            design(band);
        }
    }

  private:
    static constexpr std::uint32_t chunk = 16;
    struct Band {
        Ramp freq, q, gain;
        int type{0}, slope{0};
        bool on{true};
        Biquad first, second; // second: the other half of a 24 dB/oct pass filter.
        bool twoStages() const noexcept { return (type == 3 || type == 4) && slope == 1; }
        bool moving() const noexcept { return freq.moving() || q.moving() || gain.moving(); }
    };
    void design(Band &band) noexcept {
        designPeqBand(band.first, band.second, band.type, band.slope, rate_, std::min<double>(band.freq.current, rate_ * 0.45),
                      band.q.current, band.gain.current);
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(chunk, frames - done);
            for (auto &band : bands_)
                if (band.moving()) {
                    band.freq.advance(count); band.q.advance(count); band.gain.advance(count);
                    design(band);
                }
            for (std::size_t c = 0; c < channels_; ++c)
                for (std::uint32_t f = done; f < done + count; ++f) {
                    float x = in[c][f];
                    for (auto &band : bands_) {
                        if (!band.on) continue;
                        x = band.first.tick(x, c);
                        if (band.twoStages()) x = band.second.tick(x, c);
                    }
                    out[c][f] = x;
                }
            done += count;
        }
        if (tap_) tap_->write(out[0], channels_ > 1 ? out[1] : nullptr, frames);
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        // "b<1-5>_<name>"
        if (id.size() < 4 || id[0] != 'b' || id[1] < '1' || id[1] > '0' + static_cast<int>(peqBands) || id[2] != '_')
            return false;
        auto &band = bands_[static_cast<std::size_t>(id[1] - '1')];
        const auto name = id.substr(3);
        const auto whole = [&](float top) { return inside(value, 0, top) && std::trunc(value) == value; };
        // A switched band starts from silence, not from history left over from before.
        const auto restart = [&](auto &field, int now) {
            if (field != now) { band.first.clear(); band.second.clear(); }
            field = now;
        };
        if (name == "on") { if (!whole(1)) return false; const bool on = value != 0; if (on != band.on) { band.first.clear(); band.second.clear(); } band.on = on; }
        else if (name == "type") { if (!whole(4)) return false; restart(band.type, static_cast<int>(value)); }
        else if (name == "slope") { if (!whole(1)) return false; restart(band.slope, static_cast<int>(value)); }
        else if (name == "freq") { if (!inside(value, 20, 20000)) return false; band.freq.set(value, frames); }
        else if (name == "q") { if (!inside(value, .2f, 16)) return false; band.q.set(value, frames); }
        else if (name == "gain") { if (!inside(value, -18, 18)) return false; band.gain.set(value, frames); }
        else return false;
        if (!band.moving()) design(band);
        return true;
    }
    void clear() noexcept override {
        for (auto &band : bands_) {
            band.freq.snap(band.freq.target); band.q.snap(band.q.target); band.gain.snap(band.gain.target);
            band.first.clear(); band.second.clear();
            design(band);
        }
    }
    double rate_;
    std::array<Band, peqBands> bands_;
    std::shared_ptr<SignalTap> tap_;
};

// filter.basic (11): one biquad: Low-pass, High-pass, Band-pass (0 dB at the
// centre; Q for these three) or Low / High shelf (slope 1; gain for these).
// Frequency, Q and gain glide; frequency stays below 0.45 x the sample rate.
class BasicFilter final : public Effect {
  public:
    BasicFilter(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        freq_.snap(1000); q_.snap(.70710678f); gain_.snap(0);
        design();
    }

  private:
    static constexpr std::uint32_t chunk = 16;
    void design() noexcept {
        const double hz = std::min<double>(freq_.current, rate_ * 0.45);
        switch (type_) {
        case 0: filter_.lowpass(rate_, hz, q_.current); break;
        case 1: filter_.highpass(rate_, hz, q_.current); break;
        case 2: filter_.bandpass(rate_, hz, q_.current); break;
        case 3: filter_.shelf(rate_, hz, gain_.current, false); break;
        default: filter_.shelf(rate_, hz, gain_.current, true); break;
        }
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(chunk, frames - done);
            if (freq_.moving() || q_.moving() || gain_.moving()) {
                freq_.advance(count); q_.advance(count); gain_.advance(count);
                design();
            }
            for (std::size_t c = 0; c < channels_; ++c)
                for (std::uint32_t f = done; f < done + count; ++f) out[c][f] = filter_.tick(in[c][f], c);
            done += count;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "type") { if (!inside(value, 0, 4) || std::trunc(value) != value) return false; type_ = static_cast<int>(value); }
        else if (id == "freq") { if (!inside(value, 20, 20000)) return false; freq_.set(value, frames); }
        else if (id == "q") { if (!inside(value, .25f, 16)) return false; q_.set(value, frames); }
        else if (id == "gain") { if (!inside(value, -18, 18)) return false; gain_.set(value, frames); }
        else return false;
        if (!(freq_.moving() || q_.moving() || gain_.moving())) design();
        return true;
    }
    void clear() noexcept override {
        freq_.snap(freq_.target); q_.snap(q_.target); gain_.snap(gain_.target);
        filter_.clear();
        design();
    }
    double rate_;
    int type_{0};
    Ramp freq_, q_, gain_;
    Biquad filter_;
};

// eq.graphic (15): ten octave-wide peaks (Q sqrt(2), one octave between the
// -3 dB points of a full boost) at fixed centres, then a level. A band whose
// centre is not below 0.45 x the sample rate is left out.
class GraphicEq final : public Effect {
  public:
    GraphicEq(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        for (std::size_t b = 0; b < geqBands; ++b) {
            gains_[b].snap(0);
            used_[b] = geqCentresHz[b] < rate_ * 0.45;
            design(b);
        }
        level_.snap(1);
    }

  private:
    static constexpr std::uint32_t chunk = 16;
    void design(std::size_t b) noexcept {
        if (used_[b]) bands_[b].peaking(rate_, geqCentresHz[b], geqQ, gains_[b].current);
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(chunk, frames - done);
            for (std::size_t b = 0; b < geqBands; ++b)
                if (gains_[b].moving()) { gains_[b].advance(count); design(b); }
            for (std::uint32_t f = done; f < done + count; ++f) {
                const float level = level_.next();
                for (std::size_t c = 0; c < channels_; ++c) {
                    float x = in[c][f];
                    for (std::size_t b = 0; b < geqBands; ++b)
                        if (used_[b]) x = bands_[b].tick(x, c);
                    out[c][f] = x * level;
                }
            }
            done += count;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "level") {
            if (!inside(value, -24, 12)) return false;
            level_.set(std::pow(10.f, value / 20.f), frames);
            return true;
        }
        for (std::size_t b = 0; b < geqBands; ++b)
            if (id == geqIds[b]) {
                if (!inside(value, -12, 12)) return false;
                gains_[b].set(value, frames);
                if (!frames) design(b);
                return true;
            }
        return false;
    }
    void clear() noexcept override {
        for (std::size_t b = 0; b < geqBands; ++b) { gains_[b].snap(gains_[b].target); bands_[b].clear(); design(b); }
        level_.snap(level_.target);
    }
    double rate_;
    std::array<Ramp, geqBands> gains_;
    std::array<Biquad, geqBands> bands_;
    std::array<bool, geqBands> used_{};
    Ramp level_;
};

// filter.wah (41): a resonant band-pass (0 dB at its peak) whose centre is
// heel x (toe / heel)^(position / 100): a log sweep. Auto-engage, with a
// short crossfade between dry and wah:
//   Off: always on.
//   Heel: on while the position is above the threshold; once it is back at
//         or below it for `wait` ms, off.
//   Motion: on when the position moves; `wait` ms without movement, off.
class Wah final : public Effect {
  public:
    Wah(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        position_.snap(50); heel_.snap(350); toe_.snap(2200); q_.snap(3);
        engaged_.snap(1);
        design();
    }

  private:
    static constexpr std::uint32_t chunk = 16;
    void design() noexcept {
        const double hz = heel_.current * std::pow(static_cast<double>(toe_.current) / heel_.current,
                                                   position_.current / 100.0);
        filter_.bandpass(rate_, std::min(hz, rate_ * 0.45), q_.current);
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        const auto waitFrames = static_cast<std::uint32_t>(waitMs_ * 0.001 * rate_);
        const auto fade = static_cast<std::uint32_t>(wahFadeMs * 0.001 * rate_);
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(chunk, frames - done);
            if (position_.moving() || heel_.moving() || toe_.moving() || q_.moving()) {
                position_.advance(count); heel_.advance(count); toe_.advance(count); q_.advance(count);
                design();
            }
            // Auto-engage, decided once per chunk.
            // Off is a state of its own: a longer wait set while off does not switch it back on.
            if (mode_ == 0) off_ = false;
            else {
                const bool active = mode_ == 1 ? position_.target > threshold_ : moved_;
                moved_ = false;
                if (active) { idle_ = 0; off_ = false; }
                else if (!off_ && (idle_ += count) >= waitFrames) off_ = true;
            }
            const bool on = !off_;
            if (static_cast<float>(on) != engaged_.target) engaged_.set(on ? 1.f : 0.f, std::max(fade, 1u));
            for (std::uint32_t f = done; f < done + count; ++f) {
                const float amount = engaged_.next();
                for (std::size_t c = 0; c < channels_; ++c) {
                    const float x = in[c][f], y = filter_.tick(x, c);
                    out[c][f] = x + (y - x) * amount;
                }
            }
            done += count;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "position") {
            if (!inside(value, 0, 100)) return false;
            if (value != position_.target) moved_ = true;
            position_.set(value, frames);
        } else if (id == "heel") { if (!inside(value, 100, 4000)) return false; heel_.set(value, frames); }
        else if (id == "toe") { if (!inside(value, 100, 4000)) return false; toe_.set(value, frames); }
        else if (id == "q") { if (!inside(value, .5f, 12)) return false; q_.set(value, frames); }
        else if (id == "auto") {
            if (!inside(value, 0, 2) || std::trunc(value) != value) return false;
            const int mode = static_cast<int>(value);
            if (mode != mode_) { idle_ = 0; off_ = mode == 2; moved_ = false; } // Motion starts off.
            mode_ = mode;
            return true;
        } else if (id == "threshold") { if (!inside(value, 1, 20)) return false; threshold_ = value; return true; }
        else if (id == "wait") { if (!inside(value, 50, 2000)) return false; waitMs_ = value; return true; }
        else return false;
        if (!frames) design();
        return true;
    }
    void clear() noexcept override {
        position_.snap(position_.target); heel_.snap(heel_.target); toe_.snap(toe_.target); q_.snap(q_.target);
        filter_.clear();
        // Motion mode starts off (nothing has moved yet); the others on.
        idle_ = 0;
        off_ = mode_ == 2;
        moved_ = false;
        engaged_.snap(mode_ == 2 ? 0.f : 1.f);
        design();
    }
    double rate_;
    Ramp position_, heel_, toe_, q_, engaged_;
    Biquad filter_;
    int mode_{0};
    float threshold_{5}, waitMs_{300};
    std::uint32_t idle_{};
    bool moved_{}, off_{};
};

// filter.formant (13): three parallel resonances (band-passes, 0 dB peaks, Q =
// centre / bandwidth) weighted by their levels, at formants interpolated from
// vowel A to vowel B by the position (frequencies on a log scale, levels in
// dB and bandwidths linearly), mixed with the dry signal.
class Formant final : public Effect {
  public:
    Formant(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        position_.snap(0); mix_.snap(.75f);
        design();
    }

  private:
    static constexpr std::uint32_t chunk = 16;
    void design() noexcept {
        const auto &a = formantVowels[static_cast<std::size_t>(vowelA_)];
        const auto &b = formantVowels[static_cast<std::size_t>(vowelB_)];
        const double t = position_.current / 100.0;
        for (std::size_t k = 0; k < 3; ++k) {
            const double hz = a.hz[k] * std::pow(b.hz[k] / a.hz[k], t);
            const double width = a.width[k] + (b.width[k] - a.width[k]) * t;
            const double db = a.db[k] + (b.db[k] - a.db[k]) * t;
            bands_[k].bandpass(rate_, std::min(hz, rate_ * 0.45), hz / width);
            levels_[k] = static_cast<float>(std::pow(10.0, db / 20.0));
        }
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(chunk, frames - done);
            if (position_.moving()) { position_.advance(count); design(); }
            for (std::uint32_t f = done; f < done + count; ++f) {
                const float mix = mix_.next();
                for (std::size_t c = 0; c < channels_; ++c) {
                    const float x = in[c][f];
                    float wet = 0;
                    for (std::size_t k = 0; k < 3; ++k) wet += bands_[k].tick(x, c) * levels_[k];
                    out[c][f] = x + (wet - x) * mix;
                }
            }
            done += count;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        const auto vowel = [&](int &target) {
            if (!inside(value, 0, 4) || std::trunc(value) != value) return false;
            target = static_cast<int>(value);
            design();
            return true;
        };
        if (id == "vowel_a") return vowel(vowelA_);
        if (id == "vowel_b") return vowel(vowelB_);
        if (id == "position") { if (!inside(value, 0, 100)) return false; position_.set(value, frames); if (!frames) design(); return true; }
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        return false;
    }
    void clear() noexcept override {
        position_.snap(position_.target); mix_.snap(mix_.target);
        for (auto &band : bands_) band.clear();
        design();
    }
    double rate_;
    int vowelA_{0}, vowelB_{2};
    Ramp position_, mix_;
    std::array<Biquad, 3> bands_;
    std::array<float, 3> levels_{};
};

// Linkwitz-Riley 4th order: two Butterworth sections (Q 1/sqrt(2)) in series.
// A low and a high one at the same corner sum to an all-pass (flat level).
// Butterworth 4th order (two sections); twice in series it is Linkwitz-Riley 8th order.
struct Bw4 {
    Biquad a, b;
    void design(double rate, double hz, bool high) noexcept {
        constexpr double q1 = 0.54119610014619698, q2 = 1.3065629648763766;
        if (high) { a.highpass(rate, hz, q1); b.highpass(rate, hz, q2); }
        else { a.lowpass(rate, hz, q1); b.lowpass(rate, hz, q2); }
    }
    float tick(float x, std::size_t c) noexcept { return b.tick(a.tick(x, c), c); }
    void clear() noexcept { a.clear(); b.clear(); }
};
struct Lr4 {
    Biquad a, b;
    void design(double rate, double hz, bool high) noexcept {
        const double q = 0.70710678118654752;
        if (high) { a.highpass(rate, hz, q); b.highpass(rate, hz, q); }
        else { a.lowpass(rate, hz, q); b.lowpass(rate, hz, q); }
    }
    float tick(float x, std::size_t c) noexcept { return b.tick(a.tick(x, c), c); }
    void clear() noexcept { a.clear(); b.clear(); }
};

// dynamics.multiband (20): three bands split at the low and high crossovers
// (Linkwitz-Riley 4th order; the low band also passes the high crossover's
// all-pass, so at 1:1 the bands sum to a flat level). Each band has a peak
// compressor: above its threshold its level rises 1 / ratio as much; attack
// and release are the detector's times. The low crossover stays below the
// high one (at most 0.8 x it).
class MultibandCompressor final : public Effect {
  public:
    MultibandCompressor(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        for (auto &band : bands_) band.configure(rate_);
        design();
    }

  private:
    struct Band {
        float thresholdDb{-18}, ratio{1}, attackMs{20}, releaseMs{120};
        float attack{}, release{}, decay{}, envelope{}, gain{1};
        void configure(double rate) noexcept {
            attack = 1.f - static_cast<float>(std::exp(-1.0 / (attackMs * 0.001 * rate)));
            release = 1.f - static_cast<float>(std::exp(-1.0 / (releaseMs * 0.001 * rate)));
            decay = 1.f - release;
        }
        // The gain for this sample: the peak (held, falling at the release rate) sets the target,
        // and the gain moves to it at the attack rate going down, the release rate coming up, so
        // a threshold or ratio change never jumps.
        float step(float peak) noexcept {
            envelope = std::max(peak, envelope * decay);
            if (envelope < 1e-20f) envelope = 0;
            float target = 1;
            if (ratio > 1 && envelope > 0) {
                const float over = 20.f * std::log10(envelope) - thresholdDb;
                if (over > 0) target = std::pow(10.f, -over * (1.f - 1.f / ratio) / 20.f);
            }
            gain += (target - gain) * (target < gain ? attack : release);
            return gain;
        }
    };
    static constexpr std::uint32_t chunk = 16;
    void design() noexcept {
        // The glides run on log2 of the frequency.
        const double high = std::min<double>(std::exp2(highHz_.current), rate_ * 0.45);
        const double low = std::min<double>(std::exp2(lowHz_.current), high * 0.8);
        lowLp_.design(rate_, low, false); lowHp_.design(rate_, low, true);
        midLp_.design(rate_, high, false); midHp_.design(rate_, high, true);
        apLp_.design(rate_, high, false); apHp_.design(rate_, high, true);
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (f % chunk == 0 && (lowHz_.moving() || highHz_.moving())) {
                lowHz_.advance(chunk); highHz_.advance(chunk);
                design();
            }
            std::array<std::array<float, maxChannels>, 3> split{};
            std::array<float, 3> peaks{};
            for (std::size_t c = 0; c < channels_; ++c) {
                const float x = in[c][f];
                const float lowIn = lowLp_.tick(x, c), rest = lowHp_.tick(x, c);
                split[0][c] = apLp_.tick(lowIn, c) + apHp_.tick(lowIn, c); // All-pass at the high corner.
                split[1][c] = midLp_.tick(rest, c);
                split[2][c] = midHp_.tick(rest, c);
                for (std::size_t b = 0; b < 3; ++b) peaks[b] = std::max(peaks[b], std::abs(split[b][c]));
            }
            std::array<float, 3> gains{};
            for (std::size_t b = 0; b < 3; ++b) gains[b] = bands_[b].step(peaks[b]);
            for (std::size_t c = 0; c < channels_; ++c)
                out[c][f] = split[0][c] * gains[0] + split[1][c] * gains[1] + split[2][c] * gains[2];
        }
    }
    bool set(std::string_view id, float value, std::uint32_t) noexcept override {
        // Crossovers glide (a jump of the filters would burst).
        const auto glide = static_cast<std::uint32_t>(multibandGlideMs * 0.001 * rate_);
        if (id == "low_x") { if (!inside(value, 40, 1500)) return false; lowHz_.set(std::log2(value), glide); return true; }
        if (id == "high_x") { if (!inside(value, 300, 12000)) return false; highHz_.set(std::log2(value), glide); return true; }
        if (id.size() < 3 || id[1] != '_') return false;
        const std::size_t b = id[0] == 'l' ? 0 : id[0] == 'm' ? 1 : id[0] == 'h' ? 2 : 3;
        if (b == 3) return false;
        auto &band = bands_[b];
        const auto name = id.substr(2);
        if (name == "threshold") { if (!inside(value, -80, 0)) return false; band.thresholdDb = value; }
        else if (name == "ratio") { if (!inside(value, 1, 20)) return false; band.ratio = value; }
        else if (name == "attack") { if (!inside(value, .1f, 200)) return false; band.attackMs = value; }
        else if (name == "release") { if (!inside(value, 5, 2000)) return false; band.releaseMs = value; }
        else return false;
        band.configure(rate_);
        return true;
    }
    void clear() noexcept override {
        for (auto *f : {&lowLp_, &lowHp_, &midLp_, &midHp_, &apLp_, &apHp_}) f->clear();
        for (auto &band : bands_) { band.envelope = 0; band.gain = 1; }
        lowHz_.snap(lowHz_.target); highHz_.snap(highHz_.target);
        design();
    }
    double rate_;
    Ramp lowHz_{7.1292830f, 7.1292830f}, highHz_{11.287712f, 11.287712f}; // log2 140, log2 2500.
    Lr4 lowLp_, lowHp_, midLp_, midHp_, apLp_, apHp_;
    std::array<Band, 3> bands_;
};

// distortion.dynamic (09): a soft clipper whose drive follows the playing. The
// base drive (0-10) adds 3.6 dB a step over a fixed 20 dB; the dynamic
// response adds up to 0.6 dB of drive for each dB the input envelope (2 ms
// attack, 80 ms release) is above -30 dBFS, or takes it away below. The
// output is scaled so that a -26 dBFS peak at the base drive leaves at the
// same peak, then the level.
class DynamicDistortion final : public Effect {
  public:
    DynamicDistortion(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        attack_ = 1.f - static_cast<float>(std::exp(-1.0 / (0.002 * rate_)));
        release_ = 1.f - static_cast<float>(std::exp(-1.0 / (0.080 * rate_)));
        level_.snap(1);
        configure();
    }

  private:
    void configure() noexcept {
        const float g = dbToGain(overdriveInputDb + drive_.current * overdriveDbPerStep);
        makeup_ = driveReferencePeak / std::tanh(g * driveReferencePeak);
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (f % 16 == 0 && drive_.moving()) { drive_.advance(16); configure(); }
            const float response = response_.next();
            float peak = 0;
            for (std::size_t c = 0; c < channels_; ++c) peak = std::max(peak, std::abs(in[c][f]));
            envelope_ += (peak - envelope_) * (peak > envelope_ ? attack_ : release_);
            if (envelope_ < 1e-20f) envelope_ = 0;
            const float envelopeDb = envelope_ > 1e-6f ? 20.f * std::log10(envelope_) : -120.f;
            const float driveDb = overdriveInputDb + drive_.current * overdriveDbPerStep +
                                  std::clamp(response * .6f * (envelopeDb + 30.f), -24.f, 24.f);
            const float g = dbToGain(driveDb), level = level_.next();
            for (std::size_t c = 0; c < channels_; ++c) out[c][f] = std::tanh(g * in[c][f]) * makeup_ * level;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "drive") { if (!inside(value, 0, 10)) return false; drive_.set(value, std::max(frames, 64u)); }
        else if (id == "response") { if (!inside(value, 0, 100)) return false; response_.set(value / 100, std::max(frames, 64u)); }
        else if (id == "level") { if (!inside(value, -60, 12)) return false; level_.set(dbToGain(value), frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        envelope_ = 0;
        level_.snap(level_.target); drive_.snap(drive_.target); response_.snap(response_.target);
        configure();
    }
    double rate_;
    float attack_{}, release_{}, envelope_{}, makeup_{1};
    Ramp level_, drive_{2, 2}, response_{.5f, .5f};
};

// stereo.enhancer (10): mid / side width (100 % as it is, 0 % mid only, 200 %
// twice the side), then balance (centre: both as they are; to one side the
// other falls linearly to silence at 100 %), mixed with the input. A
// one-channel node passes as it is (no side, no sides).
class StereoEnhancer final : public Effect {
  public:
    StereoEnhancer(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec) {
        width_.snap(1); balance_.snap(0); mix_.snap(1);
    }

  private:
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float width = width_.next(), balance = balance_.next(), mix = mix_.next();
            if (channels_ < 2) { out[0][f] = in[0][f]; continue; }
            const float l = in[0][f], r = in[1][f];
            const float mid = (l + r) * .5f, side = (l - r) * .5f * width;
            float wl = mid + side, wr = mid - side;
            wl *= balance > 0 ? 1 - balance : 1.f;
            wr *= balance < 0 ? 1 + balance : 1.f;
            out[0][f] = l + (wl - l) * mix;
            out[1][f] = r + (wr - r) * mix;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "width") { if (!inside(value, 0, 200)) return false; width_.set(value / 100, frames); }
        else if (id == "balance") { if (!inside(value, -100, 100)) return false; balance_.set(value / 100, frames); }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else return false;
        return true;
    }
    void clear() noexcept override { width_.snap(width_.target); balance_.snap(balance_.target); mix_.snap(mix_.target); }
    Ramp width_, balance_, mix_;
};

// volume.pan (40): volume (its -80 dB bottom is silence) times the pedal's
// gain, then pan. The pedal position (0-100 %, the parameter a Control Map
// entry drives) goes from the heel level to the toe level (either may be
// silence at the -80 dB bottom): along dB with the Log volume curve, along
// linear gain with the Linear curve; the ends are the same either way. Pan
// on a stereo node: centre leaves both, to one side the other falls linearly
// to silence; a one-channel node has nothing to pan.
class VolumePan final : public Effect {
  public:
    VolumePan(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec) {
        gain_.snap(1); pan_.snap(0);
    }

  private:
    static float amplitude(float db) noexcept { return db <= volumeMuteDb ? 0.f : dbToGain(db); }
    float target() const noexcept {
        const float t = pedal_ / 100;
        float pedal;
        if (linear_) pedal = amplitude(heelDb_) + (amplitude(toeDb_) - amplitude(heelDb_)) * t;
        else if ((t == 0 && heelDb_ <= volumeMuteDb) || (t == 1 && toeDb_ <= volumeMuteDb)) pedal = 0;
        else {
            // A silent end counts as the -60 dB of the manual's range along the way.
            const float heel = std::max(heelDb_, volumeCurveFloorDb), toe = std::max(toeDb_, volumeCurveFloorDb);
            pedal = dbToGain(heel + (toe - heel) * t);
        }
        return amplitude(volumeDb_) * pedal;
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float gain = gain_.next(), pan = pan_.next();
            if (channels_ < 2) { out[0][f] = in[0][f] * gain; continue; }
            out[0][f] = in[0][f] * gain * (pan > 0 ? 1 - pan : 1.f);
            out[1][f] = in[1][f] * gain * (pan < 0 ? 1 + pan : 1.f);
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "volume") { if (!inside(value, volumeMuteDb, 12)) return false; volumeDb_ = value; }
        else if (id == "pedal") { if (!inside(value, 0, 100)) return false; pedal_ = value; }
        else if (id == "heel") { if (!inside(value, volumeMuteDb, 12)) return false; heelDb_ = value; }
        else if (id == "toe") { if (!inside(value, volumeMuteDb, 12)) return false; toeDb_ = value; }
        else if (id == "curve") { if (value != 0 && value != 1) return false; linear_ = value == 0; }
        else if (id == "pan") { if (!inside(value, -100, 100)) return false; pan_.set(value / 100, frames); return true; }
        else return false;
        gain_.set(target(), std::max(frames, 64u)); // Every gain change glides.
        return true;
    }
    void clear() noexcept override { gain_.snap(target()); pan_.snap(pan_.target); }
    float volumeDb_{0}, pedal_{100}, heelDb_{volumeMuteDb}, toeDb_{0};
    bool linear_{};
    Ramp gain_, pan_;
};

float onePole(double hz, double rate) noexcept;

// ---------------------------------------------------------------- multi-tap delays
// A circular line read at a fractional delay (linear interpolation). Allocated
// when the module is made.
struct TapLine {
    std::vector<float> data;
    std::size_t at{};
    explicit TapLine(std::size_t frames = 2) : data(std::max<std::size_t>(frames, 2)) {}
    void push(float x) noexcept {
        data[at] = x;
        if (++at == data.size()) at = 0;
    }
    // The sample written `delay` frames before the last push (1 <= delay < size).
    float read(float delay) const noexcept {
        const float d = std::clamp(delay, 1.f, static_cast<float>(data.size() - 2));
        const auto whole = static_cast<std::size_t>(d);
        const float frac = d - static_cast<float>(whole);
        const auto index = [&](std::size_t back) { return (at + data.size() - back) % data.size(); };
        const float a = data[index(whole)], b = data[index(whole + 1)];
        return a + (b - a) * frac;
    }
    void clear() noexcept { std::fill(data.begin(), data.end(), 0.f); at = 0; }
};
// A delay time that changes by crossfading from the old read position to the new one over
// delayCrossfadeFrames (a moving read position would sweep the pitch). A change while one
// fade runs starts when it ends.
struct FadeTime {
    float now{1}, old{1}, target{1};
    std::uint32_t left{};
    void snap(float frames) noexcept { now = old = target = frames; left = 0; }
    void set(float frames) noexcept { target = frames; }
    // Per sample: the weight of `now` (1 when no fade runs).
    float step() noexcept {
        if (left == 0) {
            if (now == target) return 1.f;
            old = now; now = target; left = delayCrossfadeFrames;
        }
        return 1.f - static_cast<float>(--left) / static_cast<float>(delayCrossfadeFrames);
    }
};
std::size_t framesFor(double ms, double rate) { return static_cast<std::size_t>(std::ceil(ms * rate / 1000.0)) + 4; }
// Pan by balance (as Volume/Pan): centre leaves both sides, to one side the other falls linearly.
std::array<float, 2> balanceGains(float pan) noexcept { return {pan > 0 ? 1 - pan : 1.f, pan < 0 ? 1 + pan : 1.f}; }
float muteOrGain(float db) noexcept { return db <= volumeMuteDb ? 0.f : dbToGain(db); }

// delay.multitap (22): four taps, each with its own line so its feedback repeats only itself
// (the next repeat one tap time later). Each: on / off, time (free) or a note value (Sync, at
// the host tempo), level (its -80 dB bottom is silence), pan, feedback. The input (both sides
// averaged) feeds the taps; out = dry x (1 - mix) + wet x mix. Times glide.
class MultitapDelay final : public Effect {
  public:
    MultitapDelay(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        for (std::size_t t = 0; t < 4; ++t) {
            auto &tap = taps_[t];
            tap.line = TapLine(framesFor(multitapMaximumMs, rate_));
            tap.ms = multitapDefaultMs[t];
            tap.division = multitapDefaultDivision[t];
            tap.on = t == 0;
            tap.frames.snap(static_cast<float>(timeFrames(tap)));
            tap.level.snap(dbToGain(-6));
            tap.pan.snap(0);
            tap.feedback.snap(0);
        }
        mix_.snap(.25f);
    }
    void setTempo(double beatsPerMinute) noexcept override {
        if (!(beatsPerMinute > 0) || beatsPerMinute == tempo_) return;
        tempo_ = beatsPerMinute;
        for (auto &tap : taps_) retarget(tap);
    }

  private:
    struct Tap {
        TapLine line;
        float ms{250};
        int division{0};
        bool on{};
        FadeTime frames;
        Ramp level, pan, feedback;
    };
    double timeFrames(const Tap &tap) const noexcept {
        const double ms = synced_ ? std::min(multitapMaximumMs, delayDivisionBeats[static_cast<std::size_t>(tap.division)] * 60000.0 / tempo_)
                                  : tap.ms;
        return std::clamp(ms * rate_ / 1000.0, 1.0, static_cast<double>(tap.line.data.size() - 3));
    }
    void retarget(Tap &tap) noexcept { tap.frames.set(static_cast<float>(timeFrames(tap))); }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            float mono = 0;
            for (std::size_t c = 0; c < channels_; ++c) mono += in[c][f];
            mono /= static_cast<float>(channels_);
            std::array<float, 2> wet{};
            for (auto &tap : taps_) {
                const float w = tap.frames.step();
                const float delayed = w < 1 ? tap.line.read(tap.frames.old) * (1 - w) + tap.line.read(tap.frames.now) * w
                                            : tap.line.read(tap.frames.now);
                const float level = tap.level.next(), pan = tap.pan.next(), feedback = tap.feedback.next();
                // An off tap's line is fed silence, so switching it on brings back no old tail.
                float x = tap.on ? mono + delayed * feedback : 0.f;
                if (std::abs(x) < 1e-20f) x = 0; // No subnormals in a dying tail.
                tap.line.push(x);
                if (!tap.on) continue;
                const auto g = channels_ < 2 ? std::array<float, 2>{1, 1} : balanceGains(pan); // Mono: no pan.
                wet[0] += delayed * level * g[0];
                wet[1] += delayed * level * g[1];
            }
            const float mix = mix_.next();
            if (channels_ < 2) wet[0] = (wet[0] + wet[1]) * .5f;
            for (std::size_t c = 0; c < channels_; ++c) out[c][f] = in[c][f] * (1 - mix) + wet[c] * mix;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "sync") {
            if (value != 0 && value != 1) return false;
            synced_ = value == 1;
            for (auto &tap : taps_) retarget(tap);
            return true;
        }
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        if (id.size() < 4 || id[0] != 't' || id[1] < '1' || id[1] > '4' || id[2] != '_') return false;
        auto &tap = taps_[static_cast<std::size_t>(id[1] - '1')];
        const auto name = id.substr(3);
        if (name == "on") { if (value != 0 && value != 1) return false; tap.on = value == 1; }
        else if (name == "time") { if (!inside(value, 1, multitapMaximumMs)) return false; tap.ms = value; retarget(tap); }
        else if (name == "division") {
            if (!inside(value, 0, delayDivisionBeats.size() - 1) || std::trunc(value) != value) return false;
            tap.division = static_cast<int>(value);
            retarget(tap);
        } else if (name == "level") { if (!inside(value, volumeMuteDb, 0)) return false; tap.level.set(muteOrGain(value), frames); }
        else if (name == "pan") { if (!inside(value, -100, 100)) return false; tap.pan.set(value / 100, frames); }
        else if (name == "feedback") { if (!inside(value, 0, 90)) return false; tap.feedback.set(value / 100, frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        for (auto &tap : taps_) {
            tap.line.clear();
            tap.frames.snap(tap.frames.target); tap.level.snap(tap.level.target);
            tap.pan.snap(tap.pan.target); tap.feedback.snap(tap.feedback.target);
        }
        mix_.snap(mix_.target);
    }
    double rate_, tempo_{120};
    bool synced_{};
    std::array<Tap, 4> taps_;
    Ramp mix_;
};

// The taps of a multi-tap line: where each reads (frames after the push) and its left /
// right gains, worked out when a setting changes (no per-sample pow or sqrt). A new layout
// crossfades in over delayCrossfadeFrames, so changing the count, spacing, levels or pan of
// the taps never clicks. A change while one fade runs starts when it ends.
struct TapLayout {
    int count{};
    std::array<float, 64> at{}, left{}, right{};
};
struct LayoutFade {
    TapLayout now, old, next;
    bool pending{};
    std::uint32_t left{};
    void snap(const TapLayout &layout) noexcept { now = old = next = layout; pending = false; left = 0; }
    void set(const TapLayout &layout) noexcept { next = layout; pending = true; }
    float step() noexcept {
        if (left == 0) {
            if (!pending) return 1.f;
            old = now; now = next; pending = false; left = delayCrossfadeFrames;
        }
        return 1.f - static_cast<float>(--left) / static_cast<float>(delayCrossfadeFrames);
    }
};
std::array<float, 2> readTaps(const TapLine &line, const TapLayout &layout) noexcept {
    std::array<float, 2> wet{};
    for (int n = 0; n < layout.count; ++n) {
        const float tap = line.read(layout.at[static_cast<std::size_t>(n)] + 1.f);
        wet[0] += tap * layout.left[static_cast<std::size_t>(n)];
        wet[1] += tap * layout.right[static_cast<std::size_t>(n)];
    }
    return wet;
}
// The wet sum of a fading layout, mixed with the dry input.
void renderTaps(const TapLine &line, LayoutFade &fade, Ramp &mix, const float *const *in, float *const *out,
                std::uint32_t f, std::size_t channels) noexcept {
    const float w = fade.step();
    auto wet = readTaps(line, fade.now);
    if (w < 1) {
        const auto before = readTaps(line, fade.old);
        for (std::size_t c = 0; c < 2; ++c) wet[c] = before[c] * (1 - w) + wet[c] * w;
    }
    const float amount = mix.next();
    if (channels < 2) wet[0] = (wet[0] + wet[1]) * .5f;
    for (std::size_t c = 0; c < channels; ++c) out[c][f] = in[c][f] * (1 - amount) + wet[c] * amount;
}

// delay.tentap (36): up to ten echoes on one line at n x spacing (even), or rearranged within
// the same last time (Accelerating: gaps shrink; Decelerating: gaps grow). The first is at
// the first-tap level, each next one `decay` dB lower. Pan: centre, alternating hard left /
// right (the first left), or left to right across the taps; a one-channel node has no pan.
class TenTapDelay final : public Effect {
  public:
    TenTapDelay(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate), line_(framesFor(tenTapMaximumMs, rate_)) {
        mix_.snap(.25f);
        fade_.snap(layout());
    }
    void setTempo(double beatsPerMinute) noexcept override {
        if (!(beatsPerMinute > 0) || beatsPerMinute == tempo_) return;
        tempo_ = beatsPerMinute;
        if (synced_) fade_.set(layout());
    }

  private:
    TapLayout layout() const noexcept {
        const double ms = synced_ ? std::min(500.0, delayDivisionBeats[static_cast<std::size_t>(division_)] * 60000.0 / tempo_)
                                  : spacingMs_;
        const double last = ms * rate_ / 1000.0 * count_;
        TapLayout l;
        l.count = count_;
        for (int n = 1; n <= count_; ++n) {
            const auto i = static_cast<std::size_t>(n - 1);
            const double x = static_cast<double>(n) / count_;
            l.at[i] = static_cast<float>(last * (distribution_ == 1 ? std::sqrt(x) : distribution_ == 2 ? x * x : x));
            const float level = dbToGain(firstDb_ - decayDb_ * static_cast<float>(n - 1));
            float pan = 0;
            if (panMode_ == 1) pan = n % 2 ? -1.f : 1.f;
            else if (panMode_ == 2 && count_ > 1) pan = -1.f + 2.f * static_cast<float>(n - 1) / static_cast<float>(count_ - 1);
            const auto g = channels_ < 2 ? std::array<float, 2>{1, 1} : balanceGains(pan);
            l.left[i] = level * g[0];
            l.right[i] = level * g[1];
        }
        return l;
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            float mono = 0;
            for (std::size_t c = 0; c < channels_; ++c) mono += in[c][f];
            heard_ = heard_ || mono != 0;
            line_.push(mono / static_cast<float>(channels_));
            renderTaps(line_, fade_, mix_, in, out, f, channels_);
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        const auto whole = [&](float top) { return inside(value, 0, top) && std::trunc(value) == value; };
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        if (id == "taps") { if (!inside(value, 1, 10) || std::trunc(value) != value) return false; count_ = static_cast<int>(value); }
        else if (id == "spacing") { if (!inside(value, 10, 500)) return false; spacingMs_ = value; }
        else if (id == "sync") { if (!whole(1)) return false; synced_ = value == 1; }
        else if (id == "division") { if (!whole(delayDivisionBeats.size() - 1)) return false; division_ = static_cast<int>(value); }
        else if (id == "distribution") { if (!whole(2)) return false; distribution_ = static_cast<int>(value); }
        else if (id == "first") { if (!inside(value, -60, 0)) return false; firstDb_ = value; }
        else if (id == "decay") { if (!inside(value, 0, 12)) return false; decayDb_ = value; }
        else if (id == "pan_mode") { if (!whole(2)) return false; panMode_ = static_cast<int>(value); }
        else return false;
        // Nothing heard yet (the line is silent): no fade is needed.
        if (heard_) fade_.set(layout()); else fade_.snap(layout());
        return true;
    }
    void clear() noexcept override { line_.clear(); fade_.snap(layout()); mix_.snap(mix_.target); heard_ = false; }
    double rate_, tempo_{120};
    TapLine line_;
    int count_{5}, distribution_{0}, panMode_{1}, division_{3};
    bool synced_{};
    float spacingMs_{120}, firstDb_{-3}, decayDb_{2};
    LayoutFade fade_;
    Ramp mix_;
    bool heard_{};
};

// delay.dense (18): 2-64 taps across the span: even, dense first (前密后疏: narrow gaps at the
// start, squared places) or dense last (sqrt places); the first at 0 dB and the last at its
// level, in dB along the taps, all scaled by 1 / sqrt(taps) so a sustained note keeps about
// its loudness however many there are. With width, the taps alternate left / right that far.
class DenseDelay final : public Effect {
  public:
    DenseDelay(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate), line_(framesFor(denseMaximumMs, rate_)) {
        mix_.snap(.25f);
        fade_.snap(layout());
    }

  private:
    TapLayout layout() const noexcept {
        TapLayout l;
        l.count = count_;
        const float scale = 1.f / std::sqrt(static_cast<float>(count_));
        for (int n = 1; n <= count_; ++n) {
            const auto i = static_cast<std::size_t>(n - 1);
            const double x = static_cast<double>(n) / count_;
            l.at[i] = static_cast<float>(spanMs_ * rate_ / 1000.0 * (spacing_ == 1 ? x * x : spacing_ == 2 ? std::sqrt(x) : x));
            const float level = dbToGain(lastDb_ * static_cast<float>(n - 1) / static_cast<float>(count_ - 1)) * scale;
            const auto g = channels_ < 2 ? std::array<float, 2>{1, 1} : balanceGains(n % 2 ? -width_ : width_);
            l.left[i] = level * g[0];
            l.right[i] = level * g[1];
        }
        return l;
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            float mono = 0;
            for (std::size_t c = 0; c < channels_; ++c) mono += in[c][f];
            heard_ = heard_ || mono != 0;
            line_.push(mono / static_cast<float>(channels_));
            renderTaps(line_, fade_, mix_, in, out, f, channels_);
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        if (id == "taps") { if (!inside(value, 2, 64) || std::trunc(value) != value) return false; count_ = static_cast<int>(value); }
        else if (id == "span") { if (!inside(value, 10, denseMaximumMs)) return false; spanMs_ = value; }
        else if (id == "spacing") { if (!inside(value, 0, 2) || std::trunc(value) != value) return false; spacing_ = static_cast<int>(value); }
        else if (id == "last") { if (!inside(value, -60, 0)) return false; lastDb_ = value; }
        else if (id == "width") { if (!inside(value, 0, 100)) return false; width_ = value / 100; }
        else return false;
        // Nothing heard yet (the line is silent): no fade is needed.
        if (heard_) fade_.set(layout()); else fade_.snap(layout());
        return true;
    }
    void clear() noexcept override { line_.clear(); fade_.snap(layout()); mix_.snap(mix_.target); heard_ = false; }
    double rate_;
    TapLine line_;
    int count_{16}, spacing_{0};
    float spanMs_{150}, lastDb_{-18}, width_{.5f};
    LayoutFade fade_;
    Ramp mix_;
    bool heard_{};
};

// modulation.ring (31): the input times a sine carrier; a single input frequency gives the
// sum and difference frequencies. out = (dry x (1 - mix) + ring x mix) x output level.
class RingModulator final : public Effect {
  public:
    RingModulator(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        hz_.snap(100); mix_.snap(.5f); level_.snap(1);
    }

  private:
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            phase_ += hz_.next() / rate_;
            phase_ -= std::floor(phase_);
            const float carrier = static_cast<float>(std::sin(2 * std::numbers::pi * phase_));
            const float mix = mix_.next(), level = level_.next();
            for (std::size_t c = 0; c < channels_; ++c)
                out[c][f] = (in[c][f] * (1 - mix) + in[c][f] * carrier * mix) * level;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "freq") { if (!inside(value, .1f, 2000)) return false; hz_.set(value, std::max(frames, 64u)); }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else if (id == "level") { if (!inside(value, -60, 12)) return false; level_.set(dbToGain(value), frames); }
        else return false;
        return true;
    }
    void clear() noexcept override { phase_ = 0; hz_.snap(hz_.target); mix_.snap(mix_.target); level_.snap(level_.target); }
    double rate_, phase_{};
    Ramp hz_, mix_, level_;
};

// modulation.rotary (32): a horn above the crossover and a drum below it (Linkwitz-Riley; the
// crossover glides on a log scale). The horn's speed heads for Slow, Fast or 0 (Brake) at a
// steady rate: going up it covers the slow-to-fast span in the acceleration time, going down
// in the deceleration time; the drum turns at the bass ratio of it. Two microphones look at
// the rotors from directions apart by width x half a turn (100 %: opposite sides; 0 %: the
// same place, a centred image); the horn moves its sound in time (Doppler, through a modulated
// delay) and level, the drum in level. A one-channel node hears the first microphone.
class Rotary final : public Effect {
  public:
    Rotary(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate), line_(framesFor(rotaryHornDelayMs * 3, rate_)) {
        crossover_.snap(std::log2(800.f));
        design();
        width_.snap(.75f);
    }

  private:
    float target() const noexcept { return speed_ == 0 ? slowHz_ : speed_ == 1 ? fastHz_ : 0.f; }
    void design() noexcept {
        const double hz = std::min<double>(std::exp2(crossover_.current), rate_ * 0.45);
        low_.design(rate_, hz, false);
        high_.design(rate_, hz, true);
    }
    static float approach(float x, float goal, float step) noexcept {
        return std::abs(goal - x) <= step ? goal : x + (goal > x ? step : -step);
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        if (!started_) { hornHz_ = target(); drumHz_ = hornHz_ * bassRatio_; started_ = true; }
        const double base = rotaryHornDelayMs * 0.001 * rate_, swing = rotaryHornSwingMs * 0.001 * rate_;
        const float span = std::max(fastHz_ - slowHz_, .1f);
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (f % 16 == 0 && crossover_.moving()) { crossover_.advance(16); design(); }
            const float goal = target();
            // Braking, and starting again from below Slow, cover the fast speed in the
            // deceleration / acceleration time; Slow <-> Fast covers the difference.
            const float step = (goal == 0 || hornHz_ < slowHz_ ? std::max(fastHz_, .1f) : span) /
                               static_cast<float>((goal > hornHz_ ? accelS_ : decelS_) * rate_);
            hornHz_ = approach(hornHz_, goal, step);
            drumHz_ = approach(drumHz_, goal * bassRatio_, step * bassRatio_);
            horn_ += hornHz_ / rate_; horn_ -= std::floor(horn_);
            drum_ += drumHz_ / rate_; drum_ -= std::floor(drum_);
            float mono = 0;
            for (std::size_t c = 0; c < channels_; ++c) mono += in[c][f];
            mono /= static_cast<float>(channels_);
            const float lowPart = low_.tick(mono, 0), highPart = high_.tick(mono, 0);
            const double apart = .5 * width_.next();
            std::array<float, 2> mic{};
            for (std::size_t m = 0; m < 2; ++m) {
                const double h = 2 * std::numbers::pi * (horn_ + apart * static_cast<double>(m));
                const double d = 2 * std::numbers::pi * (drum_ + apart * static_cast<double>(m));
                const float hornSound = line_.read(static_cast<float>(base + swing * std::sin(h))) *
                                        static_cast<float>(1 - rotaryHornDepth * (1 - std::cos(h)) * .5);
                const float drumSound = lowPart * static_cast<float>(1 - rotaryDrumDepth * (1 - std::cos(d)) * .5);
                mic[m] = hornSound + drumSound;
            }
            line_.push(highPart);
            if (channels_ < 2) out[0][f] = mic[0];
            else { out[0][f] = mic[0]; out[1][f] = mic[1]; }
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "speed") { if (!inside(value, 0, 2) || std::trunc(value) != value) return false; speed_ = static_cast<int>(value); }
        else if (id == "slow") { if (!inside(value, .1f, 2)) return false; slowHz_ = value; }
        else if (id == "fast") { if (!inside(value, 2, 10)) return false; fastHz_ = value; }
        else if (id == "bass_ratio") { if (!inside(value, 50, 120)) return false; bassRatio_ = value / 100; }
        else if (id == "accel") { if (!inside(value, .1f, 10)) return false; accelS_ = value; }
        else if (id == "decel") { if (!inside(value, .1f, 10)) return false; decelS_ = value; }
        else if (id == "crossover") {
            if (!inside(value, 300, 1500)) return false;
            crossover_.set(std::log2(value), static_cast<std::uint32_t>(multibandGlideMs * 0.001 * rate_));
        } else if (id == "width") { // Glides slowly: it moves a microphone (and its Doppler).
            if (!inside(value, 0, 100)) return false;
            width_.set(value / 100, std::max(frames, static_cast<std::uint32_t>(.1 * rate_)));
        } else return false;
        return true;
    }
    void clear() noexcept override {
        line_.clear();
        low_.clear(); high_.clear();
        crossover_.snap(crossover_.target);
        design();
        started_ = false; // The rotors start at their speeds, not gliding there.
        width_.snap(width_.target);
    }
    double rate_;
    TapLine line_;
    Lr4 low_, high_;
    Ramp crossover_; // log2 Hz.
    int speed_{0};
    float slowHz_{.8f}, fastHz_{6}, bassRatio_{.85f}, accelS_{1.5f}, decelS_{2.5f};
    float hornHz_{.8f}, drumHz_{.68f};
    bool started_{};
    double horn_{}, drum_{};
    Ramp width_;
};

// filter.resonator (29): four voices, each a state-variable band-pass (stable while its pitch
// moves; the pitch glides on a log scale) whose ringing falls 60 dB in the decay time (Q =
// decay x pi x f / ln 1000), tuned in Hz or by note (twelve-tone equal temperament, A1 55 Hz
// to A7 3520 Hz), at its level (the -80 dB bottom is silence). Each voice is scaled by
// Q^-0.75, between unity at its pitch (a long decay would barely ring when struck) and none
// (a long decay fed its own pitch would rise by Q): a note at the pitch rises Q^0.25 (about
// +10 dB at A3 with a 1 s decay), a strike rings 15 dB lower for ten times the decay but that
// much longer. A soft limit (tanh) keeps the wet sum within +-1.
// out = dry x (1 - mix) + voices x mix.
class Resonator final : public Effect {
  public:
    Resonator(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        for (std::size_t v = 0; v < resonatorVoices; ++v) {
            auto &voice = voices_[v];
            voice.hz = resonatorDefaultHz[v];
            voice.note = static_cast<float>(resonatorDefaultNote[v]);
            voice.level.snap(v == 0 ? dbToGain(-6) : 0.f);
            voice.pitch.snap(static_cast<float>(std::log2(pitchOf(voice))));
            design(voice);
        }
        mix_.snap(.25f);
    }

  private:
    struct Voice {
        float hz{220}, note{24};
        Ramp level, pitch; // pitch: log2 Hz.
        double a1{}, a2{}, a3{}, scale{}; // scale: on the voice's input, never on its ringing.
        std::array<double, maxChannels> ic1{}, ic2{};
    };
    double pitchOf(const Voice &v) const noexcept { return byNote_ ? 55.0 * std::exp2(v.note / 12.0) : v.hz; }
    void design(Voice &v) noexcept {
        const double hz = std::min(std::exp2(static_cast<double>(v.pitch.current)), rate_ * 0.45);
        const double g = std::tan(std::numbers::pi * hz / rate_);
        const double q = std::max(.5, std::exp2(static_cast<double>(decay_.current)) * std::numbers::pi * hz / std::log(1000.0));
        const double k = 1 / q;
        v.a1 = 1 / (1 + g * (g + k));
        v.a2 = g * v.a1;
        v.a3 = g * v.a2;
        v.scale = std::pow(q, -.75);
    }
    void retune(Voice &v) noexcept {
        v.pitch.set(static_cast<float>(std::log2(pitchOf(v))), static_cast<std::uint32_t>(resonatorGlideMs * 0.001 * rate_));
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (f % 16 == 0) {
                const bool decaying = decay_.moving();
                if (decaying) decay_.advance(16);
                for (auto &voice : voices_)
                    if (voice.pitch.moving() || decaying) { voice.pitch.advance(16); design(voice); }
            }
            const float mix = mix_.next();
            std::array<float, resonatorVoices> levels{};
            for (std::size_t v = 0; v < resonatorVoices; ++v) levels[v] = voices_[v].level.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                double wet = 0;
                for (std::size_t v = 0; v < resonatorVoices; ++v) {
                    auto &voice = voices_[v];
                    const double v3 = in[c][f] * voice.scale - voice.ic2[c];
                    const double v1 = voice.a1 * voice.ic1[c] + voice.a2 * v3;
                    const double v2 = voice.ic2[c] + voice.a2 * voice.ic1[c] + voice.a3 * v3;
                    voice.ic1[c] = 2 * v1 - voice.ic1[c];
                    voice.ic2[c] = 2 * v2 - voice.ic2[c];
                    if (std::abs(voice.ic1[c]) < 1e-30) voice.ic1[c] = 0;
                    if (std::abs(voice.ic2[c]) < 1e-30) voice.ic2[c] = 0;
                    wet += v1 * levels[v];
                }
                out[c][f] = in[c][f] * (1 - mix) + static_cast<float>(std::tanh(wet)) * mix;
            }
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "tuning") {
            if (value != 0 && value != 1) return false;
            byNote_ = value == 1;
            for (auto &voice : voices_) retune(voice);
            return true;
        }
        if (id == "decay") {
            if (!inside(value, .05f, 8)) return false;
            decay_.set(std::log2(value), static_cast<std::uint32_t>(resonatorGlideMs * 0.001 * rate_));
            return true;
        }
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        if (id.size() < 4 || id[0] != 'v' || id[1] < '1' || id[1] > '0' + static_cast<int>(resonatorVoices) || id[2] != '_')
            return false;
        auto &voice = voices_[static_cast<std::size_t>(id[1] - '1')];
        const auto name = id.substr(3);
        if (name == "freq") { if (!inside(value, 55, 3520)) return false; voice.hz = value; retune(voice); }
        else if (name == "note") { if (!inside(value, 0, 72) || std::trunc(value) != value) return false; voice.note = value; retune(voice); }
        else if (name == "level") { if (!inside(value, volumeMuteDb, 0)) return false; voice.level.set(muteOrGain(value), frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        for (auto &v : voices_) {
            v.ic1 = {}; v.ic2 = {};
            v.level.snap(v.level.target); v.pitch.snap(v.pitch.target);
        }
        decay_.snap(decay_.target);
        for (auto &v : voices_) design(v);
        mix_.snap(mix_.target);
    }
    double rate_;
    bool byNote_{true};
    Ramp decay_{0, 0}; // log2 s; 1 s.
    std::array<Voice, resonatorVoices> voices_;
    Ramp mix_;
};

// A pitch shifter for a recirculating signal: two read heads sweep a short window at
// (1 - ratio) of the write speed, half a window apart, each faded by a sin^2 window, so
// their sum is continuous. Used only when the shift is not zero.
struct PitchShifter {
    std::vector<float> data;
    std::size_t at{};
    double phase{};
    explicit PitchShifter(std::size_t window = 2) : data(std::max<std::size_t>(window, 4)) {}
    float tick(float x, double ratio) noexcept {
        data[at] = x;
        const auto size = static_cast<double>(data.size());
        phase += (1.0 - ratio) / size;
        phase -= std::floor(phase);
        float y = 0;
        for (const double offset : {0.0, 0.5}) {
            double p = phase + offset;
            p -= std::floor(p);
            const double back = 1 + p * (size - 3);
            const auto whole = static_cast<std::size_t>(back);
            const double frac = back - static_cast<double>(whole);
            const auto index = [&](std::size_t b) { return (at + data.size() - b) % data.size(); };
            const double s = data[index(whole)] + (data[index(whole + 1)] - data[index(whole)]) * frac;
            const double w = std::sin(std::numbers::pi * p);
            y += static_cast<float>(s * w * w);
        }
        if (++at == data.size()) at = 0;
        return y;
    }
    void clear() noexcept { std::fill(data.begin(), data.end(), 0.f); at = 0; phase = 0; }
};

// delay.matrix (27): four lines (time, and three at their ratios of it) whose outputs feed
// back through a lossless 4 x 4 mixing matrix (Householder: d - sum(d) / 2) times the
// feedback; when set, the pitch shift acts on that recirculated part only. Each line's input
// then passes two all-pass diffusers (gain 0.6) blended in by the diffusion (none at 0) and
// a one-pole high cut. Out: lines 1 + 3 left, 2 + 4
// right (both on a mono node), each pair x 0.5; dry x (1 - mix) + wet x mix.
class MatrixDelay final : public Effect {
  public:
    MatrixDelay(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        const auto lineFrames = framesFor(matrixMaximumMs * 1.5, rate_);
        for (std::size_t k = 0; k < 4; ++k) {
            auto &line = lines_[k];
            line.line = TapLine(lineFrames);
            line.shifter = PitchShifter(static_cast<std::size_t>(matrixPitchWindowMs * 0.001 * rate_));
            for (std::size_t a = 0; a < 2; ++a) {
                line.diffuser[a] = TapLine(framesFor(matrixDiffuserMs[k][a], rate_));
                line.diffuserFrames[a] = static_cast<float>(matrixDiffuserMs[k][a] * 0.001 * rate_);
            }
            line.frames.snap(static_cast<float>(300 * matrixDefaultRatio[k] * rate_ / 1000));
            ratio_[k] = matrixDefaultRatio[k];
        }
        feedback_.snap(.4f); diffusion_.snap(.35f); mix_.snap(.25f);
        setHighCut(8000);
    }

  private:
    struct Line {
        TapLine line;
        std::array<TapLine, 2> diffuser;
        std::array<float, 2> diffuserFrames{};
        PitchShifter shifter;
        float cut{};
        FadeTime frames;
    };
    void setHighCut(float hz) noexcept { cutCoefficient_ = onePole(std::min<double>(hz, rate_ * 0.45), rate_); }
    void retime() noexcept {
        for (std::size_t k = 0; k < 4; ++k)
            lines_[k].frames.set(static_cast<float>(timeMs_ * ratio_[k] * rate_ / 1000));
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        const double ratio = std::exp2(pitch_ / 12.0);
        for (std::uint32_t f = 0; f < frames; ++f) {
            float mono = 0;
            for (std::size_t c = 0; c < channels_; ++c) mono += in[c][f];
            mono /= static_cast<float>(channels_);
            const float feedback = feedback_.next(), diffusion = diffusion_.next(), mix = mix_.next();
            std::array<float, 4> d{};
            float sum = 0;
            for (std::size_t k = 0; k < 4; ++k) {
                auto &line = lines_[k];
                const float w = line.frames.step();
                d[k] = w < 1 ? line.line.read(line.frames.old) * (1 - w) + line.line.read(line.frames.now) * w
                             : line.line.read(line.frames.now);
                sum += d[k];
            }
            for (std::size_t k = 0; k < 4; ++k) {
                auto &line = lines_[k];
                // Only the recirculated signal is pitch-shifted: the first echo keeps the note.
                float back = feedback * (d[k] - sum * .5f);
                if (pitch_ != 0) back = line.shifter.tick(back, ratio);
                float x = mono + back;
                // Two all-passes (y = -g x + z, z' = x + g y), blended in by the diffusion: at 0
                // the input passes as it is (an all-pass alone would still delay it).
                float diffused = x;
                for (std::size_t a = 0; a < 2; ++a) {
                    const float z = line.diffuser[a].read(line.diffuserFrames[a]);
                    const float y = -matrixDiffuserGain * diffused + z;
                    line.diffuser[a].push(diffused + matrixDiffuserGain * y);
                    diffused = y;
                }
                x += (diffused - x) * diffusion;
                line.cut += (x - line.cut) * cutCoefficient_;
                if (std::abs(line.cut) < 1e-20f) line.cut = 0; // No subnormals in a dying tail.
                line.line.push(line.cut);
            }
            const float left = (d[0] + d[2]) * .5f, right = (d[1] + d[3]) * .5f;
            if (channels_ < 2) out[0][f] = in[0][f] * (1 - mix) + (left + right) * .5f * mix;
            else {
                out[0][f] = in[0][f] * (1 - mix) + left * mix;
                out[1][f] = in[1][f] * (1 - mix) + right * mix;
            }
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "time") { if (!inside(value, 10, matrixMaximumMs)) return false; timeMs_ = value; retime(); }
        else if (id == "ratio_2" || id == "ratio_3" || id == "ratio_4") {
            if (!inside(value, 25, 150)) return false;
            ratio_[static_cast<std::size_t>(id.back() - '1')] = value / 100;
            retime();
        } else if (id == "diffusion") { if (!inside(value, 0, 100)) return false; diffusion_.set(value / 100, frames); }
        else if (id == "feedback") { if (!inside(value, 0, 95)) return false; feedback_.set(value / 100, frames); }
        else if (id == "pitch") {
            if (!inside(value, -12, 12)) return false;
            if (pitch_ == 0 && value != 0) for (auto &line : lines_) line.shifter.clear(); // Nothing stale.
            pitch_ = value;
        }
        else if (id == "high_cut") { if (!inside(value, 1000, 20000)) return false; setHighCut(value); }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        for (auto &line : lines_) {
            line.line.clear();
            for (auto &a : line.diffuser) a.clear();
            line.shifter.clear();
            line.cut = 0;
            line.frames.snap(line.frames.target);
        }
        feedback_.snap(feedback_.target); diffusion_.snap(diffusion_.target); mix_.snap(mix_.target);
    }
    double rate_;
    std::array<Line, 4> lines_;
    std::array<double, 4> ratio_{};
    float timeMs_{300}, pitch_{0}, cutCoefficient_{};
    Ramp feedback_, diffusion_, mix_;
};


// ---------------------------------------------------------------- delay.digital
// out = in + mix * delayed; the line stores in + feedback * filtered delayed,
// where the repeats pass a one-pole low-pass at "high_cut" (off at its top,
// 20 kHz), so each repeat is darker than the last. Mix and feedback are in
// percent. A time change crossfades from the old tap to the new one instead
// of sliding pitch.
std::uint32_t delayLineFrames(const ProcessSpec &spec) {
    return static_cast<std::uint32_t>(std::ceil(delayMaximumMs * spec.sampleRate / 1000.0)) + 1;
}
class DigitalDelay final : public Effect {
  public:
    DigitalDelay(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate), length_(delayLineFrames(spec)),
          line_(static_cast<std::size_t>(node.channels) * length_) {
        feedback_.snap(.3f); mix_.snap(.2f);
        setHighCut(6000);
        tap_ = pending_ = framesFor(375);
    }

    void setTempo(double beatsPerMinute) noexcept override {
        if (!(beatsPerMinute > 0) || beatsPerMinute == tempo_) return;
        tempo_ = beatsPerMinute;
        if (synced_) retarget();
    }

  private:
    std::uint32_t framesFor(float ms) const noexcept {
        const auto frames = static_cast<std::uint32_t>(std::lround(ms * rate_ / 1000.0));
        return std::clamp<std::uint32_t>(frames, 1, length_ - 1);
    }
    void setHighCut(float hz) noexcept { cut_ = hz >= delayHighCutOffHz ? 1.f : onePole(hz, rate_); }
    float read(std::size_t channel, std::uint32_t delay) const noexcept {
        return line_[channel * length_ + (cursor_ + length_ - delay) % length_];
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        untouched_ = false;
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (!fade_ && pending_ != tap_) { next_ = pending_; fade_ = delayCrossfadeFrames; }
            const float blend = fade_ ? 1.f - static_cast<float>(fade_) / delayCrossfadeFrames : 0.f;
            const float feedback = feedback_.next(), mix = mix_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                float delayed = read(c, tap_);
                if (fade_) delayed += (read(c, next_) - delayed) * blend;
                const float x = in[c][f];
                // The repeats pass the low-pass on their way back into the line.
                repeat_[c] += (delayed - repeat_[c]) * cut_;
                line_[c * length_ + cursor_] = x + (cut_ == 1.f ? delayed : repeat_[c]) * feedback;
                out[c][f] = x + delayed * mix;
            }
            if (fade_ && --fade_ == 0) tap_ = next_;
            if (++cursor_ == length_) cursor_ = 0;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "time") {
            if (!inside(value, 1, static_cast<float>(delayMaximumMs))) return false;
            manualMs_ = value;
            retarget();
            return true;
        }
        if (id == "mode") {
            if (value != 0 && value != 1) return false;
            synced_ = value == 1;
            retarget();
            return true;
        }
        if (id == "division") {
            if (!inside(value, 0, static_cast<float>(delayDivisionBeats.size() - 1)) || value != std::floor(value))
                return false;
            division_ = static_cast<std::size_t>(value);
            retarget();
            return true;
        }
        if (id == "feedback") { if (!inside(value, 0, 98)) return false; feedback_.set(value / 100, frames); return true; }
        if (id == "high_cut") { if (!inside(value, 200, delayHighCutOffHz)) return false; setHighCut(value); return true; }
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        return false;
    }
    void clear() noexcept override {
        std::fill(line_.begin(), line_.end(), 0.f);
        cursor_ = 0; fade_ = 0; tap_ = pending_; untouched_ = true; repeat_ = {};
        feedback_.snap(feedback_.target); mix_.snap(mix_.target);
    }
    // The delay asked for: "time", or a note value at the host tempo. A change
    // while audio runs crossfades to the new tap like any time change.
    void retarget() noexcept {
        const double ms = synced_ ? delayDivisionBeats[division_] * 60000.0 / tempo_ : manualMs_;
        pending_ = framesFor(static_cast<float>(std::min(ms, delayMaximumMs)));
        if (untouched_) tap_ = pending_; // Before any audio there is nothing to crossfade.
    }
    double rate_;
    std::uint32_t length_;
    std::vector<float> line_;
    float manualMs_{375}, cut_{1};
    double tempo_{120};
    bool synced_{};
    std::size_t division_{2};
    std::array<float, maxChannels> repeat_{};
    std::uint32_t cursor_{}, tap_{}, next_{}, pending_{}, fade_{};
    bool untouched_{true}; // Until audio has passed, a time change applies at once.
    Ramp feedback_, mix_;
};


// ---------------------------------------------------------------- delay.m### (07 catalogue)
// delay.digital's controls on a voiced structure (DelayModel): per channel a fractional line read
// at the time (the second channel at rightRatio of it; a second tap at tap2Ratio), swung by an LFO
// (modRateHz / modDepthMs); the repeats pass a high-pass, the High cut low-pass, saturation and
// quantisation on their way back; ping-pong crosses them between the sides. The wet sound may be
// diffused (two all-passes), swept (a moving low-pass), pulsed (tremolo, or panned with a phase of
// 180 degrees) and ducked under the playing. out = in + mix * wet. A time change crossfades.
// 3C: the delay models with controls of their own besides delay.digital's (each starts at the
// model's own fixed voicing, so the sound at the defaults is the model's): the tape ones Wow /
// Flutter and Saturation, the modulated ones the modulation's rate and depth, the ducking one its
// threshold and amount.
enum class DelayExtras { none, tape, modulated, ducking };
DelayExtras delayExtras(const DelayModel &m) noexcept {
    if (m.typeId == "delay.m008" || m.typeId == "delay.m011") return DelayExtras::tape;
    if (m.typeId == "delay.m006" || m.typeId == "delay.m027" || m.typeId == "delay.m025" || m.typeId == "delay.m021")
        return DelayExtras::modulated;
    if (m.typeId == "delay.m019") return DelayExtras::ducking;
    return DelayExtras::none;
}
// Flutter on the tape delays: a faster, smaller swing beside the wow, both scaled by Wow / Flutter
// (50 % is the model's own wow).
constexpr double tapeFlutterHz = 7.3, tapeFlutterMs = .06;
std::uint32_t voicedDelayFrames(const ProcessSpec &spec, const DelayModel &m) {
    // (Room for the swing at its deepest: the modulated models' Mod depth reaches 5 ms, the tape
    // ones' Wow / Flutter doubles their wow and adds the flutter.)
    double swing = m.modDepthMs;
    if (delayExtras(m) == DelayExtras::modulated) swing = std::max(swing, 5.0);
    if (delayExtras(m) == DelayExtras::tape) swing = 2 * (m.modDepthMs + tapeFlutterMs);
    const double longest = delayMaximumMs * std::max({1.0, double{m.rightRatio}, double{m.tap2Ratio}}) + 2 * swing + 5;
    return static_cast<std::uint32_t>(std::ceil(longest * spec.sampleRate / 1000.0)) + 4;
}
constexpr std::array<double, 2> voicedDelayDiffuserMs{13.7, 7.3};
class VoicedDelay final : public Effect {
  public:
    VoicedDelay(const NodeSpec &node, const ProcessSpec &spec, const DelayModel &model)
        : Effect(node, spec), model_(model), rate_(spec.sampleRate) {
        for (std::size_t c = 0; c < channels_; ++c) {
            lines_[c] = TapLine(voicedDelayFrames(spec, model));
            for (std::size_t k = 0; k < diffusers_[c].size(); ++k)
                diffusers_[c][k] = TapLine(static_cast<std::size_t>(std::ceil(voicedDelayDiffuserMs[k] * rate_ / 1000.0)) + 4);
        }
        feedback_.snap(model.feedback / 100); mix_.snap(model.mix / 100);
        manualMs_ = model.time;
        setHighCut(model.highCut);
        lowCut_ = model.lowCutHz > 0 ? static_cast<float>(1.0 / (1.0 + 2 * std::numbers::pi * model.lowCutHz / rate_)) : 0.f;
        steps_ = model.bits > 0 ? std::exp2(model.bits - 1) : 0.f;
        duckRelease_ = static_cast<float>(std::exp(-1.0 / (.25 * rate_)));
        modRate_.snap(model.modRateHz); modDepth_.snap(model.modDepthMs); wow_.snap(1);
        drive_.snap(model.drive); duck_.snap(model.duck); duckScale_.snap(10);
        retarget();
        time_.snap(target_);
    }
    void setTempo(double beatsPerMinute) noexcept override {
        if (!(beatsPerMinute > 0) || beatsPerMinute == tempo_) return;
        tempo_ = beatsPerMinute;
        if (synced_) retarget();
    }

  private:
    void setHighCut(float hz) noexcept { cut_ = hz >= delayHighCutOffHz ? 1.f : onePole(hz, rate_); }
    void retarget() noexcept {
        const double ms = synced_ ? delayDivisionBeats[division_] * 60000.0 / tempo_ : manualMs_;
        target_ = static_cast<float>(std::clamp(std::min(ms, delayMaximumMs) * rate_ / 1000.0, 1.0, delayMaximumMs * rate_ / 1000.0));
        time_.set(target_);
    }
    float tapAt(std::size_t c, float frames, float swing) const noexcept {
        const float own = frames * (c == 1 ? model_.rightRatio : 1.f) + swing;
        float y = lines_[c].read(own);
        if (model_.tap2Gain > 0) y += model_.tap2Gain * lines_[c].read(own * model_.tap2Ratio + swing);
        return y;
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        heard_ = true;
        const bool tape = delayExtras(model_) == DelayExtras::tape;
        const float flutterStep = static_cast<float>(2 * std::numbers::pi * tapeFlutterHz / rate_);
        const float tremStep = static_cast<float>(2 * std::numbers::pi * model_.tremRateHz / rate_);
        const float sweepStep = static_cast<float>(2 * std::numbers::pi * model_.sweepRateHz / rate_);
        const float tremPhase = static_cast<float>(model_.tremPhase * std::numbers::pi / 180.0);
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float weight = time_.step();
            const float feedback = feedback_.next(), mix = mix_.next(), wow = wow_.next(), duckAmount = duck_.next();
            const float duckScale = duckScale_.next(), drive = drive_.next();
            // (The same expressions as with the fixed voicing, so the defaults sound the same.)
            const float swingFrames = static_cast<float>(modDepth_.next() * rate_ / 1000.0) * wow;
            const float modStep = static_cast<float>(2 * std::numbers::pi * modRate_.next() / rate_);
            float swing = swingFrames > 0 ? swingFrames * (1.f + std::sin(modPhase_)) : 0.f;
            modPhase_ += modStep; if (modPhase_ > 2 * std::numbers::pi_v<float>) modPhase_ -= 2 * std::numbers::pi_v<float>;
            if (tape) {
                swing += static_cast<float>(tapeFlutterMs * rate_ / 1000.0) * wow * (1.f + std::sin(flutterPhase_));
                flutterPhase_ += flutterStep; if (flutterPhase_ > 2 * std::numbers::pi_v<float>) flutterPhase_ -= 2 * std::numbers::pi_v<float>;
            }
            tremPhase_ += tremStep; if (tremPhase_ > 2 * std::numbers::pi_v<float>) tremPhase_ -= 2 * std::numbers::pi_v<float>;
            sweepPhase_ += sweepStep; if (sweepPhase_ > 2 * std::numbers::pi_v<float>) sweepPhase_ -= 2 * std::numbers::pi_v<float>;
            float level = 0;
            for (std::size_t c = 0; c < channels_; ++c) level = std::max(level, std::abs(in[c][f]));
            envelope_ = std::max(level, envelope_ * duckRelease_);
            const float duck = duckAmount > 0 ? 1.f - duckAmount * std::min(1.f, envelope_ * duckScale) : 1.f;
            std::array<float, maxChannels> delayed{}, repeat{};
            for (std::size_t c = 0; c < channels_; ++c) {
                float d = tapAt(c, time_.now, swing);
                if (weight < 1.f) { const float old = tapAt(c, time_.old, swing); d = old + (d - old) * weight; }
                delayed[c] = d;
                float r = d;
                if (lowCut_ != 0) { const float h = lowCut_ * (hpY_[c] + r - hpX_[c]); hpX_[c] = r; hpY_[c] = h; r = h; }
                lpY_[c] += (r - lpY_[c]) * cut_;
                r = cut_ == 1.f ? r : lpY_[c];
                if (drive > 0) r = std::tanh(drive * r) / drive;
                if (steps_ > 0) r = std::round(r * steps_) / steps_;
                repeat[c] = r;
            }
            for (std::size_t c = 0; c < channels_; ++c) {
                float into = in[c][f];
                float back = repeat[c];
                if (model_.pingPong && channels_ == 2) {
                    into = c == 0 ? .5f * (in[0][f] + in[1][f]) : 0.f;
                    back = repeat[1 - c];
                }
                lines_[c].push(into + back * feedback);
            }
            for (std::size_t c = 0; c < channels_; ++c) {
                float wet = delayed[c];
                if (model_.diffusion > 0)
                    for (auto &a : diffusers_[c]) {
                        const float delayedA = a.read(static_cast<float>(a.data.size() - 3));
                        const float v = wet - model_.diffusion * delayedA;
                        a.push(v);
                        wet = delayedA + model_.diffusion * v;
                    }
                if (model_.sweepRateHz > 0) {
                    const float hz = 400.f * std::exp2(3.5f * (1.f + std::sin(sweepPhase_)));
                    sweepY_[c] += (wet - sweepY_[c]) * std::min(.9f, static_cast<float>(2 * std::numbers::pi * hz / rate_));
                    wet = sweepY_[c];
                }
                if (model_.tremDepth > 0) wet *= 1.f - model_.tremDepth * .5f * (1.f - std::cos(tremPhase_ + (c == 1 ? tremPhase : 0.f)));
                out[c][f] = in[c][f] + wet * mix * duck;
            }
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "time") { if (!inside(value, 1, static_cast<float>(delayMaximumMs))) return false; manualMs_ = value; retarget(); return true; }
        if (id == "mode") { if (value != 0 && value != 1) return false; synced_ = value == 1; retarget(); return true; }
        if (id == "division") {
            if (!inside(value, 0, static_cast<float>(delayDivisionBeats.size() - 1)) || value != std::floor(value)) return false;
            division_ = static_cast<std::size_t>(value); retarget(); return true;
        }
        if (id == "feedback") { if (!inside(value, 0, 98)) return false; feedback_.set(value / 100, frames); return true; }
        if (id == "high_cut") { if (!inside(value, 200, delayHighCutOffHz)) return false; setHighCut(value); return true; }
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        const auto extras = delayExtras(model_);
        // The added controls glide at least 20 ms once audio has arrived (at once before: a preset loads
        // straight to its values).
        const auto glide = heard_ ? std::max(frames, static_cast<std::uint32_t>(.02 * rate_)) : frames;
        if (extras == DelayExtras::tape && id == "wow_flutter") { if (!inside(value, 0, 100)) return false; wow_.set(value / 50, glide); return true; }
        if (extras == DelayExtras::tape && id == "saturation") { if (!inside(value, 0, 10)) return false; drive_.set(value, glide); return true; }
        if (extras == DelayExtras::modulated && id == "mod_rate") { if (!inside(value, .05f, 10)) return false; modRate_.set(value, glide); return true; }
        if (extras == DelayExtras::modulated && id == "mod_depth") { if (!inside(value, 0, 5)) return false; modDepth_.set(value, glide); return true; }
        if (extras == DelayExtras::ducking && id == "threshold") {
            if (!inside(value, -60, 0)) return false;
            duckScale_.set(std::pow(10.f, -value / 20.f), glide); // Full ducking from the threshold up.
            return true;
        }
        if (extras == DelayExtras::ducking && id == "ducking") { if (!inside(value, 0, 100)) return false; duck_.set(value / 100, glide); return true; }
        return false;
    }
    void clear() noexcept override {
        for (std::size_t c = 0; c < channels_; ++c) {
            lines_[c].clear();
            for (auto &a : diffusers_[c]) a.clear();
        }
        hpX_ = {}; hpY_ = {}; lpY_ = {}; sweepY_ = {};
        modPhase_ = tremPhase_ = sweepPhase_ = flutterPhase_ = 0; envelope_ = 0;
        time_.snap(target_);
        feedback_.snap(feedback_.target); mix_.snap(mix_.target);
        for (auto *r : {&modRate_, &modDepth_, &wow_, &duck_, &duckScale_, &drive_}) r->snap(r->target);
        heard_ = false;
    }
    const DelayModel &model_;
    double rate_;
    std::array<TapLine, maxChannels> lines_;
    std::array<std::array<TapLine, 2>, maxChannels> diffusers_;
    FadeTime time_;
    float target_{1}, manualMs_{375}, cut_{1}, lowCut_{}, steps_{}, duckRelease_{}, envelope_{};
    float modPhase_{}, tremPhase_{}, sweepPhase_{}, flutterPhase_{};
    bool heard_{};
    double tempo_{120};
    bool synced_{};
    std::size_t division_{2};
    std::array<float, maxChannels> hpX_{}, hpY_{}, lpY_{}, sweepY_{};
    Ramp feedback_, mix_, modRate_, modDepth_, wow_, duck_, duckScale_, drive_;
};


// ------------------------------------------- modulation.chorus.m / flanger.m / phaser.m (07)
// An LFO shape for the catalogue modulation models, in [-1, 1] at phase p (radians): sine,
// triangle, eight steps a cycle, or a wandering mix of two sines (smoothed random).
float modulationShape(int waveform, double p) noexcept {
    const double cycle = p / (2 * std::numbers::pi);
    const double frac = cycle - std::floor(cycle);
    switch (waveform) {
    case 1: return static_cast<float>(frac < .5 ? 4 * frac - 1 : 3 - 4 * frac);
    case 2: return static_cast<float>(std::sin(2 * std::numbers::pi * (std::floor(frac * 8) + .5) / 8));
    case 3: return static_cast<float>(.6 * std::sin(p) + .4 * std::sin(1.625 * p + 1.3)); // 13/8: whole over the 8-cycle wrap.
    default: return static_cast<float>(std::sin(p));
    }
}
// Chorus, flanger and vibrato models (ModulationModel): fractional lines read at a swinging delay.
// Chorus and vibrato: voices spread over the LFO cycle swing depth ms around delayMs. Flanger: the
// sweep scales the manual delay between manual / (1 + depth) and manual * (1 + depth), with
// feedback; thru-zero delays the dry signal by the manual delay so the sweep passes through it.
// The wet sound may keep its lows dry, pass a tone low-pass and saturate.
// out = (1 - mix) * dry + mix * wet.
std::uint32_t voicedModulationFrames(const ProcessSpec &spec, const ModulationModel &m) {
    const double longest = std::max(double{m.delayMs} + chorusDepthMs, flangerMaximumMs * 2) + 2;
    return static_cast<std::uint32_t>(std::ceil(longest * spec.sampleRate / 1000.0)) + 8;
}
class VoicedChorus final : public Effect {
  public:
    VoicedChorus(const NodeSpec &node, const ProcessSpec &spec, const ModulationModel &model)
        : Effect(node, spec), model_(model), rate_(spec.sampleRate) {
        for (std::size_t c = 0; c < channels_; ++c) {
            lines_[c] = TapLine(voicedModulationFrames(spec, model));
            if (model.thruZero) dryLines_[c] = TapLine(voicedModulationFrames(spec, model));
        }
        voices_ = static_cast<std::uint32_t>(model.voices);
        increment_ = 2 * std::numbers::pi * model.rate / rate_;
        spread_ = model.phase * std::numbers::pi / 180;
        mix_.snap(model.mix / 100);
        feedback_.snap(model.feedback / 100);
        if (model.kind == 1) { depth_.snap(model.depth / 100); manual_.snap(model.delayMs); }
        else { depth_.snap(model.depth / 100 * chorusDepthMs); manual_.snap(model.delayMs); }
        tone_ = model.toneHz > 0 ? onePole(std::min<double>(model.toneHz, rate_ * .45), rate_) : 0.f;
        keep_ = model.lowKeepHz > 0 ? onePole(model.lowKeepHz, rate_) : 0.f;
    }

  private:
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        const bool flanger = model_.kind == 1;
        for (std::uint32_t f = 0; f < frames; ++f) {
            const double depth = depth_.next(), manual = manual_.next();
            const float mix = mix_.next(), feedback = feedback_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                const double at = phase_ + static_cast<double>(c) * spread_;
                float wet = 0, dry = in[c][f];
                if (flanger) {
                    const double ms = depth == 0 ? manual : manual * std::pow(1 + depth, modulationShape(model_.waveform, at));
                    wet = lines_[c].read(static_cast<float>(std::max(1.0, ms * rate_ / 1000.0)));
                    if (model_.thruZero) { // The dry signal alone, delayed by the manual delay (no feedback in it).
                        dryLines_[c].push(in[c][f]);
                        dry = dryLines_[c].read(static_cast<float>(std::max(1.0, manual * rate_ / 1000.0)));
                    }
                    lines_[c].push(in[c][f] + feedback * wet);
                } else {
                    lines_[c].push(in[c][f]);
                    for (std::uint32_t v = 0; v < voices_; ++v) {
                        const double swing = depth * modulationShape(model_.waveform, at + 2 * std::numbers::pi * v / voices_);
                        wet += lines_[c].read(static_cast<float>((manual + swing) * rate_ / 1000.0));
                    }
                    if (voices_ > 1) wet /= std::sqrt(static_cast<float>(voices_));
                }
                if (keep_ != 0) { // The lows stay dry: the wet sound's highs and the dry lows.
                    wetLow_[c] += keep_ * (wet - wetLow_[c]);
                    dryLow_[c] += keep_ * (dry - dryLow_[c]);
                    wet = wet - wetLow_[c] + dryLow_[c];
                }
                if (tone_ != 0) { toneY_[c] += tone_ * (wet - toneY_[c]); wet = toneY_[c]; }
                if (model_.drive > 0) wet = std::tanh(model_.drive * wet) / model_.drive;
                out[c][f] = dry * (1.f - mix) + wet * mix;
            }
            phase_ += increment_;
            if (phase_ >= 2 * std::numbers::pi * 8) phase_ -= 2 * std::numbers::pi * 8; // Eight cycles: the wandering shape's period is long.
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        const bool flanger = model_.kind == 1;
        if (id == "rate") { if (!inside(value, flanger ? .02f : .05f, 10)) return false; increment_ = 2 * std::numbers::pi * value / rate_; }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else if (flanger && id == "delay") { if (!inside(value, .2f, static_cast<float>(flangerMaximumMs))) return false; manual_.set(value, frames); }
        else if (flanger && id == "depth") { if (!inside(value, 0, 100)) return false; depth_.set(value / 100, frames); }
        else if (flanger && id == "feedback") { if (!inside(value, -95, 95)) return false; feedback_.set(value / 100, frames); }
        else if (!flanger && id == "voices") { if (!inside(value, 1, 8) || value != std::floor(value)) return false; voices_ = static_cast<std::uint32_t>(value); }
        else if (!flanger && id == "depth") { if (!inside(value, 0, 100)) return false; depth_.set(value / 100 * chorusDepthMs, frames); }
        else if (!flanger && id == "phase") { if (!inside(value, 0, 180)) return false; spread_ = value * std::numbers::pi / 180; }
        else return false;
        return true;
    }
    void clear() noexcept override {
        for (std::size_t c = 0; c < channels_; ++c) { lines_[c].clear(); dryLines_[c].clear(); }
        phase_ = 0; wetLow_ = {}; dryLow_ = {}; toneY_ = {};
        depth_.snap(depth_.target); manual_.snap(manual_.target); mix_.snap(mix_.target); feedback_.snap(feedback_.target);
    }
    const ModulationModel &model_;
    double rate_, increment_{}, phase_{}, spread_{};
    std::uint32_t voices_{1};
    std::array<TapLine, maxChannels> lines_, dryLines_; // dryLines_: thru-zero only.
    float tone_{}, keep_{};
    std::array<float, maxChannels> wetLow_{}, dryLow_{}, toneY_{};
    Ramp depth_, manual_, mix_, feedback_;
};
// Phaser models (PhaserModel): modulation.phaser's all-pass stages, each side with its own LFO
// (spread), the shape fixed by the model; staggered stages put their corners at 1, 1.7, 2.9 and
// 4.9 times the swept corner (a vibe); the wet sound may pass a tone low-pass.
constexpr std::array<double, 4> phaserStagger{1.0, 1.7, 2.9, 4.9};
// 3C: which phaser models show a panel of their own (by type ID; effect_topologies.hpp lists them).
enum class PhaserPanel { full, oneKnob, vibe };
PhaserPanel phaserPanel(const PhaserModel &m) noexcept {
    if (m.typeId == "modulation.phaser.m003" || m.typeId == "modulation.phaser.m004") return PhaserPanel::oneKnob;
    if (m.typeId == "modulation.phaser.m006" || m.typeId == "modulation.phaser.m017") return PhaserPanel::vibe;
    return PhaserPanel::full;
}
class VoicedPhaser final : public Effect {
  public:
    VoicedPhaser(const NodeSpec &node, const ProcessSpec &spec, const PhaserModel &model)
        : Effect(node, spec), model_(model), rate_(spec.sampleRate) {
        stages_ = phaserStageCounts[static_cast<std::size_t>(model.stages)];
        increment_ = 2 * std::numbers::pi * model.rate / rate_;
        centre_ = model.centre;
        depth_.snap(model.depth / 100); feedback_.snap(model.feedback / 100); mix_.snap(model.mix / 100);
        volume_.snap(1);
        tone_ = model.toneHz > 0 ? onePole(std::min<double>(model.toneHz, rate_ * .45), rate_) : 0.f;
        design();
    }

  private:
    // The LFO, 0-1 position in its cycle -> [-1, 1].
    float shape(double p) const noexcept {
        const double cycle = p / (2 * std::numbers::pi), frac = cycle - std::floor(cycle);
        switch (model_.waveform) {
        case 1: return static_cast<float>(frac < .5 ? 4 * frac - 1 : 3 - 4 * frac);
        case 2: return static_cast<float>(frac < .2 ? frac / .2 * 2 - 1 : 2 * std::exp(-(frac - .2) * 5) - 1); // Photocell.
        case 3: return static_cast<float>(2 * frac - 1); // Rising ramp.
        default: return static_cast<float>(std::sin(p));
        }
    }
    void design() noexcept {
        for (std::size_t c = 0; c < channels_; ++c) {
            const double lfo = shape(phase_ + static_cast<double>(c) * model_.spread * std::numbers::pi / 180);
            const double corner = centre_ * std::pow(2.0, 1.5 * depth_.current * lfo);
            for (std::size_t k = 0; k < stages_; ++k) {
                const double hz = std::min(corner * (model_.staggered ? phaserStagger[k % 4] : 1.0), rate_ * .45);
                const double t = std::tan(std::numbers::pi * hz / rate_);
                coefficient_[k][c] = static_cast<float>((t - 1) / (t + 1));
            }
        }
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        heard_ = true;
        const bool vibe = phaserPanel(model_) == PhaserPanel::vibe;
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (countdown_ == 0) { design(); countdown_ = phaserUpdateFrames; }
            --countdown_;
            const float feedback = feedback_.next(), mix = mix_.next(), volume = volume_.next();
            depth_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                float stage = in[c][f] + feedback * last_[c];
                for (std::size_t k = 0; k < stages_; ++k) {
                    const float a = coefficient_[k][c];
                    const float y = a * stage + x1_[k][c] - a * y1_[k][c];
                    x1_[k][c] = stage; y1_[k][c] = y;
                    stage = y;
                }
                last_[c] = stage;
                if (tone_ != 0) { toneY_[c] += tone_ * (stage - toneY_[c]); stage = toneY_[c]; }
                out[c][f] = in[c][f] * (1.f - mix) + stage * mix;
                if (vibe) out[c][f] *= volume;
            }
            phase_ += increment_;
            if (phase_ >= 2 * std::numbers::pi) phase_ -= 2 * std::numbers::pi;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        const auto panel = phaserPanel(model_);
        if (panel != PhaserPanel::full) { // Its own panel: only those controls.
            if (id == "speed") { if (!inside(value, .05f, 10)) return false; increment_ = 2 * std::numbers::pi * value / rate_; return true; }
            const auto fade = heard_ ? std::max(frames, static_cast<std::uint32_t>(.02 * rate_)) : frames; // Never steps once heard.
            if (panel == PhaserPanel::oneKnob && id == "ex_mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
            if (panel == PhaserPanel::vibe && id == "intensity") { if (!inside(value, 0, 100)) return false; depth_.set(value / 100, frames); return true; }
            if (panel == PhaserPanel::vibe && id == "mode") { // Chorus: with the dry sound; vibrato: the wet one alone.
                if (value != 0 && value != 1) return false;
                mix_.set(value == 1 ? 1.f : model_.mix / 100, fade);
                return true;
            }
            if (panel == PhaserPanel::vibe && id == "volume") { if (!inside(value, -24, 12)) return false; volume_.set(dbToGain(value), frames); return true; }
            return false;
        }
        if (id == "stages") {
            if (!inside(value, 0, 4) || value != std::floor(value)) return false;
            stages_ = phaserStageCounts[static_cast<std::size_t>(value)];
        }
        else if (id == "rate") { if (!inside(value, .05f, 10)) return false; increment_ = 2 * std::numbers::pi * value / rate_; }
        else if (id == "depth") { if (!inside(value, 0, 100)) return false; depth_.set(value / 100, frames); }
        else if (id == "centre") { if (!inside(value, 100, 4000)) return false; centre_ = value; }
        else if (id == "feedback") { if (!inside(value, -90, 90)) return false; feedback_.set(value / 100, frames); }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        phase_ = 0; countdown_ = 0; heard_ = false;
        depth_.snap(depth_.target); feedback_.snap(feedback_.target); mix_.snap(mix_.target); volume_.snap(volume_.target);
        x1_ = {}; y1_ = {}; last_ = {}; toneY_ = {};
        design();
    }
    const PhaserModel &model_;
    double rate_, increment_{}, phase_{}, centre_{800};
    Ramp depth_, feedback_, mix_, volume_;
    bool heard_{};
    float tone_{};
    std::uint32_t countdown_{}, stages_{4};
    std::array<std::array<float, maxChannels>, 12> x1_{}, y1_{}, coefficient_{};
    std::array<float, maxChannels> last_{}, toneY_{};
};

// ---------------------------------------------------------------- dynamics.gate
// Channel-linked peak detector with a 10 ms envelope decay, hold, then
// one-pole attack/release smoothing of the gain. Below the threshold (after
// the hold) the Gate mode closes fully; the Expander mode lowers the level by
// "ratio": a signal x dB under the threshold comes out x * ratio dB under it.
class NoiseGate final : public Effect {
  public:
    NoiseGate(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        decay_ = static_cast<float>(std::exp(-1.0 / (0.010 * rate_)));
        configure();
    }

  private:
    float coefficient(float ms) const noexcept {
        return 1.f - static_cast<float>(std::exp(-1.0 / (std::max(ms, .01f) * 0.001 * rate_)));
    }
    void configure() noexcept {
        threshold_ = std::pow(10.f, thresholdDb_ / 20.f);
        attack_ = coefficient(attackMs_);
        release_ = coefficient(releaseMs_);
        holdFrames_ = static_cast<std::uint32_t>(std::lround(holdMs_ * 0.001 * rate_));
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            float peak = 0;
            for (std::size_t c = 0; c < channels_; ++c) peak = std::max(peak, std::abs(in[c][f]));
            envelope_ = std::max(peak, envelope_ * decay_);
            if (envelope_ >= threshold_) { open_ = true; hold_ = holdFrames_; }
            else if (hold_) --hold_;
            else open_ = false;
            const float target = open_ ? 1.f
                : expander_ ? std::pow(std::min(envelope_ / threshold_, 1.f), ratio_ - 1.f)
                            : 0.f;
            gain_ += (target - gain_) * (target > gain_ ? attack_ : release_);
            for (std::size_t c = 0; c < channels_; ++c) out[c][f] = in[c][f] * gain_;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t) noexcept override {
        if (id == "mode") { if (value != 0 && value != 1) return false; expander_ = value == 1; }
        else if (id == "threshold") { if (!inside(value, -90, 0)) return false; thresholdDb_ = value; }
        else if (id == "ratio") { if (!inside(value, 1, 20)) return false; ratio_ = value; }
        else if (id == "attack") { if (!inside(value, .1f, 100)) return false; attackMs_ = value; }
        else if (id == "hold") { if (!inside(value, 0, 1000)) return false; holdMs_ = value; }
        else if (id == "release") { if (!inside(value, 1, 3000)) return false; releaseMs_ = value; }
        else return false;
        configure();
        return true;
    }
    void clear() noexcept override { envelope_ = 0; gain_ = 0; hold_ = 0; open_ = false; }
    double rate_;
    bool expander_{true};
    float thresholdDb_{-55}, ratio_{4}, attackMs_{2}, holdMs_{40}, releaseMs_{150};
    float threshold_{}, attack_{}, release_{}, decay_{}, envelope_{}, gain_{};
    std::uint32_t holdFrames_{}, hold_{};
    bool open_{};
};

// Drive Input: 0 Instrument (unchanged), 1 Line (driveLineDb down in, up out).
bool setInput(float value, float &in, float &out) noexcept {
    if (value != 0 && value != 1) return false;
    out = value == 1 ? dbToGain(driveLineDb) : 1.f;
    in = 1.f / out;
    return true;
}
float onePole(double hz, double rate) noexcept {
    return 1.f - static_cast<float>(std::exp(-2 * std::numbers::pi * hz / rate));
}

// All drive models: "low_cut", a one-pole high-pass ahead of the clipper, off
// at its 20 Hz bottom.
struct DriveLowCut {
    float a{}; // 0 = off
    std::array<float, maxChannels> x{}, y{};
    bool set(float hz, double rate) noexcept {
        if (!(hz >= driveLowCutOffHz && hz <= 1000)) return false;
        a = hz <= driveLowCutOffHz ? 0.f : static_cast<float>(1.0 / (1.0 + 2 * std::numbers::pi * hz / rate));
        return true;
    }
    float tick(float v, std::size_t c) noexcept {
        if (a == 0) return v;
        const float high = a * (y[c] + v - x[c]);
        x[c] = v; y[c] = high;
        return high;
    }
    void clear() noexcept { x = {}; y = {}; }
};
double overdriveToneHz(float percent) noexcept { return 500.0 * std::pow(24.0, percent / 100.0); }
double fuzzToneHz(float percent) noexcept { return 1000.0 * std::pow(10.0, percent / 100.0); }

// -------------------------------------------------------------- drive.overdrive
// Low cut -> bass cut -> drive -> tanh at 4x the sample rate -> tone low-pass
// -> level. Drive 0-10 adds 0-36 dB ahead of the clipper; tone 0-100 % sweeps
// the low-pass from 500 Hz to 12 kHz on a log scale.
// The symmetric clipper adds odd harmonics only. Up- and down-sampling use
// 8th-order Butterworth low-passes (minimum phase, so no reported latency).
class Overdrive final : public Effect {
  public:
    Overdrive(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        drive_.snap(dbToGain(3 * overdriveDbPerStep + overdriveInputDb)); level_.snap(1);
        tone_ = onePole(overdriveToneHz(50), rate_);
        bassCut_ = static_cast<float>(1.0 / (1.0 + 2 * std::numbers::pi * driveBassCutHz / rate_));
        constexpr std::array<double, 4> q{0.50979558, 0.60134489, 0.89997622, 2.56291545};
        const double cutoff = std::min(20000.0, rate_ * 0.45);
        for (std::size_t k = 0; k < q.size(); ++k) {
            up_[k].lowpass(rate_ * driveOversampling, cutoff, q[k]);
            down_[k] = up_[k];
        }
    }

  private:
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float drive = drive_.next();
            const float level = level_.next() * driveReferencePeak / std::tanh(drive * driveReferencePeak);
            for (std::size_t c = 0; c < channels_; ++c) {
                const float x = lowCut_.tick(in[c][f] * lineIn_, c);
                const float cut = bassCut_ * (cutY_[c] + x - cutX_[c]);
                cutX_[c] = x; cutY_[c] = cut;
                float sample = 0;
                for (std::uint32_t phase = 0; phase < driveOversampling; ++phase) {
                    // Zero stuffing; the gain restores the passband level.
                    sample = phase == 0 ? cut * static_cast<float>(driveOversampling) : 0.f;
                    for (auto &stage : up_) sample = stage.tick(sample, c);
                    sample = std::tanh(sample * drive);
                    for (auto &stage : down_) sample = stage.tick(sample, c);
                }
                toneY_[c] += tone_ * (sample - toneY_[c]);
                out[c][f] = toneY_[c] * level * lineOut_;
            }
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "input") return setInput(value, lineIn_, lineOut_);
        if (id == "drive") { if (!inside(value, 0, 10)) return false; drive_.set(dbToGain(value * overdriveDbPerStep + overdriveInputDb), frames); }
        else if (id == "low_cut") return lowCut_.set(value, rate_);
        else if (id == "tone") { if (!inside(value, 0, 100)) return false; tone_ = onePole(std::min(overdriveToneHz(value), rate_ * 0.45), rate_); }
        else if (id == "level") { if (!inside(value, driveLevelMinimumDb, driveLevelMaximumDb)) return false; level_.set(dbToGain(value), frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        drive_.snap(drive_.target); level_.snap(level_.target);
        cutX_ = {}; cutY_ = {}; toneY_ = {}; lowCut_.clear();
        for (auto &stage : up_) stage.clear();
        for (auto &stage : down_) stage.clear();
    }
    double rate_;
    Ramp drive_, level_;
    float lineIn_{1}, lineOut_{1};
    float tone_{}, bassCut_{};
    std::array<float, maxChannels> cutX_{}, cutY_{}, toneY_{};
    std::array<Biquad, 4> up_, down_;
    DriveLowCut lowCut_;
};

// ---------------------------------------------------------- dynamics.compressor
// Channel-linked feed-forward compressor with a hard knee. The gain reduction
// is computed in dB from the instantaneous peak, held by a release follower
// and then smoothed by the attack (the "smooth decoupled" detector), so a
// steady level settles exactly on threshold + (level - threshold) / ratio.
class Compressor final : public Effect {
  public:
    Compressor(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        makeup_.snap(0);
        configure();
    }

  private:
    float coefficient(float ms) const noexcept {
        return static_cast<float>(std::exp(-1.0 / (ms * 0.001 * rate_)));
    }
    void configure() noexcept {
        attack_ = coefficient(attackMs_);
        release_ = coefficient(releaseMs_);
        slope_ = 1.f - 1.f / ratio_;
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            float peak = 0;
            for (std::size_t c = 0; c < channels_; ++c) peak = std::max(peak, std::abs(in[c][f]));
            const float over = 20.f * std::log10(std::max(peak, 1e-6f)) - thresholdDb_;
            const float wanted = over > 0 ? over * slope_ : 0.f;
            held_ = std::max(wanted, release_ * held_ + (1.f - release_) * wanted);
            reduction_ = attack_ * reduction_ + (1.f - attack_) * held_;
            // Settle on exactly no reduction instead of decaying forever.
            if (held_ < 1e-6f) held_ = 0;
            if (reduction_ < 1e-6f) reduction_ = 0;
            const float gain = dbToGain(makeup_.next() - reduction_);
            for (std::size_t c = 0; c < channels_; ++c) out[c][f] = in[c][f] * gain;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "threshold") { if (!inside(value, -80, 0)) return false; thresholdDb_ = value; }
        else if (id == "ratio") { if (!inside(value, 1, 20)) return false; ratio_ = value; }
        else if (id == "attack") { if (!inside(value, .1f, 200)) return false; attackMs_ = value; }
        else if (id == "release") { if (!inside(value, 5, 2000)) return false; releaseMs_ = value; }
        else if (id == "makeup") { if (!inside(value, -24, 24)) return false; makeup_.set(value, frames); return true; }
        else return false;
        configure();
        return true;
    }
    void clear() noexcept override { held_ = reduction_ = 0; makeup_.snap(makeup_.target); }
    double rate_;
    float thresholdDb_{-18}, ratio_{3}, attackMs_{20}, releaseMs_{100};
    float attack_{}, release_{}, slope_{}, held_{}, reduction_{};
    Ramp makeup_; // dB
};

// ------------------------------------------------------------ modulation.chorus
// "voices" modulated delay taps per channel around a 7 ms centre, read with
// Catmull-Rom interpolation and averaged; the voices' LFOs are spread evenly
// over a cycle, and the second channel's run "phase" degrees ahead. Depth 100 %
// swings each tap 5 ms either way. out = (1 - mix) * in + mix * delayed:
// 50 % is a chorus, 100 % a pure vibrato.
std::uint32_t chorusLineFrames(const ProcessSpec &spec) {
    return static_cast<std::uint32_t>(std::ceil((chorusCentreMs + chorusDepthMs) * spec.sampleRate / 1000.0)) + 4;
}
class Chorus final : public Effect {
  public:
    Chorus(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate), length_(chorusLineFrames(spec)),
          line_(static_cast<std::size_t>(node.channels) * length_) {
        depth_.snap(chorusDepthMs * .25f); mix_.snap(.25f);
        setRate(.6f);
    }

  private:
    void setRate(float hz) noexcept { increment_ = 2 * std::numbers::pi * hz / rate_; }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const double depth = depth_.next();
            const float mix = mix_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                float *line = line_.data() + c * length_;
                line[cursor_] = in[c][f];
                float delayed = 0;
                for (std::uint32_t v = 0; v < voices_; ++v) {
                    const double swing = depth == 0 ? 0.0
                        : depth * std::sin(phase_ + static_cast<double>(c) * spread_ +
                                           2 * std::numbers::pi * v / voices_);
                    const double position = cursor_ + length_ - (chorusCentreMs + swing) * rate_ / 1000.0;
                    const auto whole = static_cast<std::uint32_t>(position);
                    const auto t = static_cast<float>(position - whole);
                    const auto at = [&](std::uint32_t k) { return line[(whole + length_ + k - 1) % length_]; };
                    const float a = at(0), b = at(1), d = at(2), e = at(3);
                    delayed += b + .5f * t * (d - a + t * (2 * a - 5 * b + 4 * d - e +
                                                           t * (3 * (b - d) + e - a)));
                }
                if (voices_ > 1) delayed /= static_cast<float>(voices_);
                out[c][f] = in[c][f] * (1.f - mix) + delayed * mix;
            }
            if (++cursor_ == length_) cursor_ = 0;
            phase_ += increment_;
            if (phase_ >= 2 * std::numbers::pi) phase_ -= 2 * std::numbers::pi;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "voices") { if (!inside(value, 1, 4) || value != std::floor(value)) return false; voices_ = static_cast<std::uint32_t>(value); }
        else if (id == "rate") { if (!inside(value, .05f, 10)) return false; setRate(value); }
        else if (id == "depth") { if (!inside(value, 0, 100)) return false; depth_.set(value / 100 * chorusDepthMs, frames); }
        else if (id == "phase") { if (!inside(value, 0, 180)) return false; spread_ = value * std::numbers::pi / 180; }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        std::fill(line_.begin(), line_.end(), 0.f);
        cursor_ = 0; phase_ = 0;
        depth_.snap(depth_.target); mix_.snap(mix_.target);
    }
    double rate_, increment_{}, phase_{}, spread_{std::numbers::pi / 2};
    std::uint32_t length_, cursor_{}, voices_{2};
    std::vector<float> line_;
    Ramp depth_, mix_; // depth in ms
};

// ------------------------------------------------------------------ reverb.room
// Pre-delay -> two Schroeder all-passes per input channel -> eight-line
// feedback delay network with a Householder (energy preserving) mixing matrix.
// Each line loses exactly the level that gives the requested 60 dB decay time;
// a one-pole low-pass per line shortens the decay of high frequencies
// ("damping" 0-100 %: corner 20 kHz down to 1 kHz on a log scale). Early
// reflections are six taps of the pre-delayed input, alternating sides,
// "early" dB (off at its -60 dB bottom). The wet sum passes a one-pole
// high-pass at "low_cut" (off at its 20 Hz bottom). out = in + mix * wet.
constexpr std::array<double, 8> reverbLineMs{29.7, 37.1, 41.1, 43.7, 47.3, 53.9, 59.3, 61.7};
constexpr std::array<double, 4> reverbAllpassMs{5.1, 7.9, 5.9, 8.9}; // Two per channel.
constexpr float reverbAllpassGain = .6f;
constexpr std::array<double, 6> reverbEarlyMs{7.3, 11.9, 17.1, 23.3, 29.9, 37.1};
constexpr std::array<float, 6> reverbEarlyGain{.5f, .43f, .36f, .3f, .25f, .2f};
// Types (Room, Hall, Plate, Spring): line and early-reflection lengths relative to Room, and
// the input diffusion. Plate halves the damping (brighter); Spring adds a short chain of six
// all-passes and a two-pole 4.5 kHz top. A type change fades the wet sound out and in.
constexpr std::array<double, 4> reverbTypeLines{1.0, 2.0, .7, .45};
constexpr std::array<double, 4> reverbTypeEarly{1.0, 1.8, .35, .5};
constexpr std::array<float, 4> reverbTypeDiffusion{reverbAllpassGain, reverbAllpassGain, .75f, reverbAllpassGain};
constexpr std::array<double, 6> reverbSpringMs{.9, 1.3, 1.7, 2.1, 2.5, 2.9};
constexpr float reverbSpringGain = .65f;
constexpr double reverbSpringTopHz = 4500.0;
constexpr double reverbTypeFadeMs = 40.0;
std::uint32_t msFrames(double ms, double rate) {
    return std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::lround(ms * rate / 1000.0)));
}
// The memory a reverb claims: lines for the longest space it can take (reverb.room: Hall's; a
// catalogue model: its own), all-passes, a pre-delay line long enough for the latest early
// reflection and echo, and six spring all-passes per channel.
std::uint64_t reverbMemoryFrames(double rate, const ReverbModel *model) {
    const double longest = model ? model->lineScale : *std::max_element(reverbTypeLines.begin(), reverbTypeLines.end());
    const double earliest = model ? model->earlyScale : *std::max_element(reverbTypeEarly.begin(), reverbTypeEarly.end());
    std::uint64_t frames = 0;
    for (const double ms : reverbLineMs) frames += msFrames(ms * longest, rate);
    for (const double ms : reverbAllpassMs) frames += msFrames(ms, rate);
    frames += static_cast<std::uint64_t>(maxChannels) *
              (msFrames(reverbPredelayMaximumMs + std::max(reverbEarlyMs.back() * earliest, model ? double{model->echoMs} : 0.0), rate) +
               1 + 6 * msFrames(reverbSpringMs.back(), rate));
    return frames;
}
// 3C: the catalogue springs show Dwell and Tone (their pre-delay, damping and low cut on the
// Expert page, no early reflections); the catalogue plates no Early control (their early level is
// the model's own).
enum class ReverbPanel { full, spring, plate };
ReverbPanel reverbPanel(const ReverbModel *m) noexcept {
    if (!m) return ReverbPanel::full;
    if (m->typeId == "reverb.m071" || m->typeId == "reverb.m077") return ReverbPanel::spring;
    if (m->typeId == "reverb.m046" || m->typeId == "reverb.m042") return ReverbPanel::plate;
    return ReverbPanel::full;
}
// Dwell: the drive into the springs (-12 to +18 dB, soft-limited); Tone: the springs' top,
// 1.5-9 kHz (61 % about the models' 4.5 kHz).
float springDwellGain(float dwell) noexcept { return std::pow(10.f, (3 * dwell - 12) / 20); }
double springToneHz(float tone) noexcept { return 1500 * std::pow(6.0, tone / 100.0); }
class Reverb final : public Effect {
  public:
    // model: a catalogue reverb's voicing (its space fixed, no "type"), or none for reverb.room.
    Reverb(const NodeSpec &node, const ProcessSpec &spec, const ReverbModel *model = nullptr)
        : Effect(node, spec), rate_(spec.sampleRate), model_(model) {
        // Room for the longest type's lines (Hall; a model: its own), so a type change never allocates.
        std::size_t total = 0;
        const auto claim = [&](Line &line, std::uint32_t frames) {
            line.offset = total; line.length = frames; line.cursor = 0;
            total += frames;
        };
        const double longest = model ? model->lineScale : *std::max_element(reverbTypeLines.begin(), reverbTypeLines.end());
        const double earliest = model ? model->earlyScale : *std::max_element(reverbTypeEarly.begin(), reverbTypeEarly.end());
        const double latest = std::max(reverbEarlyMs.back() * earliest, model ? double{model->echoMs} : 0.0);
        for (std::size_t i = 0; i < lines_.size(); ++i) claim(lines_[i], msFrames(reverbLineMs[i] * longest, rate_));
        for (std::size_t i = 0; i < allpasses_.size(); ++i) claim(allpasses_[i], msFrames(reverbAllpassMs[i], rate_));
        for (auto &line : predelays_) claim(line, msFrames(reverbPredelayMaximumMs + latest, rate_) + 1);
        for (auto &line : springs_) claim(line, msFrames(reverbSpringMs.back(), rate_));
        memory_.assign(total, 0.f);
        springCut_ = onePole(std::min(reverbSpringTopHz, rate_ * 0.45), rate_);
        if (model) {
            type_ = model->base;
            if (model->highCutHz > 0) highCut_ = onePole(std::min<double>(model->highCutHz, rate_ * 0.45), rate_);
            if (model->echoMs > 0) { echo_ = msFrames(model->echoMs, rate_); echoGain_ = dbToGain(model->echoDb); }
        }
        applyType();
        mix_.snap(model ? model->mix / 100 : .2f);
        earlyOn_ = !model || model->early > reverbEarlyOffDb;
        early_level_.snap(earlyOn_ ? dbToGain(model ? model->early : -9.f) : 0.f);
        predelay_ = msFrames(model ? model->predelay : 20, rate_);
        setDamping(model ? model->damping : 45);
        setLowCut(model ? model->lowCut : 100);
        setDecay(model ? model->decay : 1.8f);
        panel_ = reverbPanel(model);
        if (panel_ == ReverbPanel::spring) {
            dwell_.snap(springDwellGain(5));
            tone_.snap(61);
            highCut_ = onePole(std::min(springToneHz(61), rate_ * 0.45), rate_);
        }
    }

  private:
    struct Line { std::size_t offset{}; std::uint32_t length{}, cursor{}; };
    // The type's line and early-reflection lengths (Room exactly as before types existed),
    // then the decay again for them. Changing the type starts the reverb afresh.
    void applyType() noexcept {
        const auto t = static_cast<std::size_t>(type_);
        const double lineScale = model_ ? model_->lineScale : reverbTypeLines[t];
        const double earlyScale = model_ ? model_->earlyScale : reverbTypeEarly[t];
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            lines_[i].length = msFrames(reverbLineMs[i] * lineScale, rate_);
            lines_[i].cursor = 0;
        }
        for (std::size_t k = 0; k < early_.size(); ++k) early_[k] = msFrames(reverbEarlyMs[k] * earlyScale, rate_);
        for (std::size_t k = 0; k < springs_.size(); ++k) {
            springs_[k].length = msFrames(reverbSpringMs[k % reverbSpringMs.size()], rate_);
            springs_[k].cursor = 0;
        }
        diffusion_ = model_ ? model_->diffusion : reverbTypeDiffusion[t];
        setDecay(decaySeconds_);
        setDamping(dampingPercent_);
    }
    void setDamping(float percent) noexcept {
        dampingPercent_ = percent;
        if (model_) percent *= model_->dampingScale;
        else if (type_ == 2) percent *= .5f; // Plate: brighter, its highs die away more slowly.
        const double hz = reverbDampingTopHz * std::pow(reverbDampingBottomHz / reverbDampingTopHz, percent / 100.0);
        damping_ = onePole(std::min(hz, rate_ * 0.45), rate_);
    }
    void setLowCut(float hz) noexcept {
        lowCut_ = hz <= reverbLowCutOffHz ? 0.f : static_cast<float>(1.0 / (1.0 + 2 * std::numbers::pi * hz / rate_));
    }
    void setDecay(float seconds) noexcept {
        decaySeconds_ = seconds;
        for (std::size_t i = 0; i < lines_.size(); ++i)
            gains_[i] = static_cast<float>(std::pow(10.0, -3.0 * lines_[i].length / (rate_ * seconds)));
    }
    void step(Line &line) noexcept { if (++line.cursor == line.length) line.cursor = 0; }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        float *memory = memory_.data();
        const bool spring = panel_ == ReverbPanel::spring;
        for (std::uint32_t f = 0; f < frames; ++f) {
            std::array<float, maxChannels> fed{}, early{}, echoed{};
            const float earlyLevel = early_level_.next();
            float dwell = 1;
            if (spring) {
                dwell = dwell_.next();
                if (tone_.moving()) { // The springs' top follows Tone, redesigned every 16 frames.
                    tone_.next();
                    if (++toneCount_ >= 16 || !tone_.moving()) {
                        toneCount_ = 0;
                        highCut_ = onePole(std::min(springToneHz(tone_.current), rate_ * 0.45), rate_);
                    }
                }
            }
            for (std::size_t c = 0; c < channels_; ++c) {
                auto &pre = predelays_[c];
                memory[pre.offset + pre.cursor] = in[c][f];
                const auto at = [&](std::uint32_t back) {
                    return memory[pre.offset + (pre.cursor + pre.length - back) % pre.length];
                };
                float x = at(predelay_);
                if (echo_ != 0) { // One discrete echo: heard, and fed into the space.
                    echoed[c] = echoGain_ * at(predelay_ + echo_);
                    x += .5f * echoed[c];
                }
                if (earlyOn_)
                    for (std::size_t k = 0; k < early_.size(); ++k)
                        early[channels_ == 2 ? (k + c) & 1 : 0] += reverbEarlyGain[k] * at(predelay_ + early_[k]);
                step(pre);
                for (std::size_t k = 0; k < 2; ++k) {
                    auto &allpass = allpasses_[c * 2 + k];
                    float &slot = memory[allpass.offset + allpass.cursor];
                    const float y = slot - diffusion_ * x;
                    slot = x + diffusion_ * y;
                    step(allpass);
                    x = y;
                }
                if (spring) x = std::tanh(dwell * x) / std::sqrt(dwell); // Dwell: pushed into the springs.
                if (type_ == 3) { // Spring: a short chain of six all-passes (dense, metallic), then darker.
                    for (std::size_t k = 0; k < reverbSpringMs.size(); ++k) {
                        auto &allpass = springs_[c * reverbSpringMs.size() + k];
                        float &slot = memory[allpass.offset + allpass.cursor];
                        const float y = slot - reverbSpringGain * x;
                        slot = x + reverbSpringGain * y;
                        step(allpass);
                        x = y;
                    }
                    spring_[c] += springCut_ * (x - spring_[c]); // Two poles at the spring's top.
                    spring2_[c] += springCut_ * (spring_[c] - spring2_[c]);
                    x = spring2_[c];
                }
                fed[c] = x;
            }
            std::array<float, 8> tap, back;
            float sum = 0, left = 0, right = 0;
            for (std::size_t i = 0; i < 8; ++i) {
                tap[i] = memory[lines_[i].offset + lines_[i].cursor];
                damped_[i] += damping_ * (tap[i] - damped_[i]);
                back[i] = damped_[i] * gains_[i];
                sum += back[i];
                left += (i & 1) ? -tap[i] : tap[i];
                right += (i & 2) ? -tap[i] : tap[i];
            }
            sum *= .25f; // Householder: x - (2 / N) * sum(x).
            for (std::size_t i = 0; i < 8; ++i) {
                const float inject = channels_ == 2 ? fed[i & 1] * .5f : fed[0] * .35355339f;
                memory[lines_[i].offset + lines_[i].cursor] = inject + back[i] - sum;
                step(lines_[i]);
            }
            // A type change: the wet sound fades out, the new space starts, it fades in.
            if (pendingType_ >= 0 && typeGain_.current == 0 && !typeGain_.moving()) {
                type_ = pendingType_;
                pendingType_ = -1;
                clearSpace(); // The pre-delay line keeps the input, so it re-enters smoothly.
                applyType();
                typeGain_.set(1, fadeFrames());
            }
            const float mix = mix_.next() * typeGain_.next();
            for (std::size_t c = 0; c < channels_; ++c) heard_ = heard_ || in[c][f] != 0;
            std::array<float, 2> wet{left * .25f, right * .25f};
            for (std::size_t c = 0; c < channels_; ++c) {
                if (earlyOn_) wet[c] += earlyLevel * early[c];
                if (echo_ != 0) wet[c] += echoed[c];
                if (highCut_ != 0) { top_[c] += highCut_ * (wet[c] - top_[c]); wet[c] = top_[c]; }
                if (lowCut_ != 0) { // One-pole high-pass on the wet sum.
                    const float high = lowCut_ * (cutY_[c] + wet[c] - cutX_[c]);
                    cutX_[c] = wet[c]; cutY_[c] = high;
                    wet[c] = high;
                }
                out[c][f] = in[c][f] + mix * wet[c];
            }
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (panel_ == ReverbPanel::spring) { // Its own panel: Dwell, Tone; the rest on the Expert page.
            const auto glide = heard_ ? std::max(frames, static_cast<std::uint32_t>(.02 * rate_)) : frames;
            if (id == "dwell") { if (!inside(value, 0, 10)) return false; dwell_.set(springDwellGain(value), glide); return true; }
            if (id == "tone") {
                if (!inside(value, 0, 100)) return false;
                tone_.set(value, glide);
                if (!tone_.moving()) highCut_ = onePole(std::min(springToneHz(value), rate_ * 0.45), rate_);
                return true;
            }
            if (id == "predelay" || id == "damping" || id == "low_cut" || id == "early" || id == "type") return false;
            if (id == "ex_predelay") id = "predelay";
            else if (id == "ex_damping") id = "damping";
            else if (id == "ex_low_cut") id = "low_cut";
        }
        if (panel_ != ReverbPanel::full && (id == "early" || id == "type")) return false;
        if (id == "type") {
            if (!inside(value, 0, 3) || std::trunc(value) != value) return false;
            const int type = static_cast<int>(value);
            if (!heard_) { // Silent so far: the new space at once.
                pendingType_ = -1;
                if (type != type_) { type_ = type; clearMemory(); applyType(); }
            } else if (type == type_) { // Back to the space playing now: keep it.
                if (pendingType_ >= 0) { pendingType_ = -1; typeGain_.set(1, fadeFrames()); }
            } else if (type != pendingType_) {
                pendingType_ = type; // A different space starts afresh, after a fade.
                typeGain_.set(0, fadeFrames());
            }
            return true;
        }
        if (id == "decay") { if (!inside(value, .2f, 20)) return false; setDecay(value); }
        else if (id == "damping") { if (!inside(value, 0, 100)) return false; setDamping(value); }
        else if (id == "predelay") {
            if (!inside(value, 0, static_cast<float>(reverbPredelayMaximumMs))) return false;
            predelay_ = static_cast<std::uint32_t>(std::lround(value * rate_ / 1000.0));
        }
        else if (id == "early") {
            if (!inside(value, reverbEarlyOffDb, 0)) return false;
            earlyOn_ = value > reverbEarlyOffDb;
            early_level_.set(earlyOn_ ? dbToGain(value) : 0.f, frames);
        }
        else if (id == "low_cut") { if (!inside(value, static_cast<float>(reverbLowCutOffHz), 500)) return false; setLowCut(value); }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else return false;
        return true;
    }
    std::uint32_t fadeFrames() const noexcept { return static_cast<std::uint32_t>(reverbTypeFadeMs * 0.001 * rate_); }
    void clearMemory() noexcept {
        std::fill(memory_.begin(), memory_.end(), 0.f);
        damped_ = {}; cutX_ = {}; cutY_ = {}; spring_ = {}; spring2_ = {}; top_ = {};
    }
    // Everything but the pre-delay lines.
    void clearSpace() noexcept {
        const auto wipe = [&](const Line &line) { std::fill_n(memory_.data() + line.offset, line.length, 0.f); };
        for (const auto &line : lines_) wipe(line);
        for (const auto &line : allpasses_) wipe(line);
        for (const auto &line : springs_) wipe(line);
        damped_ = {}; cutX_ = {}; cutY_ = {}; spring_ = {}; spring2_ = {}; top_ = {};
    }
    void clear() noexcept override {
        if (pendingType_ >= 0) { type_ = pendingType_; pendingType_ = -1; applyType(); }
        clearMemory();
        typeGain_.snap(1);
        heard_ = false;
        mix_.snap(mix_.target); early_level_.snap(early_level_.target);
        dwell_.snap(dwell_.target);
        if (tone_.moving()) { tone_.snap(tone_.target); highCut_ = onePole(std::min(springToneHz(tone_.current), rate_ * 0.45), rate_); }
    }
    double rate_;
    const ReverbModel *model_{};
    ReverbPanel panel_{ReverbPanel::full};
    Ramp dwell_, tone_;
    std::uint32_t toneCount_{};
    std::uint32_t echo_{};
    float echoGain_{}, highCut_{};
    std::array<float, maxChannels> top_{};
    std::array<Line, 8> lines_;
    std::array<Line, 4> allpasses_;
    std::array<Line, maxChannels> predelays_;
    std::array<Line, maxChannels * 6> springs_;
    std::array<float, maxChannels> spring_{}, spring2_{};
    int type_{0}, pendingType_{-1};
    Ramp typeGain_{1, 1};
    bool heard_{};
    float dampingPercent_{45};
    float diffusion_{reverbAllpassGain}, decaySeconds_{1.8f}, springCut_{};
    std::vector<float> memory_;
    std::array<float, 8> gains_{}, damped_{};
    std::array<std::uint32_t, 6> early_{};
    std::array<float, maxChannels> cutX_{}, cutY_{};
    float damping_{}, lowCut_{};
    bool earlyOn_{true};
    std::uint32_t predelay_{};
    Ramp mix_, early_level_;
};

// ---------------------------------------------------------- modulation.tremolo
// An LFO u running 0 -> 1 -> 0 each cycle: sine .5 - .5 cos, triangle, or a
// square (0 for the first half, 1 for the second). Tremolo: each channel's
// level is 1 - depth * u, the second channel "phase" degrees later.
// Auto-pan (stereo only): the position p = depth * (2u - 1) runs from left to
// right; the far side is lowered by |p|, the near side kept, so the centre is
// unity on both sides.
class Tremolo final : public Effect {
  public:
    Tremolo(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        depth_.snap(.5f);
        increment_ = 2 * std::numbers::pi * 4 / rate_;
    }

  private:
    float lfo(double phase) const noexcept {
        if (phase >= 2 * std::numbers::pi) phase -= 2 * std::numbers::pi;
        if (waveform_ == 1) return static_cast<float>(phase < std::numbers::pi ? phase / std::numbers::pi : 2 - phase / std::numbers::pi);
        if (waveform_ == 2) return phase < std::numbers::pi ? 0.f : 1.f;
        return static_cast<float>(.5 - .5 * std::cos(phase));
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float depth = depth_.next();
            if (pan_ && channels_ == 2) {
                const float position = depth * (2 * lfo(phase_) - 1);
                out[0][f] = in[0][f] * std::min(1.f, 1 - position);
                out[1][f] = in[1][f] * std::min(1.f, 1 + position);
            } else if (pan_) {
                out[0][f] = in[0][f];
            } else
                for (std::size_t c = 0; c < channels_; ++c)
                    out[c][f] = in[c][f] * (1 - depth * lfo(c == 0 ? phase_ : phase_ + spread_));
            phase_ += increment_;
            if (phase_ >= 2 * std::numbers::pi) phase_ -= 2 * std::numbers::pi;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "mode") { if (value != 0 && value != 1) return false; pan_ = value == 1; }
        else if (id == "rate") { if (!inside(value, .05f, 20)) return false; increment_ = 2 * std::numbers::pi * value / rate_; }
        else if (id == "waveform") { if (!inside(value, 0, 2) || value != std::floor(value)) return false; waveform_ = static_cast<int>(value); }
        else if (id == "depth") { if (!inside(value, 0, 100)) return false; depth_.set(value / 100, frames); }
        else if (id == "phase") { if (!inside(value, 0, 180)) return false; spread_ = value * std::numbers::pi / 180; }
        else return false;
        return true;
    }
    void clear() noexcept override { phase_ = 0; depth_.snap(depth_.target); }
    double rate_, increment_{}, phase_{}, spread_{};
    bool pan_{};
    int waveform_{};
    Ramp depth_;
};

// ----------------------------------------------------------- modulation.phaser
// 2 to 12 first-order all-pass stages with a common, swept corner frequency,
// mixed with the dry signal: out = (1 - mix) * in + mix * stages. Each stage
// turns the phase by -2 atan(f / corner); with four stages the sum cancels at
// 180 and 540 degrees, notches at 0.414 and 2.414 times the corner, and every
// two more stages add a notch. Feedback around the stages (negative inverts
// it) raises resonant peaks between the notches. The corner sweeps
// depth * 1.5 octaves either side of "centre".
class Phaser final : public Effect {
  public:
    Phaser(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        depth_.snap(.6f); feedback_.snap(.2f); mix_.snap(.5f);
        increment_ = 2 * std::numbers::pi * .4 / rate_;
        coefficient_ = target_ = coefficientAt(0);
    }

  private:
    float coefficientAt(double lfo) const noexcept {
        const double corner = std::min(centre_ * std::pow(2.0, 1.5 * depth_.current * lfo), rate_ * .45);
        const double t = std::tan(std::numbers::pi * corner / rate_);
        return static_cast<float>((t - 1) / (t + 1));
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            // The corner moves slowly: its coefficient is recomputed every 16
            // frames and interpolated in between.
            if (countdown_ == 0) {
                target_ = coefficientAt(std::sin(phase_ + increment_ * phaserUpdateFrames));
                step_ = (target_ - coefficient_) / static_cast<float>(phaserUpdateFrames);
                countdown_ = phaserUpdateFrames;
            }
            coefficient_ += step_;
            --countdown_;
            const float feedback = feedback_.next(), mix = mix_.next();
            depth_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                float stage = in[c][f] + feedback * last_[c];
                for (std::size_t k = 0; k < stages_; ++k) {
                    // y = a x + x1 - a y1
                    const float y = coefficient_ * stage + x1_[k][c] - coefficient_ * y1_[k][c];
                    x1_[k][c] = stage; y1_[k][c] = y;
                    stage = y;
                }
                last_[c] = stage;
                out[c][f] = mix == .5f ? .5f * (in[c][f] + stage) : in[c][f] * (1.f - mix) + stage * mix;
            }
            phase_ += increment_;
            if (phase_ >= 2 * std::numbers::pi) phase_ -= 2 * std::numbers::pi;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "stages") {
            if (!inside(value, 0, 4) || value != std::floor(value)) return false;
            stages_ = phaserStageCounts[static_cast<std::size_t>(value)];
        }
        else if (id == "rate") { if (!inside(value, .05f, 10)) return false; increment_ = 2 * std::numbers::pi * value / rate_; }
        else if (id == "depth") { if (!inside(value, 0, 100)) return false; depth_.set(value / 100, frames); }
        else if (id == "centre") { if (!inside(value, 100, 4000)) return false; centre_ = value; }
        else if (id == "feedback") { if (!inside(value, -90, 90)) return false; feedback_.set(value / 100, frames); }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        phase_ = 0; countdown_ = 0;
        depth_.snap(depth_.target); feedback_.snap(feedback_.target); mix_.snap(mix_.target);
        coefficient_ = target_ = coefficientAt(0); step_ = 0;
        x1_ = {}; y1_ = {}; last_ = {};
    }
    double rate_, increment_{}, phase_{}, centre_{800};
    Ramp depth_, feedback_, mix_;
    float coefficient_{}, target_{}, step_{};
    std::uint32_t countdown_{}, stages_{4};
    std::array<std::array<float, maxChannels>, 12> x1_{}, y1_{};
    std::array<float, maxChannels> last_{};
};

// ---------------------------------------------------------- modulation.flanger
// A short delay (0.2 to 15 ms, swept by the LFO) with feedback, mixed with the
// dry signal: out = (1 - mix) * in + mix * delayed. At 50 % it is a comb
// filter whose notches fall at odd multiples of 1 / (2 * delay) and move with
// the sweep. Depth 100 % lets the sweep double and halve the delay.
class Flanger final : public Effect {
  public:
    Flanger(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate),
          length_(static_cast<std::uint32_t>(std::ceil(flangerMaximumMs * 2 * spec.sampleRate / 1000.0)) + 8),
          line_(static_cast<std::size_t>(node.channels) * length_) {
        depth_.snap(.4f); feedback_.snap(.25f); delay_.snap(3); mix_.snap(.5f);
        increment_ = 2 * std::numbers::pi * .2 / rate_;
    }

  private:
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const double depth = depth_.next(), manual = delay_.next();
            const float feedback = feedback_.next(), mix = mix_.next();
            // The sweep scales the delay between manual / (1 + depth) and
            // manual * (1 + depth), never below one frame.
            const double ms = depth == 0 ? manual : manual * std::pow(1 + depth, std::sin(phase_));
            const double frames_ = std::max(1.0, ms * rate_ / 1000.0);
            for (std::size_t c = 0; c < channels_; ++c) {
                float *line = line_.data() + c * length_;
                const double position = cursor_ + length_ - frames_;
                const auto whole = static_cast<std::uint32_t>(position);
                const auto t = static_cast<float>(position - whole);
                const float a = line[whole % length_], b = line[(whole + 1) % length_];
                const float delayed = a + t * (b - a);
                line[cursor_] = in[c][f] + feedback * delayed;
                out[c][f] = mix == .5f ? .5f * (in[c][f] + delayed) : in[c][f] * (1.f - mix) + delayed * mix;
            }
            if (++cursor_ == length_) cursor_ = 0;
            phase_ += increment_;
            if (phase_ >= 2 * std::numbers::pi) phase_ -= 2 * std::numbers::pi;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "delay") { if (!inside(value, .2f, static_cast<float>(flangerMaximumMs))) return false; delay_.set(value, frames); }
        else if (id == "rate") { if (!inside(value, .02f, 10)) return false; increment_ = 2 * std::numbers::pi * value / rate_; }
        else if (id == "depth") { if (!inside(value, 0, 100)) return false; depth_.set(value / 100, frames); }
        else if (id == "feedback") { if (!inside(value, -95, 95)) return false; feedback_.set(value / 100, frames); }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        std::fill(line_.begin(), line_.end(), 0.f);
        cursor_ = 0; phase_ = 0;
        depth_.snap(depth_.target); feedback_.snap(feedback_.target); delay_.snap(delay_.target);
        mix_.snap(mix_.target);
    }
    double rate_, increment_{}, phase_{};
    std::uint32_t length_, cursor_{};
    std::vector<float> line_;
    Ramp depth_, feedback_, delay_, mix_; // delay in ms
};

// ------------------------------------------------- drive.mid_boost / hard_clip / fuzz
// Behavioural models of three classic pedal circuit families, built from the
// published topology of each (where its filters sit and what clips), not from
// component-level simulation and not matched against hardware.
//
// mid_boost: op-amp overdrive with clipping diodes in the feedback loop. Only
//   what passes a 720 Hz high-pass (4.7 k / 47 nF) is amplified and softly
//   clipped; the clean signal is added back, so lows stay clean and the mids
//   lead. Gain 1 + (51 k + drive * 500 k) / 4.7 k, rolled off by 51 pF.
// hard_clip: high-gain op-amp stage (lows cut at 60 Hz, an extra 20 dB above
//   1.5 kHz) into diodes to ground, a hard clip; then the reverse-acting
//   "filter" low-pass, 1 / (2 pi (1.5 k + filter * 100 k) 3.3 nF): 32 kHz to 475 Hz.
// fuzz: two-transistor fuzz. Very high gain into an unevenly biased stage, so
//   one half of the wave clips long before the other.
// They clip at four (mid_boost) or eight times the sample rate, between steep
// low-passes.
enum class DriveKind { midBoost, hardClip, fuzz };
template <DriveKind kind> class ClassicDrive final : public Effect {
  public:
    ClassicDrive(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        constexpr std::array<double, 4> q{0.50979558, 0.60134489, 0.89997622, 2.56291545};
        const double cutoff = std::min(20000.0, rate_ * 0.45), fast = rate_ * factor;
        for (std::size_t k = 0; k < q.size(); ++k) {
            up_[k].lowpass(fast, cutoff, q[k]);
            down_[k] = up_[k];
        }
        const auto highpass = [&](double hz) { return static_cast<float>(1.0 / (1.0 + 2 * std::numbers::pi * hz / fast)); };
        first_ = highpass(kind == DriveKind::midBoost ? 720.0 : kind == DriveKind::hardClip ? 60.0 : 30.0);
        second_ = highpass(1539.0);
        block_ = static_cast<float>(1.0 / (1.0 + 2 * std::numbers::pi * 20.0 / rate_));
        emphasis_ = referenceEmphasis(); // Worked out here, never on the audio thread.
        level_.snap(1);
        setAmount(kind == DriveKind::midBoost ? 5.f : kind == DriveKind::hardClip ? 6.f : 7.f, 0);
        setTone(50);
    }

  private:
    // The harder clippers make stronger high harmonics and need more headroom
    // above the audio band than the soft one.
    static constexpr std::uint32_t factor = kind == DriveKind::midBoost ? driveOversampling : 2 * driveOversampling;
    static float shape(float v) noexcept {
        if (kind == DriveKind::midBoost) return std::tanh(v);
        if (kind == DriveKind::hardClip) return v / std::sqrt(std::sqrt(1 + v * v * v * v));
        // Uneven halves: the upper clips at 1, the lower at 0.35.
        return v > 0 ? std::tanh(v) : fuzzFloor * std::tanh(v / fuzzFloor);
    }
    // Peak out of the clipping stage for a driveReferencePeak sine, on the
    // static curve (filters ignored): what the output scaling divides by.
    // |1 + emphasis x one-pole high-pass at 1539 Hz| at the reference frequency
    // (about 5.5, +14.8 dB at 1 kHz): the hard clipper's gain ahead of the curve.
    static float referenceEmphasis() noexcept {
        const double x = driveReferenceHz / 1539.0, magnitude = x / std::sqrt(1 + x * x), phase = std::atan(1 / x);
        return static_cast<float>(std::hypot(1 + hardClipEmphasis * magnitude * std::cos(phase),
                                             hardClipEmphasis * magnitude * std::sin(phase)));
    }
    float referenceOut(float gain) const noexcept {
        constexpr float r = driveReferencePeak;
        if (kind == DriveKind::midBoost) return r + std::tanh(gain * r); // Clean path plus clipped part.
        if (kind == DriveKind::hardClip) return shape(gain * r * emphasis_);
        return shape(gain * r + fuzzBias) - shape(fuzzBias); // Upper half, from the resting point.
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float gain = gain_.next();
            const float level = level_.next() * driveReferencePeak / referenceOut(gain);
            for (std::size_t c = 0; c < channels_; ++c) {
                float sample = 0;
                for (std::uint32_t phase = 0; phase < factor; ++phase) {
                    float x = phase == 0 ? lowCut_.tick(in[c][f] * lineIn_, c) * static_cast<float>(factor) : 0.f;
                    for (auto &stage : up_) x = stage.tick(x, c);
                    // One-pole high-pass on the oversampled signal.
                    const float high = first_ * (firstY_[c] + x - firstX_[c]);
                    firstX_[c] = x; firstY_[c] = high;
                    if (kind == DriveKind::midBoost) {
                        float driven = std::tanh(gain * high);
                        loopY_[c] += loop_ * (driven - loopY_[c]); // The 51 pF across the gain.
                        sample = x + loopY_[c];
                    } else if (kind == DriveKind::hardClip) {
                        const float bright = second_ * (secondY_[c] + high - secondX_[c]);
                        secondX_[c] = high; secondY_[c] = bright;
                        sample = shape(gain * (high + hardClipEmphasis * bright));
                    } else
                        sample = shape(gain * high + fuzzBias) - shape(fuzzBias);
                    for (auto &stage : down_) sample = stage.tick(sample, c);
                }
                if (kind == DriveKind::fuzz) { // The bias shifts the average: block it.
                    const float steady = block_ * (blockY_[c] + sample - blockX_[c]);
                    blockX_[c] = sample; blockY_[c] = steady;
                    sample = steady;
                }
                toneY_[c] += tone_ * (sample - toneY_[c]);
                out[c][f] = toneY_[c] * level * lineOut_;
            }
        }
    }
    void setAmount(float amount, std::uint32_t frames) noexcept {
        const double d = amount / 10.0;
        if (kind == DriveKind::midBoost) {
            const double resistance = 51e3 + d * 500e3;
            gain_.set(static_cast<float>(resistance / 4.7e3), frames); // The clean path supplies the "1 +".
            loop_ = onePole(std::min(1.0 / (2 * std::numbers::pi * resistance * 51e-12), rate_ * 1.8),
                            rate_ * factor);
        } else if (kind == DriveKind::hardClip) gain_.set(static_cast<float>(std::pow(10.0, 3 * d)), frames);
        else gain_.set(static_cast<float>(std::pow(10.0, 1 + 2 * d)), frames);
    }
    // Tone 0-100 %, dark to bright: the mid boost's tone pot (720 Hz-3.2 kHz),
    // the hard clipper's filter pot turned the other way (its resistance grows
    // as the sound darkens), the fuzz's low-pass from 1 kHz to 10 kHz.
    void setTone(float percent) noexcept {
        double hz = fuzzToneHz(percent);
        if (kind == DriveKind::midBoost) hz = 720.0 * std::pow(3200.0 / 720.0, percent / 100.0);
        if (kind == DriveKind::hardClip)
            hz = 1.0 / (2 * std::numbers::pi * (1.5e3 + (100 - percent) / 100.0 * 100e3) * 3.3e-9);
        tone_ = onePole(std::min(hz, rate_ * 0.45), rate_);
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "input") return setInput(value, lineIn_, lineOut_);
        if (id == "drive") { if (!inside(value, 0, 10)) return false; setAmount(value, frames); }
        else if (id == "low_cut") return lowCut_.set(value, rate_);
        else if (id == "tone") { if (!inside(value, 0, 100)) return false; setTone(value); }
        else if (id == "level") { if (!inside(value, driveLevelMinimumDb, driveLevelMaximumDb)) return false; level_.set(dbToGain(value), frames); }
        else return false;
        return true;
    }
    void clear() noexcept override {
        gain_.snap(gain_.target); level_.snap(level_.target);
        firstX_ = {}; firstY_ = {}; secondX_ = {}; secondY_ = {}; loopY_ = {}; toneY_ = {};
        blockX_ = {}; blockY_ = {}; lowCut_.clear();
        for (auto &stage : up_) stage.clear();
        for (auto &stage : down_) stage.clear();
    }
    double rate_;
    Ramp gain_, level_;
    float lineIn_{1}, lineOut_{1};
    float first_{}, second_{}, loop_{}, tone_{}, block_{}, emphasis_{1};
    std::array<float, maxChannels> firstX_{}, firstY_{}, secondX_{}, secondY_{}, loopY_{}, toneY_{},
        blockX_{}, blockY_{};
    std::array<Biquad, 4> up_, down_;
    DriveLowCut lowCut_;
};



// ---------------------------------------------------------------- routing.crossover (06)
// One input, two outputs: "low" and "high", Linkwitz-Riley at 12, 24 or 48 dB/oct, so the two
// outputs summed are flat (at 12 dB/oct the high side is inverted, as the alignment needs).
// The crossover glides on a log scale; every slope keeps running so a change crossfades; each
// side has its level. Bypassed: the input on "low", silence on "high" (their sum is the input).
class Crossover final : public Processor {
  public:
    Crossover(const NodeSpec &node, const ProcessSpec &spec) : channels_(node.channels), rate_(spec.sampleRate) {
        hz_.snap(std::log2(180.f));
        for (std::size_t s = 0; s < 3; ++s) weight_[s].snap(s == 1 ? 1.f : 0.f);
        level_[0].snap(1); level_[1].snap(1); wet_.snap(1);
        design();
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.size() < 2) return;
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (clock_++ % 16 == 0 && hz_.moving()) { hz_.advance(16); design(); }
            std::array<float, 3> w{weight_[0].next(), weight_[1].next(), weight_[2].next()};
            const float lowGain = level_[0].next(), highGain = level_[1].next(), wet = wet_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                const float x = inputs.empty() || c >= inputs[0].channels.size() ? 0.f : inputs[0].channels[c][f];
                heard_ = heard_ || x != 0;
                // 12 dB/oct: two first-order sections; the high side inverted.
                const float low2 = lp1b_.tick(lp1a_.tick(x, c), c), high2 = -hp1b_.tick(hp1a_.tick(x, c), c);
                const float low4 = low4_.tick(x, c), high4 = high4_.tick(x, c);
                const float low8 = low8b_.tick(low8a_.tick(x, c), c), high8 = high8b_.tick(high8a_.tick(x, c), c);
                const float low = w[0] * low2 + w[1] * low4 + w[2] * low8;
                const float high = w[0] * high2 + w[1] * high4 + w[2] * high8;
                outputs[0].channels[c][f] = x + (low * lowGain - x) * wet;
                outputs[1].channels[c][f] = high * highGain * wet;
            }
        }
    }
    void reset() noexcept override {
        hz_.snap(hz_.target);
        for (auto &w : weight_) w.snap(w.target);
        for (auto &l : level_) l.snap(l.target);
        wet_.snap(wet_.target);
        for (auto *b : {&lp1a_, &lp1b_, &hp1a_, &hp1b_}) b->clear();
        low4_.clear(); high4_.clear();
        for (auto *l : {&low8a_, &low8b_, &high8a_, &high8b_}) l->clear();
        heard_ = false;
        design();
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "bypass") {
            if (value != 0 && value != 1) return false;
            wet_.set(value != 0 ? 0.f : 1.f, bypassFrames);
        } else if (id == "freq") {
            if (!inside(value, 40, 8000)) return false;
            hz_.set(std::log2(value), heard_ ? static_cast<std::uint32_t>(multibandGlideMs * 0.001 * rate_) : 0);
            if (!hz_.moving()) design();
        } else if (id == "slope") {
            if (value != 0 && value != 1 && value != 2) return false;
            // A switch (no smoothing from the runtime): once heard it crossfades.
            const auto fade = heard_ ? std::max(frames, static_cast<std::uint32_t>(crossoverSlopeFadeMs * 0.001 * rate_)) : 0u;
            for (std::size_t s = 0; s < 3; ++s) weight_[s].set(s == static_cast<std::size_t>(value) ? 1.f : 0.f, fade);
        } else if (id == "low_level" || id == "high_level") {
            if (!inside(value, -60, 12)) return false;
            level_[id == "low_level" ? 0 : 1].set(dbToGain(value), frames);
        } else return false;
        return true;
    }

  private:
    void design() noexcept {
        const double hz = std::min<double>(std::exp2(hz_.current), rate_ * 0.45);
        const double k = std::tan(std::numbers::pi * hz / rate_);
        for (auto *b : {&lp1a_, &lp1b_}) b->normalise(k, k, 0, 1 + k, k - 1, 0);
        for (auto *b : {&hp1a_, &hp1b_}) b->normalise(1, -1, 0, 1 + k, k - 1, 0);
        low4_.design(rate_, hz, false); high4_.design(rate_, hz, true);
        low8a_.design(rate_, hz, false); low8b_.design(rate_, hz, false);
        high8a_.design(rate_, hz, true); high8b_.design(rate_, hz, true);
    }
    std::size_t channels_;
    double rate_;
    Ramp hz_, wet_;
    std::array<Ramp, 3> weight_;
    std::array<Ramp, 2> level_;
    Biquad lp1a_, lp1b_, hp1a_, hp1b_;
    Lr4 low4_, high4_;
    Bw4 low8a_, low8b_, high8a_, high8b_; // Linkwitz-Riley 8th order: Butterworth 4th, twice.
    std::uint32_t clock_{};
    bool heard_{};
};

// ---------------------------------------------------------------- routing.mixer (19)
// Inputs a-d, each with its level (the bottom, mixerMuteDb, is silent) and pan (balance on a
// stereo node; none on one channel), summed, then the output level. "inputs" (1-4) sets how
// many take part; the others are silent. Bypassed: the inputs summed at unity.
class Mixer final : public Processor {
  public:
    Mixer(const NodeSpec &node, const ProcessSpec &) : channels_(node.channels) {
        for (auto &g : gain_) g.snap(1);
        for (auto &b : balance_) b.snap(0);
        for (auto &u : used_) u.snap(1);
        level_.snap(1); wet_.snap(1);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::uint32_t f = 0; f < frames; ++f) {
            std::array<float, 4> gain{}, balance{};
            for (std::size_t i = 0; i < 4; ++i) { gain[i] = gain_[i].next() * used_[i].next(); balance[i] = balance_[i].next(); }
            const float level = level_.next(), wet = wet_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                float mixed = 0, plain = 0;
                for (std::size_t i = 0; i < 4 && i < inputs.size(); ++i) {
                    const float x = c < inputs[i].channels.size() ? inputs[i].channels[c][f] : 0.f;
                    heard_ = heard_ || x != 0;
                    plain += x;
                    float side = 1;
                    if (channels_ == 2) side = c == 0 ? std::min(1.f, 1 - balance[i]) : std::min(1.f, 1 + balance[i]);
                    mixed += x * gain[i] * side;
                }
                outputs[0].channels[c][f] = wet == 1 ? mixed * level : plain + (mixed * level - plain) * wet;
            }
        }
    }
    void reset() noexcept override {
        for (auto *r : {&gain_[0], &gain_[1], &gain_[2], &gain_[3], &balance_[0], &balance_[1], &balance_[2], &balance_[3],
                        &used_[0], &used_[1], &used_[2], &used_[3], &level_, &wet_})
            r->snap(r->target);
        heard_ = false;
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "bypass") {
            if (value != 0 && value != 1) return false;
            wet_.set(value != 0 ? 0.f : 1.f, bypassFrames);
        } else if (id == "inputs") {
            if (value < 1 || value > 4 || std::trunc(value) != value) return false;
            for (std::size_t i = 0; i < 4; ++i) used_[i].set(i < static_cast<std::size_t>(value) ? 1.f : 0.f, heard_ ? bypassFrames : 0);
        } else if (id == "level") {
            if (!inside(value, -60, 12)) return false;
            level_.set(dbToGain(value), heard_ ? frames : 0);
        } else if (id.size() > 2 && id[0] >= 'a' && id[0] <= 'd' && id[1] == '_') {
            const auto i = static_cast<std::size_t>(id[0] - 'a');
            const auto name = id.substr(2);
            // Before any sound (a rig loading), at once; after, smoothed.
            if (name == "level") {
                if (!inside(value, mixerMuteDb, 12)) return false;
                gain_[i].set(value <= mixerMuteDb ? 0.f : dbToGain(value), heard_ ? frames : 0);
            } else if (name == "pan") {
                if (!inside(value, -100, 100)) return false;
                balance_[i].set(value / 100, heard_ ? frames : 0);
            } else return false;
        } else return false;
        return true;
    }

  private:
    std::size_t channels_;
    std::array<Ramp, 4> gain_, balance_, used_;
    Ramp level_, wet_;
    bool heard_{};
};

// ---------------------------------------------------------------- routing.multiplexer (21)
// Inputs a-d; "select" (A-D) is heard, crossfading from the one before over "fade" (0-100 ms).
// An input with no cable is silent. The spec's control source is the rig's own: a Scene
// recalls the selection, a Control Map moves it in four equal segments of a CC (0-31 A ...
// 96-127 D). Bypassed: A.
class Multiplexer final : public Processor {
  public:
    Multiplexer(const NodeSpec &node, const ProcessSpec &spec) : channels_(node.channels), rate_(spec.sampleRate) {
        for (std::size_t i = 0; i < 4; ++i) weight_[i].snap(i == 0 ? 1.f : 0.f);
        wet_.snap(1);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::uint32_t f = 0; f < frames; ++f) {
            std::array<float, 4> w{};
            for (std::size_t i = 0; i < 4; ++i) w[i] = weight_[i].next();
            const float wet = wet_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                const auto at = [&](std::size_t i) {
                    return i < inputs.size() && c < inputs[i].channels.size() ? inputs[i].channels[c][f] : 0.f;
                };
                float y = 0;
                for (std::size_t i = 0; i < 4; ++i) {
                    heard_ = heard_ || at(i) != 0;
                    if (w[i] != 0) y += at(i) * w[i];
                }
                const float a = at(0);
                outputs[0].channels[c][f] = wet == 1 ? y : a + (y - a) * wet;
            }
        }
    }
    void reset() noexcept override {
        for (auto &w : weight_) w.snap(w.target);
        wet_.snap(wet_.target);
        heard_ = false;
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "bypass") {
            if (value != 0 && value != 1) return false;
            wet_.set(value != 0 ? 0.f : 1.f, bypassFrames);
        } else if (id == "select") {
            if (value < 0 || value > 3 || std::trunc(value) != value) return false;
            // Once heard, the switch fades over the set time whatever smoothing it arrives with;
            // before (loading), at once.
            const auto frames = heard_ ? static_cast<std::uint32_t>(fadeMs_ * 0.001 * rate_) : 0u;
            // Every weight from where it is, over the same time: they keep summing to one, also
            // when the selection changes again during a fade.
            for (std::size_t i = 0; i < 4; ++i) weight_[i].restart(i == static_cast<std::size_t>(value) ? 1.f : 0.f, frames);
        } else if (id == "fade") {
            if (!inside(value, 0, 100)) return false;
            fadeMs_ = value;
        } else return false;
        return true;
    }

  private:
    std::size_t channels_;
    double rate_;
    std::array<Ramp, 4> weight_;
    Ramp wet_;
    float fadeMs_{10};
    bool heard_{};
};

// ---------------------------------------------------------------- analysis.rta (28)
class Rta final : public Processor {
  public:
    Rta(const NodeSpec &node, std::shared_ptr<SignalTap> tap) : channels_(node.channels), tap_(std::move(tap)) {}
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::size_t c = 0; c < channels_; ++c) {
            const float *x = inputs.empty() || c >= inputs[0].channels.size() ? nullptr : inputs[0].channels[c];
            if (x) std::copy_n(x, frames, outputs[0].channels[c]);
            else std::fill_n(outputs[0].channels[c], frames, 0.f);
        }
        // The output (after the in-place copy, the same samples) is what the analyser shows.
        if (tap_) tap_->write(outputs[0].channels[0], channels_ > 1 ? outputs[0].channels[1] : nullptr, frames);
    }
    void reset() noexcept override {}
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t) noexcept override {
        if (!std::isfinite(value)) return false;
        for (const auto &d : definitions_)
            if (d.id == id) return value >= d.minimum && value <= d.maximum && (!d.discrete || std::trunc(value) == value);
        return false;
    }

  private:
    std::size_t channels_;
    std::shared_ptr<SignalTap> tap_;
    const std::vector<ParameterDefinition> definitions_ = effectParameters("analysis.rta");
};

// ---------------------------------------------------------------- utility.looper (17)
// Transport (spec 17): Empty -> Record (first pass) -> Play (closes the loop at its length) /
// Stop (closes it, stopped); Play -> Overdub -> Play; Undo takes back the last finished layer;
// Stop stops playback. The buttons are parameters that act on 0 -> 1 only, and only once the
// module runs, so loading a rig or recalling a Scene never presses one. Playback level in dB;
// overdub feedback: how much of the old loop each pass keeps. Starting and stopping fade
// over looperFadeMs. At most looperMaximumFrames (30 s at 48 kHz) of loop.
//
// Undo never copies the whole loop on the audio thread: an overdub saves each sample it
// overwrites the first time (one pass), and undo puts them back a slice per block, reading
// the saved value meanwhile.
class Looper final : public Processor {
  public:
    Looper(const NodeSpec &node, const ProcessSpec &spec, std::shared_ptr<LooperStatus> status)
        : channels_(node.channels), rate_(spec.sampleRate), status_(std::move(status)),
          loop_(static_cast<std::size_t>(node.channels) * looperMaximumFrames),
          undo_(static_cast<std::size_t>(node.channels) * looperMaximumFrames) {
        level_.snap(1); gate_.snap(0); wet_.snap(1);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        running_ = true;
        for (std::uint32_t f = 0; f < frames; ++f) {
            restoreSome();
            const float gain = level_.next(), gate = gate_.next(), wet = wet_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                const float x = inputs.empty() || c >= inputs[0].channels.size() ? 0.f : inputs[0].channels[c][f];
                float played = 0;
                if (state_ == State::recording) {
                    if (length_ < looperMaximumFrames) loop_[c * looperMaximumFrames + length_] = x;
                } else if (length_ > 0 && (state_ == State::playing || state_ == State::overdub || gate > 0)) {
                    auto &cell = loop_[c * looperMaximumFrames + position_];
                    played = restoring(position_) ? undo_[c * looperMaximumFrames + position_] : cell;
                    if (state_ == State::overdub) {
                        if (layerFrames_ < length_) undo_[c * looperMaximumFrames + position_] = played; // First pass: save.
                        cell = played * feedback_ + x;
                    }
                }
                outputs[0].channels[c][f] = x + played * gain * gate * wet;
            }
            advance();
        }
        publish();
    }
    void reset() noexcept override {
        state_ = State::empty; length_ = position_ = layerFrames_ = 0; undoable_ = false; restore_ = 0; overdubWaiting_ = false;
        level_.snap(level_.target); gate_.snap(0);
        running_ = false;
        publish();
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "bypass") { // Bypassed: the input alone; the transport carries on.
            if (value != 0 && value != 1) return false;
            wet_.set(value != 0 ? 0.f : 1.f, bypassFrames);
            return true;
        }
        if (id == "level") { if (!inside(value, -60, 12)) return false; level_.set(dbToGain(value), frames); return true; }
        if (id == "feedback") { if (!inside(value, 0, 100)) return false; feedback_ = value / 100; return true; }
        for (std::size_t b = 0; b < buttons.size(); ++b)
            if (id == buttons[b]) {
                if (value != 0 && value != 1) return false;
                const bool pressed = value == 1 && !down_[b] && running_; // A rising edge while running.
                down_[b] = value == 1;
                if (pressed) press(b);
                return true;
            }
        return false;
    }

  private:
    enum class State { empty, recording, playing, overdub, stopped };
    static constexpr std::array<std::string_view, 5> buttons{"record", "play", "overdub", "undo", "stop"};
    std::uint32_t fadeFrames() const noexcept { return static_cast<std::uint32_t>(looperFadeMs * 0.001 * rate_); }
    void press(std::size_t button) noexcept {
        switch (button) {
        case 0: // Record: the first pass, from empty.
            if (state_ == State::empty) { state_ = State::recording; length_ = 0; }
            break;
        case 1: // Play: closes the first pass, or plays again.
            overdubWaiting_ = false;
            if (state_ == State::recording) close();
            else if (state_ == State::overdub) finishLayer();
            if (length_ > 0 && state_ != State::playing) { state_ = State::playing; gate_.set(1, fadeFrames()); }
            break;
        case 2: // Overdub: from playing; just after an undo, once the loop is put back.
            if (state_ == State::playing) {
                if (restore_ != 0) overdubWaiting_ = true;
                else { state_ = State::overdub; layerStart_ = position_; layerFrames_ = 0; }
            }
            break;
        case 3: // Undo: the last finished layer.
            if (undoable_ && state_ != State::overdub && state_ != State::recording) {
                undoable_ = false;
                restore_ = std::min(layerFrames_, length_);
                restoreAt_ = layerStart_;
                restored_ = 0;
            }
            break;
        case 4: // Stop: in the first pass it closes and keeps the loop.
            overdubWaiting_ = false;
            if (state_ == State::recording) close();
            else if (state_ == State::overdub) finishLayer();
            if (length_ > 0) { state_ = State::stopped; gate_.set(0, fadeFrames()); }
            break;
        }
    }
    void close() noexcept {
        length_ = std::max<std::uint32_t>(1, std::min(length_, looperMaximumFrames));
        position_ = 0;
        state_ = State::stopped;
        gate_.snap(0);
    }
    void finishLayer() noexcept {
        state_ = State::playing;
        undoable_ = layerFrames_ > 0;
    }
    bool restoring(std::uint32_t at) const noexcept {
        if (restore_ == 0) return false;
        const auto offset = (at + length_ - restoreAt_) % length_;
        return offset >= restored_ && offset < restore_;
    }
    // Puts back saved samples, a slice per frame of audio (all of them within a second).
    void restoreSome() noexcept {
        if (restore_ == 0) return;
        const auto slice = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(looperMaximumFrames / rate_) + 1);
        for (std::uint32_t k = 0; k < slice && restored_ < restore_; ++k, ++restored_) {
            const auto at = (restoreAt_ + restored_) % length_;
            for (std::size_t c = 0; c < channels_; ++c)
                loop_[c * looperMaximumFrames + at] = undo_[c * looperMaximumFrames + at];
        }
        if (restored_ >= restore_) {
            restore_ = 0;
            if (overdubWaiting_ && state_ == State::playing) { state_ = State::overdub; layerStart_ = position_; layerFrames_ = 0; }
            overdubWaiting_ = false;
        }
    }
    void advance() noexcept {
        if (state_ == State::recording) {
            if (++length_ >= looperMaximumFrames) { close(); state_ = State::playing; gate_.set(1, fadeFrames()); } // Full: plays.
            return;
        }
        if (length_ == 0) return;
        if (state_ == State::overdub) ++layerFrames_;
        if (state_ != State::stopped || gate_.moving()) position_ = (position_ + 1) % length_;
    }
    void publish() noexcept {
        if (!status_) return;
        status_->state.store(static_cast<int>(state_), std::memory_order_relaxed);
        status_->length.store(length_, std::memory_order_relaxed);
        status_->position.store(position_, std::memory_order_relaxed);
        status_->undoable.store(undoable_, std::memory_order_relaxed);
    }
    std::size_t channels_;
    double rate_;
    std::shared_ptr<LooperStatus> status_;
    std::vector<float> loop_, undo_;
    State state_{State::empty};
    std::uint32_t length_{}, position_{}, layerStart_{}, layerFrames_{}, restore_{}, restoreAt_{}, restored_{};
    bool undoable_{}, running_{}, overdubWaiting_{};
    std::array<bool, 5> down_{};
    float feedback_{1};
    Ramp level_, gate_, wet_;
};

// ---------------------------------------------------------------- routing.send / routing.return (34)
// Send: passes its signal on unchanged and copies it, at its send level, onto the internal bus
// of its pair (A-D). Return: its own signal at the through level plus that bus at the return
// level (silent at first: raise it slowly when building a feedback loop), heard
// internalBusDelayFrames later. The bus is limited to +-busLimit, so a loop with gain above
// one stays finite. For parallel wet paths draw cables (summed at once); Send / Return is for
// feedback loops, where the delay is part of the echo spacing.
inline constexpr float busLimit = 4;
class Send final : public Processor, public InternalBusUser {
  public:
    Send(const NodeSpec &node, const ProcessSpec &) : channels_(node.channels) { level_.snap(1); wet_.snap(1); }
    void attachBuses(InternalBuses &buses) noexcept override { buses_ = &buses; }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::uint32_t f = 0; f < frames; ++f) {
            const auto at = [&](std::size_t c) { return inputs.empty() || c >= inputs[0].channels.size() ? 0.f : inputs[0].channels[c][f]; };
            const float l = at(0), r = channels_ > 1 ? at(1) : l, gain = level_.next() * wet_.next();
            // A new pair: the old bus fades out as the new one fades in.
            const float t = fade_ ? 1 - static_cast<float>(fade_) / internalBusPairFadeFrames : 1;
            if (fade_) --fade_;
            if (buses_ && gain != 0) {
                buses_->add(pair_, time_ + f + internalBusDelayFrames, l * gain * t, r * gain * t);
                if (t < 1) buses_->add(from_, time_ + f + internalBusDelayFrames, l * gain * (1 - t), r * gain * (1 - t));
            }
            outputs[0].channels[0][f] = l;
            if (channels_ > 1) outputs[0].channels[1][f] = r;
        }
        time_ += frames;
    }
    void reset() noexcept override { time_ = 0; fade_ = 0; level_.snap(level_.target); wet_.snap(wet_.target); }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "bypass") { if (value != 0 && value != 1) return false; wet_.set(value != 0 ? 0.f : 1.f, bypassFrames); return true; } // Sends nothing.
        if (id == "pair") return choosePair(value);
        if (id == "level") { if (!inside(value, sendMuteDb, 0)) return false; level_.set(value <= sendMuteDb ? 0.f : dbToGain(value), frames); return true; }
        return false;
    }

  private:
    // Once running, a change of pair crossfades (a switch arrives with no smoothing).
    bool choosePair(float value) noexcept {
        if (value < 0 || value > 3 || std::trunc(value) != value) return false;
        const auto pair = static_cast<std::size_t>(value);
        if (pair != pair_) {
            from_ = pair_;
            fade_ = time_ ? internalBusPairFadeFrames : 0;
            pair_ = pair;
        }
        return true;
    }
    std::size_t channels_, pair_{}, from_{};
    std::uint32_t fade_{};
    InternalBuses *buses_{};
    std::uint64_t time_{};
    Ramp level_, wet_;
};
class Return final : public Processor, public InternalBusUser {
  public:
    Return(const NodeSpec &node, const ProcessSpec &) : channels_(node.channels) { level_.snap(0); through_.snap(1); wet_.snap(1); }
    void attachBuses(InternalBuses &buses) noexcept override { buses_ = &buses; }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::uint32_t f = 0; f < frames; ++f) {
            auto [bl, br] = buses_ ? buses_->at(pair_, time_ + f) : std::pair{0.f, 0.f};
            if (fade_) { // A new pair: from the old bus to the new one.
                const float t = 1 - static_cast<float>(fade_--) / internalBusPairFadeFrames;
                const auto [ol, orr] = buses_ ? buses_->at(from_, time_ + f) : std::pair{0.f, 0.f};
                bl = ol + (bl - ol) * t;
                br = orr + (br - orr) * t;
            }
            if (channels_ == 1) bl = .5f * (bl + br); // A stereo send into a mono return: both sides.
            const float gain = level_.next(), through = through_.next(), wet = wet_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                const float x = inputs.empty() || c >= inputs[0].channels.size() ? 0.f : inputs[0].channels[c][f];
                const float bus = std::clamp(c == 0 ? bl : br, -busLimit, busLimit);
                const float y = x * through + bus * gain;
                outputs[0].channels[c][f] = wet == 1 ? y : x + (y - x) * wet; // Bypassed: its own input.
            }
        }
        time_ += frames;
    }
    void reset() noexcept override { time_ = 0; fade_ = 0; level_.snap(level_.target); through_.snap(through_.target); wet_.snap(wet_.target); }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "pair") {
            if (value < 0 || value > 3 || std::trunc(value) != value) return false;
            const auto pair = static_cast<std::size_t>(value);
            if (pair != pair_) { from_ = pair_; fade_ = time_ ? internalBusPairFadeFrames : 0; pair_ = pair; }
            return true;
        }
        if (id == "bypass") { if (value != 0 && value != 1) return false; wet_.set(value != 0 ? 0.f : 1.f, bypassFrames); return true; }
        const auto gain = [&] { return value <= sendMuteDb ? 0.f : dbToGain(value); };
        if (id == "level") { if (!inside(value, sendMuteDb, 0)) return false; level_.set(gain(), frames); return true; }
        if (id == "through") { if (!inside(value, sendMuteDb, 0)) return false; through_.set(gain(), frames); return true; }
        return false;
    }

  private:
    std::size_t channels_, pair_{}, from_{};
    std::uint32_t fade_{};
    InternalBuses *buses_{};
    std::uint64_t time_{};
    Ramp level_, through_, wet_;
};

// Two read heads, half a window apart, crossfaded (sin^2 windows summing to one), like
// PitchShifter; the window follows the input's period, so the heads are a whole number of
// periods apart and add in phase (a fixed window makes a periodic tone flutter, and a low note
// comes out at the wrong pitch). Both heads share the window, which glides to a new length over
// syncShiftGlideFrames, so they stay aligned however slowly they turn (a small detune); while it
// glides the heavier head's delay holds still.
struct SyncShifter {
    std::vector<float> data;
    std::size_t at{};
    double phase{}, window{}, target{}, step{};
    std::uint32_t remaining{};
    explicit SyncShifter(std::size_t capacity, double initial) : data(std::max<std::size_t>(capacity, 8)) {
        window = target = std::min(initial, static_cast<double>(data.size() - 4));
    }
    // A window of a whole number of periods twice over, near the nominal length.
    void follow(double period, double nominal) noexcept {
        if (!(period > 1)) return;
        const double half = std::max(1.0, std::round(nominal / (2 * period)));
        const double next = std::clamp(2 * half * period + 3, 16.0, static_cast<double>(data.size() - 4));
        if (std::abs(next - target) < .01) return;
        target = next;
        remaining = syncShiftGlideFrames;
        step = (target - window) / remaining;
    }
    float tick(float x, double ratio) noexcept {
        data[at] = x;
        if (remaining) {
            // The heavier head's delay is kept as the window moves (a delay that drifts is a
            // pitch error); the lighter head takes the change in their distance.
            const double next = --remaining == 0 ? target : window + step;
            const bool first = std::sin(std::numbers::pi * phase) >= std::abs(std::cos(std::numbers::pi * phase));
            double heavy = first ? phase : phase + .5;
            heavy -= std::floor(heavy);
            heavy *= (window - 3) / (next - 3);
            phase = first ? heavy : heavy - .5;
            phase -= std::floor(phase);
            window = next;
        }
        phase += (1.0 - ratio) / window;
        phase -= std::floor(phase);
        float y = 0;
        for (std::size_t h = 0; h < 2; ++h) {
            double p = phase + .5 * static_cast<double>(h);
            p -= std::floor(p);
            const double back = 1 + p * (window - 3);
            const auto whole = static_cast<std::size_t>(back);
            const double frac = back - static_cast<double>(whole);
            const auto index = [&](std::size_t b) { return (at + data.size() - b) % data.size(); };
            const double s = data[index(whole)] + (data[index(whole + 1)] - data[index(whole)]) * frac;
            const double w = std::sin(std::numbers::pi * p);
            y += static_cast<float>(s * w * w);
        }
        if (++at == data.size()) at = 0;
        return y;
    }
    void clear() noexcept { std::fill(data.begin(), data.end(), 0.f); at = 0; phase = 0; window = target; remaining = 0; }
};
// ---------------------------------------------------------------- pitch.shifter (26)
// Fixed: the semitones and cents; Detune: the cents alone (thickening); Harmony: from the note
// detected (the input summed to one channel) to the scale degree "interval" steps away in
// "key" major or natural minor, plus the cents. A note outside the scale keeps its offset from
// the scale note below it. With no note detected, the last interval stays. The shift glides
// over pitchShiftGlideMs on a log scale, so mode, semitone and interval changes do not click.
// Dry (1 - mix) plus the shifted signal (mix).
class PitchShift final : public Effect {
  public:
    PitchShift(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate),
          shifters_{SyncShifter(2 * window(spec.sampleRate), static_cast<double>(window(spec.sampleRate))),
                    SyncShifter(2 * window(spec.sampleRate), static_cast<double>(window(spec.sampleRate)))} {
        tracker_.prepare(spec.sampleRate);
        shift_.snap(0); mix_.snap(.5f); engaged_.snap(0);
    }

  private:
    static std::size_t window(double rate) noexcept { return static_cast<std::size_t>(pitchShiftWindowMs * 0.001 * rate); }
    // Semitones from the detected note to its harmony note.
    double harmonySemitones(double hz) const noexcept {
        static constexpr std::array<std::array<int, 7>, 2> scales{{{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}}};
        const auto &scale = scales[static_cast<std::size_t>(scale_)];
        const int note = static_cast<int>(std::lround(12 * std::log2(hz / 440.0) + 69)); // MIDI.
        const int relative = ((note - key_) % 12 + 12) % 12;
        int degree = 0;
        for (int d = 0; d < 7; ++d) if (scale[static_cast<std::size_t>(d)] <= relative) degree = d;
        // A note outside the scale (relative above its scale note) moves with it: same distance.
        const int target = degree + interval_;
        const int octave = static_cast<int>(std::floor(target / 7.0));
        const int wrapped = target - 7 * octave;
        const int from = scale[static_cast<std::size_t>(degree)];
        const int to = scale[static_cast<std::size_t>(wrapped)] + 12 * octave;
        return to - from;
    }
    double targetSemitones() const noexcept {
        if (mode_ == 1) return cents_ / 100.0;
        if (mode_ == 2) return harmony_ + cents_ / 100.0;
        return semitones_ + cents_ / 100.0;
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            float sum = 0;
            for (std::size_t c = 0; c < channels_; ++c) sum += in[c][f];
            heard_ = heard_ || sum != 0;
            // The tracker always runs: its period sets the shifter's window in every mode.
            tracker_.push(sum / static_cast<float>(channels_));
            if (tracker_.heard() && tracker_.hz() > 0) {
                if (++follow_ >= realtimePitchHop) { // At the tracker's pace.
                    follow_ = 0;
                    for (auto &s : shifters_) s.follow(rate_ / tracker_.hz(), static_cast<double>(window(rate_)));
                }
                if (mode_ == 2) {
                    harmonyFresh_ = true;
                    const double now = harmonySemitones(tracker_.hz());
                    if (now != harmony_) { harmony_ = now; retarget(); }
                }
            }
            const float semitones = shift_.next();
            const float mix = mix_.next();
            // No shift: the input itself (a shifter at ratio one would still delay it, and the
            // mix with the dry sound would comb); a shift fades the shifted sound in from it.
            const float engaged = engaged_.next();
            const double ratio = std::exp2(semitones / 12.0);
            for (std::size_t c = 0; c < channels_; ++c) {
                const float wet = shifters_[c].tick(in[c][f], ratio);
                const float shifted = in[c][f] * (1 - mix) + wet * mix;
                out[c][f] = engaged == 0 ? in[c][f] : in[c][f] + (shifted - in[c][f]) * engaged;
            }
        }
    }
    void retarget() noexcept {
        const auto frames = heard_ ? static_cast<std::uint32_t>(pitchShiftGlideMs * 0.001 * rate_) : 0u;
        const auto target = static_cast<float>(targetSemitones());
        shift_.set(target, frames);
        engaged_.set(target != 0 ? 1.f : 0.f, frames);
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        const auto whole = [&](float low, float high) { return inside(value, low, high) && std::trunc(value) == value; };
        if (id == "mode") {
            if (!whole(0, 2)) return false;
            // Into Harmony: the interval waits for a note heard in this mode (unison until then).
            if (value == 2 && mode_ != 2) { harmony_ = 0; harmonyFresh_ = false; }
            mode_ = static_cast<int>(value);
        }
        else if (id == "semitones") { if (!whole(-24, 24)) return false; semitones_ = static_cast<int>(value); }
        else if (id == "cents") { if (!inside(value, -100, 100)) return false; cents_ = value; }
        else if (id == "key") { if (!whole(0, 11)) return false; key_ = static_cast<int>(value); }
        else if (id == "scale") { if (!whole(0, 1)) return false; scale_ = static_cast<int>(value); }
        else if (id == "interval") { if (!whole(-6, 6)) return false; interval_ = static_cast<int>(value); }
        else if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        else return false;
        if (mode_ == 2 && harmonyFresh_ && tracker_.hz() > 0) harmony_ = harmonySemitones(tracker_.hz());
        retarget();
        return true;
    }
    void clear() noexcept override {
        for (auto &s : shifters_) s.clear();
        tracker_.clear();
        shift_.snap(shift_.target); mix_.snap(mix_.target); engaged_.snap(engaged_.target);
        heard_ = false;
    }
    double rate_;
    std::array<SyncShifter, 2> shifters_;
    RealtimePitchTracker tracker_;
    Ramp shift_, mix_, engaged_;
    int mode_{}, semitones_{}, key_{}, scale_{}, interval_{2};
    float cents_{};
    double harmony_{};
    std::uint32_t follow_{};
    bool heard_{}, harmonyFresh_{};
};

// ---------------------------------------------------------------- pitch.synth (35)
// synthVoices oscillators (sine, triangle, saw, square; saw and square band-limited with
// PolyBLEP) at the pitch the realtime tracker detects (Track) or at a fixed base (Fixed), each
// at its interval and level. Their loudness follows the input's: it rises at the attack time
// and falls at the release time, and falls (release) when the input is quiet, or in Track
// mode when no note is detected (the last pitch is held). Pitch changes glide over
// synthGlideMs on a log scale, phase continuous. Dry (1 - mix) plus the voices (mix).
class Synth final : public Effect {
  public:
    Synth(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate), waveFade_(std::max<std::uint32_t>(1, static_cast<std::uint32_t>(synthWaveFadeMs * 0.001 * spec.sampleRate))) {
        tracker_.prepare(spec.sampleRate);
        pitch_.snap(std::log2(110.f));
        mix_.snap(.5f);
        for (std::size_t v = 0; v < synthVoices; ++v) { voices_[v].level.snap(v == 0 ? dbToGain(-6) : 0.f); voices_[v].wave = 2; }
        setTimes();
    }

  private:
    struct Voice {
        int wave{2}, interval{}, previous{2};
        std::uint32_t fade{}; // A new waveform crossfades from the previous one.
        Ramp level;
        double phase{};
    };
    static double blep(double t, double dt) noexcept { // PolyBLEP residual at phase t (0..1).
        if (t < dt) { t /= dt; return t + t - t * t - 1; }
        if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
        return 0;
    }
    static float oscillator(int wave, double phase, double dt) noexcept {
        switch (wave) {
        case 0: return static_cast<float>(std::sin(2 * std::numbers::pi * phase));
        case 1: return static_cast<float>(phase < .5 ? 4 * phase - 1 : 3 - 4 * phase);
        case 2: return static_cast<float>(2 * phase - 1 - blep(phase, dt));
        default: {
            double y = phase < .5 ? 1 : -1;
            y += blep(phase, dt);
            double shifted = phase + .5; shifted -= std::floor(shifted);
            y -= blep(shifted, dt);
            return static_cast<float>(y);
        }
        }
    }
    void setTimes() noexcept {
        attack_ = static_cast<float>(1 - std::exp(-1.0 / (attackMs_ * 0.001 * rate_)));
        release_ = static_cast<float>(1 - std::exp(-1.0 / (releaseMs_ * 0.001 * rate_)));
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        // The input's level falls no slower than the release, so a short release is short.
        const float follow = static_cast<float>(1 - std::exp(-1.0 / (std::min<double>(synthFollowMs, releaseMs_) * 0.001 * rate_)));
        for (std::uint32_t f = 0; f < frames; ++f) {
            float sum = 0, magnitude = 0;
            for (std::size_t c = 0; c < channels_; ++c) { sum += in[c][f]; magnitude = std::max(magnitude, std::abs(in[c][f])); }
            sum /= static_cast<float>(channels_);
            if (fixed_) pitch_.set(std::log2(fixedHz_), 0);
            else {
                tracker_.push(sum);
                if (tracker_.heard() && tracker_.hz() > 0)
                    pitch_.set(static_cast<float>(std::log2(tracker_.hz())), static_cast<std::uint32_t>(synthGlideMs * 0.001 * rate_));
            }
            // The input's level (peak, falling over synthFollowMs).
            input_ = magnitude > input_ ? magnitude : input_ + (magnitude - input_) * follow;
            const bool sounding = input_ > synthGateLevel && (fixed_ || tracker_.heard());
            const float target = sounding ? input_ : 0.f;
            envelope_ += (target - envelope_) * (target > envelope_ ? attack_ : release_);
            if (envelope_ < 1e-12f) envelope_ = 0;
            const double base = std::exp2(static_cast<double>(pitch_.next()));
            float wet = 0;
            for (auto &voice : voices_) {
                const float level = voice.level.next();
                const double hz = std::min(base * std::exp2(voice.interval / 12.0), rate_ * .45);
                const double dt = hz / rate_;
                if (level != 0) {
                    float y = oscillator(voice.wave, voice.phase, dt);
                    if (voice.fade) {
                        const float t = 1 - static_cast<float>(voice.fade--) / static_cast<float>(waveFade_);
                        y = oscillator(voice.previous, voice.phase, dt) * (1 - t) + y * t;
                    }
                    wet += y * level;
                }
                voice.phase += dt;
                voice.phase -= std::floor(voice.phase);
            }
            wet *= envelope_;
            const float mix = mix_.next();
            for (std::size_t c = 0; c < channels_; ++c) out[c][f] = in[c][f] * (1 - mix) + wet * mix;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        const auto whole = [&](float low, float high) { return inside(value, low, high) && std::trunc(value) == value; };
        if (id == "source") {
            if (!whole(0, 1)) return false;
            if (fixed_ && value == 0) tracker_.clear(); // Back to tracking: no stale pitch.
            fixed_ = value == 1;
            return true;
        }
        if (id == "fixed_hz") { if (!inside(value, 30, 2000)) return false; fixedHz_ = value; return true; }
        if (id == "attack") { if (!inside(value, 1, 500)) return false; attackMs_ = value; setTimes(); return true; }
        if (id == "release") { if (!inside(value, 5, 2000)) return false; releaseMs_ = value; setTimes(); return true; }
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        if (id.size() > 3 && id[0] == 'v' && id[1] >= '1' && id[1] < '1' + static_cast<int>(synthVoices) && id[2] == '_') {
            auto &voice = voices_[static_cast<std::size_t>(id[1] - '1')];
            const auto name = id.substr(3);
            if (name == "wave") {
                if (!whole(0, 3)) return false;
                if (static_cast<int>(value) != voice.wave) { voice.previous = voice.wave; voice.fade = waveFade_; }
                voice.wave = static_cast<int>(value);
            }
            else if (name == "interval") { if (!whole(-24, 24)) return false; voice.interval = static_cast<int>(value); }
            else if (name == "level") { if (!inside(value, synthMuteDb, 0)) return false; voice.level.set(value <= synthMuteDb ? 0.f : dbToGain(value), frames); }
            else return false;
            return true;
        }
        return false;
    }
    void clear() noexcept override {
        tracker_.clear();
        pitch_.snap(pitch_.target); mix_.snap(mix_.target);
        for (auto &v : voices_) { v.level.snap(v.level.target); v.phase = 0; }
        input_ = envelope_ = 0;
    }
    double rate_;
    std::uint32_t waveFade_;
    RealtimePitchTracker tracker_;
    Ramp pitch_, mix_; // pitch: log2 Hz.
    std::array<Voice, synthVoices> voices_;
    bool fixed_{};
    float fixedHz_{110}, attackMs_{10}, releaseMs_{120}, attack_{}, release_{}, input_{}, envelope_{};
};

// ---------------------------------------------------------------- pitch.vocoder (39)
// Two inputs: "in" the carrier (first: bypassed, it is passed on), "mod" the modulator (drawn
// to it, e.g. from IN2; with no cable it is silent and so is the wet sound). 8, 16 or 24 bands
// on a log scale from vocoderLowHz to vocoderHighHz, each a 4th-order band pass on both; the
// modulator band's envelope (rising in vocoderAttackMs, falling at the release) sets the
// carrier band's level. A change of band count crossfades between two banks. Carrier and
// modulator have input trims; dry (the carrier, 1 - mix) plus the vocoded sound (mix).
class Vocoder final : public Processor {
  public:
    Vocoder(const NodeSpec &node, const ProcessSpec &spec) : channels_(node.channels), rate_(spec.sampleRate) {
        carrierTrim_.snap(1); modTrim_.snap(1); mix_.snap(1); wet_.snap(1);
        for (auto &w : bankWeight_) w.snap(0);
        bankWeight_[0].snap(1);
        design(banks_[0], 16);
        design(banks_[1], 16);
        setRelease();
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        const float attack = static_cast<float>(1 - std::exp(-1.0 / (vocoderAttackMs * 0.001 * rate_)));
        for (std::uint32_t f = 0; f < frames; ++f) {
            const auto sample = [&](std::size_t port, std::size_t c) {
                return port < inputs.size() && c < inputs[port].channels.size() ? inputs[port].channels[c][f] : 0.f;
            };
            // A queued band count, once the fade before it is over.
            if (pending_ && !bankWeight_[0].moving() && !bankWeight_[1].moving()) { const auto count = pending_; pending_ = 0; startBands(count); }
            // The modulator's channels each give a level per band (the larger is used), so a
            // stereo modulator out of phase does not cancel.
            const std::size_t modChannels = std::min<std::size_t>(inputs.size() > 1 ? inputs[1].channels.size() : 0, 2);
            const float modTrim = modTrim_.next();
            std::array<float, 2> m{};
            for (std::size_t c = 0; c < modChannels; ++c) m[c] = sample(1, c) * modTrim;
            const float carrierTrim = carrierTrim_.next(), mix = mix_.next(), wet = wet_.next();
            const std::array<float, 2> weight{bankWeight_[0].next(), bankWeight_[1].next()};
            std::array<float, 2> vocoded{};
            for (std::size_t b = 0; b < 2; ++b) {
                if (weight[b] == 0) continue;
                auto &bank = banks_[b];
                for (std::size_t k = 0; k < bank.count; ++k) {
                    auto &band = bank.bands[k];
                    float level = 0;
                    for (std::size_t c = 0; c < modChannels; ++c) level = std::max(level, std::abs(band.mod2.tick(band.mod1.tick(m[c], c), c)));
                    band.envelope += (level - band.envelope) * (level > band.envelope ? attack : release_);
                    if (band.envelope < 1e-20f) band.envelope = 0;
                    for (std::size_t c = 0; c < channels_; ++c) {
                        const float x = sample(0, c) * carrierTrim;
                        vocoded[c] += band.car2.tick(band.car1.tick(x, c), c) * band.envelope * bank.gain * weight[b];
                    }
                }
            }
            for (std::size_t c = 0; c < channels_; ++c) {
                const float carrier = sample(0, c);
                const float y = carrier * carrierTrim * (1 - mix) + vocoded[c] * mix;
                outputs[0].channels[c][f] = wet == 1 ? y : carrier + (y - carrier) * wet;
            }
        }
    }
    void reset() noexcept override {
        for (auto &bank : banks_)
            for (auto &band : bank.bands) { band.car1.clear(); band.car2.clear(); band.mod1.clear(); band.mod2.clear(); band.envelope = 0; }
        for (auto *r : {&carrierTrim_, &modTrim_, &mix_, &wet_, &bankWeight_[0], &bankWeight_[1]}) r->snap(r->target);
        if (pending_) { const auto count = pending_; pending_ = 0; startBands(count); bankWeight_[0].snap(bankWeight_[0].target); bankWeight_[1].snap(bankWeight_[1].target); }
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "bypass") { if (value != 0 && value != 1) return false; wet_.set(value != 0 ? 0.f : 1.f, bypassFrames); return true; }
        if (id == "carrier_trim" || id == "mod_trim") {
            if (!inside(value, -24, 24)) return false;
            (id == "carrier_trim" ? carrierTrim_ : modTrim_).set(dbToGain(value), frames);
            return true;
        }
        if (id == "release") { if (!inside(value, 10, 500)) return false; releaseMs_ = value; setRelease(); return true; }
        if (id == "mix") { if (!inside(value, 0, 100)) return false; mix_.set(value / 100, frames); return true; }
        if (id == "bands") {
            if (value != 0 && value != 1 && value != 2) return false;
            const std::size_t count = std::array<std::size_t, 3>{8, 16, 24}[static_cast<std::size_t>(value)];
            const std::size_t now = bankWeight_[0].target == 1 ? 0 : 1, other = 1 - now;
            const bool fading = bankWeight_[0].moving() || bankWeight_[1].moving();
            if (!fading) { pending_ = 0; if (banks_[now].count != count) startBands(count); return true; }
            // During a fade: back to the bank fading out if it has that count (the fade turns
            // round from where it is); otherwise the count waits for this fade to end.
            if (banks_[other].count == count) {
                pending_ = 0;
                const auto fade = static_cast<std::uint32_t>(vocoderBandFadeMs * 0.001 * rate_);
                bankWeight_[other].set(1, fade);
                bankWeight_[now].set(0, fade);
            } else pending_ = banks_[now].count == count ? 0 : count;
            return true;
        }
        return false;
    }

  private:
    struct Band {
        Biquad car1, car2, mod1, mod2;
        float envelope{};
    };
    struct Bank {
        std::size_t count{};
        float gain{1};
        std::array<Band, 24> bands{};
    };
    void design(Bank &bank, std::size_t count) noexcept {
        bank.count = count;
        const double ratio = std::pow(vocoderHighHz / vocoderLowHz, 1.0 / static_cast<double>(count - 1));
        const double q = std::sqrt(ratio) / (ratio - 1); // Bands meeting at their edges.
        for (std::size_t k = 0; k < count; ++k) {
            const double hz = std::min(vocoderLowHz * std::pow(ratio, static_cast<double>(k)), rate_ * 0.45);
            auto &band = bank.bands[k];
            for (auto *b : {&band.car1, &band.car2, &band.mod1, &band.mod2}) b->bandpass(rate_, hz, q);
        }
        // A broad carrier and a broad modulator (noise) come out about at the carrier's level
        // whatever the count (measured: vocoder_wet_level_by_band_count).
        bank.gain = static_cast<float>(vocoderGain8 * std::pow(static_cast<double>(count) / 8, vocoderGainSlope));
    }
    // The other bank takes the new count, from silence, and fades in as this one fades out.
    void startBands(std::size_t count) noexcept {
        const std::size_t now = bankWeight_[0].target == 1 ? 0 : 1, next = 1 - now;
        design(banks_[next], count);
        for (auto &band : banks_[next].bands) { band.car1.clear(); band.car2.clear(); band.mod1.clear(); band.mod2.clear(); band.envelope = 0; }
        const auto fade = static_cast<std::uint32_t>(vocoderBandFadeMs * 0.001 * rate_);
        bankWeight_[next].set(1, fade);
        bankWeight_[now].set(0, fade);
    }
    void setRelease() noexcept { release_ = static_cast<float>(1 - std::exp(-1.0 / (releaseMs_ * 0.001 * rate_))); }
    std::size_t channels_;
    double rate_;
    std::array<Bank, 2> banks_;
    std::array<Ramp, 2> bankWeight_;
    Ramp carrierTrim_, modTrim_, mix_, wet_;
    float releaseMs_{80}, release_{};
    std::size_t pending_{}; // A band count waiting for the fade in progress (0: none).
};

// ---------------------------------------------------------------- eq.tonematch (37)
// Inputs "in" (local, the sound corrected: first, so bypassed or removed it is what passes)
// and "ref" (the reference, drawn to it). Capture Ref / Capture Local (buttons) start or stop
// adding up that side's energy per band (one-third-octave band passes on the side summed to
// one channel), published for the processor, which makes the curve (toneMatchCurve) and
// stores it in the curve parameters. The curve, within the limit and times the amount, is
// applied to "in" by 31 peaking bands (a band at 0 dB is skipped, so a flat curve is exact).
class ToneMatch final : public Processor {
  public:
    ToneMatch(const NodeSpec &node, const ProcessSpec &spec, std::shared_ptr<ToneMatchStatus> status)
        : channels_(node.channels), rate_(spec.sampleRate), status_(std::move(status)) {
        for (std::size_t k = 0; k < toneMatchBands; ++k) {
            gain_[k].snap(0);
            used_[k] = toneMatchCentresHz[k] < rate_ * 0.45;
            if (used_[k]) for (auto *b : {&refA_[k], &refB_[k], &localA_[k], &localB_[k]}) b->bandpass(rate_, toneMatchCentresHz[k], toneMatchQ);
        }
        wet_.snap(1);
        // A module rebuilt by an edit goes on from the captures on its status, read when it first
        // runs (the module it replaces has stopped by then). The processor gives a new module a
        // new status when its captures should not go on (another document, a removed module).
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs, std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        if (!started_) {
            started_ = true;
            if (status_) {
                for (std::size_t k = 0; k < toneMatchBands; ++k) {
                    sums_[0][k] = status_->reference[k].load(std::memory_order_relaxed);
                    sums_[1][k] = status_->local[k].load(std::memory_order_relaxed);
                }
                frames_ = {status_->referenceFrames.load(std::memory_order_relaxed), status_->localFrames.load(std::memory_order_relaxed)};
                capturing_ = {status_->capturingReference.load(std::memory_order_relaxed), status_->capturingLocal.load(std::memory_order_relaxed)};
            }
        }
        running_ = true;
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (clock_++ % 16 == 0)
                for (std::size_t k = 0; k < toneMatchBands; ++k)
                    if (gain_[k].moving()) { gain_[k].advance(16); eq_[k].peaking(rate_, toneMatchCentresHz[k], toneMatchQ, gain_[k].current); }
            // Each side's energy per band is the mean over its channels (a stereo side out of
            // phase does not cancel).
            for (std::size_t side = 0; side < 2; ++side) {
                if (!capturing_[side]) continue;
                const std::size_t port = side == 0 ? 1 : 0; // Reference, local.
                const std::size_t count = port < inputs.size() ? std::min<std::size_t>(inputs[port].channels.size(), 2) : 0;
                auto &a = side == 0 ? refA_ : localA_;
                auto &b = side == 0 ? refB_ : localB_;
                for (std::size_t c = 0; c < count; ++c) {
                    const float x = inputs[port].channels[c][f];
                    for (std::size_t k = 0; k < toneMatchBands; ++k)
                        if (used_[k]) { const float y = b[k].tick(a[k].tick(x, c), c); sums_[side][k] += static_cast<double>(y) * y / static_cast<double>(count); }
                }
                ++frames_[side];
            }
            const float wet = wet_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                const float x = inputs.empty() || c >= inputs[0].channels.size() ? 0.f : inputs[0].channels[c][f];
                float y = x;
                for (std::size_t k = 0; k < toneMatchBands; ++k)
                    if (active_[k]) y = eq_[k].tick(y, c);
                outputs[0].channels[c][f] = wet == 1 ? y : x + (y - x) * wet;
            }
        }
        publish();
    }
    void reset() noexcept override {
        for (std::size_t k = 0; k < toneMatchBands; ++k) {
            gain_[k].snap(gain_[k].target);
            eq_[k].peaking(rate_, toneMatchCentresHz[k], toneMatchQ, gain_[k].current);
            for (auto *b : {&eq_[k], &refA_[k], &refB_[k], &localA_[k], &localB_[k]}) b->clear();
            active_[k] = used_[k] && gain_[k].target != 0;
        }
        wet_.snap(wet_.target);
        running_ = false;
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "bypass") { if (value != 0 && value != 1) return false; wet_.set(value != 0 ? 0.f : 1.f, bypassFrames); return true; }
        if (id == "capture_ref" || id == "capture_local") {
            if (value != 0 && value != 1) return false;
            const std::size_t side = id == "capture_ref" ? 0 : 1;
            const bool pressed = value == 1 && !down_[side] && running_;
            down_[side] = value == 1;
            if (pressed) {
                capturing_[side] = !capturing_[side];
                if (capturing_[side]) { sums_[side] = {}; frames_[side] = 0; } // A new capture of that side.
            }
            return true;
        }
        if (id == "smoothing") return value == 0 || value == 1; // Used when the curve is made.
        if (id == "limit") { if (!inside(value, 0, 18)) return false; limit_ = value; retarget(frames); return true; }
        if (id == "amount") { if (!inside(value, 0, 100)) return false; amount_ = value / 100; retarget(frames); return true; }
        if (id.size() > 2 && id[0] == 'c' && id[1] == '_') {
            int k = -1;
            const auto digits = id.substr(2);
            if (std::from_chars(digits.data(), digits.data() + digits.size(), k).ec != std::errc{} || k < 0 ||
                k >= static_cast<int>(toneMatchBands) || !inside(value, -18, 18))
                return false;
            curve_[static_cast<std::size_t>(k)] = value;
            retarget(frames);
            return true;
        }
        return false;
    }

  private:
    void retarget(std::uint32_t frames) noexcept {
        for (std::size_t k = 0; k < toneMatchBands; ++k) {
            const float g = std::clamp(curve_[k], -limit_, limit_) * amount_;
            if (g == gain_[k].target) continue;
            if (!running_) { // Loading: at once.
                gain_[k].snap(g);
                eq_[k].peaking(rate_, toneMatchCentresHz[k], toneMatchQ, g);
                if (g == 0) eq_[k].clear();
                active_[k] = used_[k] && g != 0;
            } else {
                // Playing: a glide, and a band once used keeps running (back at 0 dB it is the
                // input, its filter's ring is not cut off).
                gain_[k].set(g, std::max(frames, static_cast<std::uint32_t>(toneMatchGlideMs * 0.001 * rate_)));
                active_[k] = active_[k] || used_[k];
            }
        }
    }
    void publish() noexcept {
        if (!status_) return;
        for (std::size_t side = 0; side < 2; ++side) {
            auto &sums = side == 0 ? status_->reference : status_->local;
            for (std::size_t k = 0; k < toneMatchBands; ++k) sums[k].store(sums_[side][k], std::memory_order_relaxed);
            (side == 0 ? status_->referenceFrames : status_->localFrames).store(frames_[side], std::memory_order_relaxed);
            (side == 0 ? status_->capturingReference : status_->capturingLocal).store(capturing_[side], std::memory_order_relaxed);
        }
    }
    std::size_t channels_;
    double rate_;
    std::shared_ptr<ToneMatchStatus> status_;
    std::array<Biquad, toneMatchBands> eq_{}, refA_{}, refB_{}, localA_{}, localB_{};
    std::array<Ramp, toneMatchBands> gain_{};
    std::array<bool, toneMatchBands> used_{}, active_{};
    std::array<float, toneMatchBands> curve_{};
    std::array<std::array<double, toneMatchBands>, 2> sums_{};
    std::array<std::uint64_t, 2> frames_{};
    std::array<bool, 2> capturing_{}, down_{};
    float limit_{6}, amount_{1};
    Ramp wet_;
    std::uint32_t clock_{};
    bool running_{}, started_{};
};

// ---------------------------------------------------------------- head.* (02 Amp)
// A tube-style amplifier head of one structure, voiced by a HeadModel (head_models.hpp):
// input trim -> Bright shelf -> the model's fixed low and bright shelves -> preamp stages
// (asymmetric tanh, coupling high-pass and a top low-pass between stages, at 4x the rate) ->
// tone stack (Bass low shelf, Mid peak, Treble high shelf; after the preamp, after its first
// stage at 4x, or before it, as the model says) -> the model's fixed mid peak -> power stage (4x; Master drive, Bias offset, Sag supply droop, Negative
// feedback lowering the drive and deepening Presence / Depth) -> speaker load curve -> Level.
// With the power stage off the preamp is heard directly (Master, Presence, Depth, feedback,
// Bias, Sag and Speaker do nothing); switching crossfades. The model's fixed stages at 0 dB
// are skipped, so the three original heads are unchanged sample for sample.
class Head final : public Effect {
  public:
    Head(const NodeSpec &node, const ProcessSpec &spec, const HeadModel &model)
        : Effect(node, spec), rate_(spec.sampleRate), model_(model), style_(headStyles[model.voice]),
          toneAt_(model.tone == 1 && headStyles[model.voice].stages < 2 ? 0 : model.tone) {
        constexpr std::array<double, 4> q{0.50979558, 0.60134489, 0.89997622, 2.56291545};
        const double fast = rate_ * headOversampling, cutoff = std::min(20000.0, rate_ * 0.45);
        for (std::size_t k = 0; k < q.size(); ++k) {
            upPre_[k].lowpass(fast, cutoff, q[k]);
            downPre_[k] = upPre_[k]; upPower_[k] = upPre_[k]; downPower_[k] = upPre_[k];
        }
        couple_ = onePoleAt(headCouplingHz, fast);
        tight_ = onePoleAt(model_.interstageHz, fast);
        top_ = onePoleAt(model_.topHz, fast);
        trim_.snap(1); level_.snap(dbToGain(headLevelTrimDb));
        gain_.snap(stageGain(model_.gain)); gainValue_ = model_.gain;
        master_.snap(powerDrive(model_.master, .5f)); masterValue_ = model_.master; feedbackValue_ = .5f;
        bias_.snap(0); sag_.snap(model_.sag / 100); power_.snap(1);
        tone_[0].snap(0); tone_[1].snap(0); tone_[2].snap(0);
        presenceValue_ = 5; depthValue_ = 3;
        presence_.snap(presenceDb()); depth_.snap(depthDb());
        speaker_ = model_.speaker;
        speakerPeak_.snap(headSpeakerPeakDb[speaker_]); speakerShelf_.snap(headSpeakerShelfDb[speaker_]);
        bright_.snap(0);
        // The model's voicing: fixed, designed once.
        const auto below = [&](double hz) { return std::min(hz, rate_ * 0.45); };
        voiceLow_.shelf(rate_, below(headVoiceLowHz), model_.lowDb, false);
        voiceBright_.shelf(rate_, below(headVoiceBrightHz), model_.brightDb, true);
        voiceMid_.peaking(rate_, below(model_.midHz), headVoiceMidQ, model_.midDb);
        designAll();
    }

  private:
    static float onePoleAt(double hz, double rate) noexcept {
        return static_cast<float>(1 - std::exp(-2 * std::numbers::pi * hz / rate));
    }
    float stageGain(float gain) const noexcept {
        const auto &s = style_;
        return dbToGain((s.baseDb + model_.gainOffsetDb + gain * s.dbPerStep) / static_cast<float>(s.stages));
    }
    // Master 0-10 adds -12..+18 dB into the power stage; feedback takes some back.
    static float powerDrive(float master, float feedback) noexcept {
        return dbToGain(headPowerBaseDb + master * headPowerDbPerStep) / (1 + headFeedbackDepth * feedback);
    }
    // Presence and Depth work through the feedback loop: more feedback, more effect.
    float presenceDb() const noexcept { return (presenceValue_ - 5) * 1.2f * (.5f + feedbackValue_); }
    float depthDb() const noexcept { return depthValue_ * 1.f * (.5f + feedbackValue_); }
    float brightDb() const noexcept { return brightOn_ ? headBrightDb * (1 - .07f * gainValue_) : 0.f; }
    void designAll() noexcept {
        const auto below = [&](double hz) { return std::min(hz, rate_ * 0.45); };
        brightFilter_.shelf(rate_, below(headBrightHz), bright_.current, true);
        if (toneAt_ != 1) {
            bass_.shelf(rate_, below(headBassHz), tone_[0].current, false);
            mid_.peaking(rate_, below(headMidHz), headMidQ, tone_[1].current);
            treble_.shelf(rate_, below(headTrebleHz), tone_[2].current, true);
        } else { // The same stack between the stages, at 4x.
            const double fast = rate_ * headOversampling;
            bassFast_.shelf(fast, below(headBassHz), tone_[0].current, false);
            midFast_.peaking(fast, below(headMidHz), headMidQ, tone_[1].current);
            trebleFast_.shelf(fast, below(headTrebleHz), tone_[2].current, true);
        }
        presenceFilter_.shelf(rate_, below(headPresenceHz), presence_.current, true);
        depthFilter_.shelf(rate_, below(headDepthHz), depth_.current, false);
        peak_.peaking(rate_, below(headSpeakerPeakHz), headSpeakerPeakQ, speakerPeak_.current);
        shelf_.shelf(rate_, below(headSpeakerShelfHz), speakerShelf_.current, true);
    }
    // Switches and tone changes fade once the head has been heard (a parameter that is a
    // switch arrives with no smoothing); before that (loading) they are set at once.
    std::uint32_t fadeFor(std::uint32_t frames, double ms) const noexcept {
        return heard_ ? std::max(frames, static_cast<std::uint32_t>(ms * 0.001 * rate_)) : frames;
    }
    bool gliding() const noexcept {
        return bright_.moving() || tone_[0].moving() || tone_[1].moving() || tone_[2].moving() || presence_.moving() ||
               depth_.moving() || speakerPeak_.moving() || speakerShelf_.moving();
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        const auto &s = style_;
        const float sagAttack = onePoleAt(1000.0 / (2 * std::numbers::pi * headSagAttackMs), rate_);
        const float sagRelease = onePoleAt(1000.0 / (2 * std::numbers::pi * headSagReleaseMs), rate_);
        for (std::uint32_t f = 0; f < frames; ++f) {
            // Every 16 frames of audio, however the host splits its blocks.
            if (glideClock_++ % 16 == 0 && gliding()) {
                for (auto *r : {&bright_, &tone_[0], &tone_[1], &tone_[2], &presence_, &depth_, &speakerPeak_, &speakerShelf_})
                    r->advance(16);
                designAll();
            }
            const float trim = trim_.next(), gain = gain_.next(), drive = master_.next(), offset = bias_.next();
            const float sag = sag_.next(), power = power_.next(), level = level_.next();
            const float stageOffset = s.stageBias + model_.bias;
            for (std::size_t c = 0; c < channels_; ++c) {
                heard_ = heard_ || in[c][f] != 0;
                float x = brightFilter_.tick(in[c][f] * trim, c);
                if (model_.lowDb != 0) x = voiceLow_.tick(x, c);
                if (model_.brightDb != 0) x = voiceBright_.tick(x, c);
                if (toneAt_ == 2) x = treble_.tick(mid_.tick(bass_.tick(x, c), c), c);
                // Preamp at 4x.
                float pre = 0;
                for (std::uint32_t phase = 0; phase < headOversampling; ++phase) {
                    float v = phase == 0 ? x * static_cast<float>(headOversampling) : 0.f;
                    for (auto &stage : upPre_) v = stage.tick(v, c);
                    for (std::uint32_t n = 0; n < s.stages; ++n) {
                        auto &state = stages_[c][n];
                        state.low += (n == 0 ? couple_ : tight_) * (v - state.low);
                        v -= state.low; // Coupling high-pass.
                        v = std::tanh(gain * v + stageOffset) - std::tanh(stageOffset);
                        state.top += top_ * (v - state.top);
                        v = state.top;
                        if (std::abs(state.low) < 1e-30f) state.low = 0; // No subnormals in silence.
                        if (std::abs(state.top) < 1e-30f) state.top = 0;
                        if (n == 0 && toneAt_ == 1) v = trebleFast_.tick(midFast_.tick(bassFast_.tick(v, c), c), c);
                    }
                    for (auto &stage : downPre_) v = stage.tick(v, c);
                    pre = v;
                }
                if (toneAt_ == 0) pre = treble_.tick(mid_.tick(bass_.tick(pre, c), c), c);
                if (model_.midDb != 0) pre = voiceMid_.tick(pre, c);
                // Power stage at 4x: the supply droops with the recent output (Sag).
                const float supply = 1 - sag * headSagDepth * std::min(1.f, envelope_[c]);
                float amp = 0;
                const float push = std::tanh(offset);
                for (std::uint32_t phase = 0; phase < headOversampling; ++phase) {
                    float v = phase == 0 ? pre * static_cast<float>(headOversampling) : 0.f;
                    for (auto &stage : upPower_) v = stage.tick(v, c);
                    v = std::tanh(drive * supply * v + offset) - push;
                    for (auto &stage : downPower_) v = stage.tick(v, c);
                    amp = v;
                }
                amp *= .6f + .4f * supply;
                const float heard = std::abs(amp);
                envelope_[c] += (heard > envelope_[c] ? sagAttack : sagRelease) * (heard - envelope_[c]);
                if (envelope_[c] < 1e-30f) envelope_[c] = 0;
                amp = depthFilter_.tick(presenceFilter_.tick(amp, c), c);
                amp = shelf_.tick(peak_.tick(amp, c), c);
                // The output transformer passes no DC: asymmetric clipping (Bias) shapes the wave,
                // it does not offset it.
                const float mixed = pre + (amp - pre) * power;
                const float blocked = mixed - dcIn_[c] + dcPole_ * dcOut_[c];
                dcIn_[c] = mixed;
                dcOut_[c] = std::abs(blocked) < 1e-30f ? 0.f : blocked;
                out[c][f] = dcOut_[c] * level;
            }
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        const auto toneFrames = fadeFor(frames, headToneGlideMs);
        const auto onOff = [&] { return value == 0 || value == 1; };
        if (id == "input") { if (!inside(value, -24, 24)) return false; trim_.set(dbToGain(value), frames); }
        else if (id == "gain") {
            if (!inside(value, 0, 10)) return false;
            gainValue_ = value; gain_.set(stageGain(value), frames);
            bright_.set(brightDb(), toneFrames);
        } else if (id == "bass" || id == "mid" || id == "treble") {
            if (!inside(value, 0, 10)) return false;
            tone_[id == "bass" ? 0 : id == "mid" ? 1 : 2].set((value - 5) * headToneDbPerStep, toneFrames);
        } else if (id == "bright") { if (!onOff()) return false; brightOn_ = value != 0; bright_.set(brightDb(), toneFrames); }
        else if (id == "power") { if (!onOff()) return false; power_.set(value, fadeFor(frames, headPowerFadeMs)); }
        else if (id == "master") { if (!inside(value, 0, 10)) return false; masterValue_ = value; master_.set(powerDrive(value, feedbackValue_), frames); }
        else if (id == "presence") { if (!inside(value, 0, 10)) return false; presenceValue_ = value; presence_.set(presenceDb(), toneFrames); }
        else if (id == "depth") { if (!inside(value, 0, 10)) return false; depthValue_ = value; depth_.set(depthDb(), toneFrames); }
        else if (id == "feedback") {
            if (!inside(value, 0, 100)) return false;
            feedbackValue_ = value / 100;
            master_.set(powerDrive(masterValue_, feedbackValue_), frames);
            presence_.set(presenceDb(), toneFrames); depth_.set(depthDb(), toneFrames);
        } else if (id == "bias") { if (!inside(value, -100, 100)) return false; bias_.set(value / 100 * headBiasRange, frames); }
        else if (id == "sag") { if (!inside(value, 0, 100)) return false; sag_.set(value / 100, frames); }
        else if (id == "speaker") {
            if (!inside(value, 0, 2) || std::trunc(value) != value) return false;
            speaker_ = static_cast<int>(value);
            speakerPeak_.set(headSpeakerPeakDb[speaker_], toneFrames);
            speakerShelf_.set(headSpeakerShelfDb[speaker_], toneFrames);
        } else if (id == "level") { if (!inside(value, -60, 12)) return false; level_.set(dbToGain(value + headLevelTrimDb), frames); }
        else return false;
        if (!gliding()) designAll();
        return true;
    }
    void clear() noexcept override {
        for (auto *r : {&trim_, &gain_, &master_, &bias_, &sag_, &power_, &level_, &bright_, &tone_[0], &tone_[1], &tone_[2],
                        &presence_, &depth_, &speakerPeak_, &speakerShelf_})
            r->snap(r->target);
        designAll();
        for (auto *b : {&brightFilter_, &bass_, &mid_, &treble_, &presenceFilter_, &depthFilter_, &peak_, &shelf_, &voiceLow_,
                        &voiceBright_, &voiceMid_, &bassFast_, &midFast_, &trebleFast_})
            b->clear();
        for (auto *set : {&upPre_, &downPre_, &upPower_, &downPower_})
            for (auto &b : *set) b.clear();
        stages_ = {}; envelope_ = {}; dcIn_ = {}; dcOut_ = {};
        heard_ = false;
    }
    struct StageState { float low{}, top{}; };
    double rate_;
    const HeadModel &model_;
    const HeadStyle &style_;
    int toneAt_;
    Ramp trim_, gain_, master_, bias_, sag_, power_, level_, bright_, presence_, depth_, speakerPeak_, speakerShelf_;
    std::array<Ramp, 3> tone_;
    float gainValue_{}, masterValue_{}, feedbackValue_{}, presenceValue_{}, depthValue_{};
    bool brightOn_{};
    int speaker_{};
    float couple_{}, tight_{}, top_{};
    Biquad brightFilter_, bass_, mid_, treble_, presenceFilter_, depthFilter_, peak_, shelf_;
    Biquad voiceLow_, voiceBright_, voiceMid_, bassFast_, midFast_, trebleFast_;
    std::array<Biquad, 4> upPre_, downPre_, upPower_, downPower_;
    std::array<std::array<StageState, 3>, maxChannels> stages_{};
    std::array<float, maxChannels> envelope_{}, dcIn_{}, dcOut_{};
    float dcPole_{static_cast<float>(std::exp(-2 * std::numbers::pi * headDcBlockHz / rate_))};
    std::uint32_t glideClock_{};
    bool heard_{};
};

// The heads lead the list (head.clean first: the model a new Amp gets); the catalogue models
// follow the three original heads, then the other effects, the drives (the four original ones,
// then the catalogue's) after the compressor.
constexpr std::array<EffectTypeInfo, 35> otherTypes{{{"dynamics.gate", "Noise Gate", "Dynamics", "GATE"},
                                               {"dynamics.compressor", "Compressor", "Dynamics", "COMP"},
                                               {"eq.parametric", "Parametric EQ", "EQ", "PEQ"},
                                               {"eq.graphic", "Graphic EQ", "EQ", "GEQ"},
                                               {"filter.basic", "Filter", "Filter", "FILTER"},
                                               {"filter.wah", "Wah", "Filter", "WAH"},
                                               {"filter.formant", "Formant", "Filter", "VOWEL"},
                                               {"dynamics.multiband", "Multiband Comp", "Dynamics", "MBCOMP"},
                                               {"distortion.dynamic", "Dynamic Distortion", "Distortion", "DYNDST"},
                                               {"stereo.enhancer", "Stereo Enhancer", "Stereo", "WIDE"},
                                               {"volume.pan", "Volume/Pan", "Utility", "VOL"},
                                               {"delay.multitap", "Multitap Delay", "Delay", "MULTI"},
                                               {"delay.tentap", "Ten-Tap Delay", "Delay", "10TAP"},
                                               {"delay.dense", "Dense Multitap", "Delay", "DENSE"},
                                               {"delay.matrix", "Matrix Delay", "Delay", "MATRIX"},
                                               {"modulation.ring", "Ring Modulator", "Modulation", "RING"},
                                               {"modulation.rotary", "Rotary", "Modulation", "ROTARY"},
                                               {"filter.resonator", "Resonator", "Filter", "RESON"},
                                               {"modulation.chorus", chorusTitle, "Modulation", "CHORUS"},
                                               {"modulation.tremolo", "Tremolo", "Modulation", "TREM"},
                                               {"modulation.phaser", phaserTitle, "Modulation", "PHASER"},
                                               {"modulation.flanger", flangerTitle, "Modulation", "FLANGE"},
                                               {"delay.digital", digitalDelayTitle, "Delay", "DELAY"},
                                               {"reverb.room", reverbRoomTitle, "Reverb", "REVERB"},
                                               {"routing.crossover", "Crossover", "Routing", "XOVER"},
                                               {"routing.mixer", "Mixer", "Routing", "MIXER"},
                                               {"routing.multiplexer", "Multiplexer", "Routing", "MUX"},
                                               {"analysis.rta", "Spectrum Analyzer", "Utility", "RTA"},
                                               {"tool.looper", "Looper", "Utility", "LOOP"},
                                               {"routing.send", "Send", "Routing", "SEND"},
                                               {"routing.return", "Return", "Routing", "RETURN"},
                                               {"pitch.shifter", "Pitch", "Pitch", "PITCH"},
                                               {"pitch.synth", "Synth", "Pitch", "SYNTH"},
                                               {"pitch.vocoder", "Vocoder", "Pitch", "VOCODE"},
                                               {"eq.tonematch", "Tone Match", "EQ", "MATCH"}}};

template <class T> void add(ModuleRegistry &registry, const char *typeId, std::uint32_t tailSeconds,
                           ModuleStateEstimator estimator = {}) {
    // Its preset models: this structure, started from each model's settings.
    for (const auto &preset : presetModels()) {
        if (preset.base != typeId) continue;
        if (isTopologyEffect(preset.typeId)) { // A catalogue compressor or tremolo: its own core.
            registry.add(std::string(preset.typeId), [&preset](const NodeSpec &node, const ProcessSpec &spec) {
                return makeTopologyEffect(preset.typeId, node, spec);
            }, estimator);
            continue;
        }
        registry.add(std::string(preset.typeId), [&preset, tailSeconds](const NodeSpec &node, const ProcessSpec &spec) {
            if (node.channels != 1 && node.channels != 2)
                throw std::invalid_argument("effects require one or two channels");
            ModuleDescriptor descriptor;
            descriptor.inputs = {{"in", node.channels, PortKind::audio}};
            descriptor.outputs = {{"out", node.channels, PortKind::audio}};
            descriptor.parameters = effectParameters(preset.typeId);
            descriptor.tailFrames = static_cast<std::uint32_t>(std::min(1'000'000.0, tailSeconds * spec.sampleRate));
            auto processor = std::make_unique<T>(node, spec);
            for (const auto &v : preset.values) processor->setParameter(v.id, v.value);
            processor->reset(); // Its settings at once, not ramped to.
            return ModuleDefinition{std::move(descriptor), std::move(processor)};
        }, estimator);
    }
    registry.add(typeId, [typeId, tailSeconds](const NodeSpec &node, const ProcessSpec &spec) {
        if (node.channels != 1 && node.channels != 2)
            throw std::invalid_argument("effects require one or two channels");
        ModuleDescriptor descriptor;
        descriptor.inputs = {{"in", node.channels, PortKind::audio}};
        descriptor.outputs = {{"out", node.channels, PortKind::audio}};
        descriptor.parameters = effectParameters(typeId);
        descriptor.tailFrames = static_cast<std::uint32_t>(
            std::min(1'000'000.0, tailSeconds * spec.sampleRate));
        return ModuleDefinition{std::move(descriptor), std::make_unique<T>(node, spec)};
    }, std::move(estimator));
}
// ---------------------------------------------------------------- NAM panel (23)
class AmpPanel final : public Processor {
  public:
    AmpPanel(std::uint32_t channels, const ProcessSpec &spec, std::unique_ptr<Processor> inner)
        : channels_(channels), block_(spec.maxBlockFrames), rate_(spec.sampleRate), inner_(std::move(inner)),
          buffer_(static_cast<std::size_t>(channels) * block_), wet_(static_cast<std::size_t>(channels) * block_),
          tightCoefficient_(static_cast<float>(std::tan(std::numbers::pi * std::min(ampTightHz, rate_ * 0.45) / rate_) /
                                              (1 + std::tan(std::numbers::pi * std::min(ampTightHz, rate_ * 0.45) / rate_)))) {
        pre_.snap(1); level_.snap(1); tight_.snap(0);
        for (auto &b : bands_) b.db.snap(0);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(block_, frames - done);
            std::array<const float *, maxChannels> in{};
            std::array<float *, maxChannels> out{};
            for (std::uint32_t c = 0; c < channels_; ++c) {
                const auto *source = inputs.empty() || c >= inputs[0].channels.size() ? nullptr : inputs[0].channels[c];
                auto *staged = buffer_.data() + static_cast<std::size_t>(c) * block_;
                if (source) std::copy_n(source + done, count, staged);
                else std::fill_n(staged, count, 0.f);
                in[c] = staged;
                out[c] = wet_.data() + static_cast<std::size_t>(c) * block_;
            }
            front(count);
            const ConstAudioPort innerIn{std::span<const float *const>(in.data(), channels_)};
            const AudioPort innerOut{std::span<float *const>(out.data(), channels_)};
            inner_->process({&innerIn, 1}, {&innerOut, 1}, count);
            back(count);
            for (std::uint32_t c = 0; c < channels_; ++c) std::copy_n(out[c], count, outputs[0].channels[c] + done);
            done += count;
        }
    }
    void reset() noexcept override {
        inner_->reset();
        pre_.snap(pre_.target); level_.snap(level_.target); tight_.snap(tight_.target);
        low_ = {};
        for (auto &b : bands_) { b.db.snap(b.db.target); b.on = false; b.filter.clear(); }
    }
    void setTempo(double beatsPerMinute) noexcept override { inner_->setTempo(beatsPerMinute); }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        const auto smooth = frames; // 0 (loading): at once.
        if (id == "input" || id == "gain") {
            if (!inside(value, -24, 24)) return false;
            (id == "input" ? inputDb_ : gainDb_) = value;
            pre_.set(dbToGain(inputDb_ + gainDb_), smooth);
        } else if (id == "tight") {
            if (!inside(value, 0, 100)) return false;
            tight_.set(value / 100, smooth);
        } else if (id == "level") {
            if (!inside(value, -60, 12)) return false;
            level_.set(dbToGain(value), smooth);
        } else {
            for (std::size_t i = 0; i < bandIds.size(); ++i)
                if (id == bandIds[i]) {
                    const float limit = i == 3 ? 6.f : 12.f;
                    if (!inside(value, -limit, limit)) return false;
                    // A slow glide: a biquad redesigned in large steps would click.
                    bands_[i].db.set(value, smooth ? std::max(smooth, static_cast<std::uint32_t>(ampToneGlideMs * 0.001 * rate_)) : 0);
                    if (!smooth) design(i); // At once: the new response now.
                    return true;
                }
            return false;
        }
        return true;
    }

  private:
    static constexpr std::array<std::string_view, 4> bandIds{"bass", "mid", "treble", "presence"};
    struct Band {
        Ramp db;
        Biquad filter;
        bool on{};
    };
    void design(std::size_t i) noexcept {
        auto &b = bands_[i];
        const double db = b.db.current;
        const auto below = [&](double hz) { return std::min(hz, rate_ * 0.45); };
        if (i == 0) b.filter.shelf(rate_, below(ampBassHz), db, false);
        else if (i == 1) b.filter.peaking(rate_, below(ampMidHz), ampMidQ, db);
        else b.filter.shelf(rate_, below(i == 2 ? ampTrebleHz : ampPresenceHz), db, true);
    }
    // Input trim, gain and Tight, in place on the staged input.
    void front(std::uint32_t count) noexcept {
        if (pre_.moving() || pre_.current != 1)
            for (std::uint32_t f = 0; f < count; ++f) {
                const float g = pre_.next();
                for (std::uint32_t c = 0; c < channels_; ++c) buffer_[c * block_ + f] *= g;
            }
        if (tight_.moving() || tight_.current != 0) {
            for (std::uint32_t f = 0; f < count; ++f) {
                const float amount = tight_.next();
                for (std::uint32_t c = 0; c < channels_; ++c) {
                    // Trapezoidal one-pole low pass, so input minus it is an exact high-pass.
                    float &x = buffer_[c * block_ + f];
                    const float v = tightCoefficient_ * (x - low_[c]);
                    const float lowPass = v + low_[c];
                    low_[c] = lowPass + v;
                    x -= amount * lowPass;
                }
            }
        } else low_ = {}; // Off: the low pass starts afresh when Tight comes back.
    }
    // The tone stages after the model, then the output level, on wet_.
    void back(std::uint32_t count) noexcept {
        for (std::size_t i = 0; i < bands_.size(); ++i) {
            auto &b = bands_[i];
            // A band never moved is skipped; once on it keeps running (cutting its state off when
            // it returns to 0 dB would click), until reset.
            if (!b.on && !b.db.moving() && b.db.current == 0) continue;
            if (!b.on) { b.on = true; b.filter.clear(); design(i); }
            for (std::uint32_t f = 0; f < count; ++f) {
                if ((clock_ + f) % 16 == 0 && b.db.moving()) { b.db.advance(16); design(i); }
                for (std::uint32_t c = 0; c < channels_; ++c) {
                    float &y = wet_[c * block_ + f];
                    y = b.filter.tick(y, c);
                }
            }
        }
        if (level_.moving() || level_.current != 1)
            for (std::uint32_t f = 0; f < count; ++f) {
                const float g = level_.next();
                for (std::uint32_t c = 0; c < channels_; ++c) wet_[c * block_ + f] *= g;
            }
        clock_ += count;
    }
    std::uint32_t channels_, block_;
    double rate_;
    std::unique_ptr<Processor> inner_;
    std::vector<float> buffer_, wet_;
    float tightCoefficient_;
    float inputDb_{}, gainDb_{};
    Ramp pre_, level_, tight_;
    std::array<float, maxChannels> low_{};
    std::array<Band, 4> bands_;
    std::uint32_t clock_{};
};
// ---------------------------------------------------------------- Cab controls (03)
// Around the Cab's convolution: the microphone's level, polarity (ramped through zero), delay
// (crossfaded on change) and pan (balance; none on a one-channel node), then the low and high
// cuts on the result (12 dB/oct; Off at the bottom / top of their ranges, faded in and out).
// Each stage is skipped until it is first used, so a Cab at its defaults is exactly as before.
class CabControls final : public Processor {
  public:
    CabControls(std::uint32_t channels, const ProcessSpec &spec, std::unique_ptr<Processor> a, std::unique_ptr<Processor> b)
        : channels_(channels), block_(spec.maxBlockFrames), rate_(spec.sampleRate),
          staged_(static_cast<std::size_t>(channels) * block_),
          lineLength_(static_cast<std::size_t>(std::ceil(cabDelayMaximumMs * 0.001 * rate_)) + 2) {
        mics_[0].source = std::move(a);
        mics_[1].source = std::move(b);
        for (std::size_t m = 0; m < 2; ++m) {
            auto &mic = mics_[m];
            if (!mic.source) continue;
            mic.wet.assign(static_cast<std::size_t>(channels) * block_, 0.f);
            mic.line.assign(static_cast<std::size_t>(channels) * lineLength_, 0.f);
            mic.level.snap(m == 0 ? 1.f : dbToGain(cabMicBDefaultDb));
            mic.sign.snap(1); mic.balance.snap(0);
            mic.levelUsed = m == 1; // B starts at its own level (A at unity is skipped until used).
        }
        dual_.snap(0);
        lowHz_.snap(std::log2(static_cast<float>(cabLowCutOffHz))); highHz_.snap(std::log2(static_cast<float>(cabHighCutOffHz)));
        lowMix_.snap(0); highMix_.snap(0);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(block_, frames - done);
            std::array<const float *, maxChannels> in{};
            for (std::uint32_t c = 0; c < channels_; ++c) {
                const auto *source = inputs.empty() || c >= inputs[0].channels.size() ? nullptr : inputs[0].channels[c];
                auto *staged = staged_.data() + static_cast<std::size_t>(c) * block_;
                if (source) std::copy_n(source + done, count, staged); else std::fill_n(staged, count, 0.f);
                in[c] = staged;
            }
            // Each microphone convolves the same input (B always runs when it has a file, so
            // switching to Dual finds it current).
            for (auto &mic : mics_) {
                if (!mic.source) continue;
                std::array<float *, maxChannels> out{};
                for (std::uint32_t c = 0; c < channels_; ++c) out[c] = mic.wet.data() + static_cast<std::size_t>(c) * block_;
                const ConstAudioPort micIn{std::span<const float *const>(in.data(), channels_)};
                const AudioPort micOut{std::span<float *const>(out.data(), channels_)};
                mic.source->process({&micIn, 1}, {&micOut, 1}, count);
            }
            shape(count);
            for (std::uint32_t c = 0; c < channels_; ++c)
                std::copy_n(mics_[0].wet.data() + static_cast<std::size_t>(c) * block_, count, outputs[0].channels[c] + done);
            done += count;
        }
    }
    void reset() noexcept override {
        for (auto &mic : mics_) {
            if (!mic.source) continue;
            mic.source->reset();
            for (auto *r : {&mic.level, &mic.sign, &mic.balance}) r->snap(r->target);
            std::fill(mic.line.begin(), mic.line.end(), 0.f);
            mic.from = mic.to = mic.pending; mic.fade = 0;
        }
        for (auto *r : {&dual_, &lowHz_, &highHz_, &lowMix_, &highMix_}) r->snap(r->target);
        heard_ = false;
        low_.clear(); high_.clear();
        design();
    }
    void setTempo(double beatsPerMinute) noexcept override {
        for (auto &mic : mics_) if (mic.source) mic.source->setTempo(beatsPerMinute);
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        // Switches (mode, polarity, delay) arrive with no smoothing: once heard they still fade.
        const auto slow = heard_ ? std::max(frames, static_cast<std::uint32_t>(cabFadeMs * 0.001 * rate_)) : frames;
        if (id == "mode") {
            if (value != 0 && value != 1) return false;
            dual_.set(value, slow); // Single <-> Dual: microphone B fades in or out.
            return true;
        }
        // A catalogue cab's microphone voicing and placement ("mic_a", "mic_a_axis"...): its source's.
        if (id.size() >= 5 && id.substr(0, 4) == "mic_" && (id[4] == 'a' || id[4] == 'b')) {
            auto &mic = mics_[id[4] == 'a' ? 0 : 1];
            const auto rest = id.size() == 5 ? std::string_view("mic") : id[5] == '_' ? id.substr(6) : std::string_view{};
            return mic.source && !rest.empty() && mic.source->setParameterSmooth(rest, value, frames);
        }
        if (id.size() > 2 && (id[0] == 'a' || id[0] == 'b') && id[1] == '_') {
            auto &mic = mics_[id[0] == 'a' ? 0 : 1];
            const auto name = id.substr(2);
            if (name == "level") { if (!inside(value, -60, 12)) return false; mic.level.set(dbToGain(value), frames); mic.levelUsed = true; }
            else if (name == "polarity") {
                if (value != 0 && value != 1) return false;
                mic.sign.set(value != 0 ? -1.f : 1.f, slow); // Through zero: no jump.
                mic.levelUsed = true;
            } else if (name == "pan") { if (!inside(value, -100, 100)) return false; mic.balance.set(value / 100, frames); mic.panUsed = true; }
            else if (name == "delay") {
                if (!inside(value, 0, static_cast<float>(cabDelayMaximumMs))) return false;
                const auto target = static_cast<std::uint32_t>(std::lround(value * 0.001 * rate_));
                mic.delayUsed = mic.delayUsed || target != 0;
                mic.pending = target; // Started when any crossfade under way has finished.
                if (!heard_) { mic.from = mic.to = target; mic.fade = 0; }
            } else return false;
            return true;
        }
        if (id == "low_cut" || id == "high_cut") {
            const bool lowCut = id == "low_cut";
            const double bottom = lowCut ? cabLowCutOffHz : 1000, top = lowCut ? 400 : cabHighCutOffHz;
            if (!inside(value, static_cast<float>(bottom), static_cast<float>(top))) return false;
            const bool off = lowCut ? value <= cabLowCutOffHz : value >= cabHighCutOffHz;
            auto &hz = lowCut ? lowHz_ : highHz_;
            auto &mix = lowCut ? lowMix_ : highMix_;
            auto &filter = lowCut ? low_ : high_;
            if (!off) {
                // From Off the filter starts at its new corner and fades in; otherwise it glides.
                if (mix.target == 0 && mix.current == 0) { hz.snap(std::log2(value)); filter.clear(); }
                else hz.set(std::log2(value), slow);
            }
            mix.set(off ? 0.f : 1.f, slow);
            if (!hz.moving()) design();
            return true;
        }
        return false;
    }

  private:
    struct Mic {
        std::unique_ptr<Processor> source;
        std::vector<float> wet, line;
        Ramp level, sign, balance;
        std::uint32_t from{}, to{}, fade{}, pending{};
        bool levelUsed{}, panUsed{}, delayUsed{};
    };
    void design() noexcept {
        low_.highpass(rate_, std::min<double>(std::exp2(lowHz_.current), rate_ * 0.45), std::numbers::sqrt2 / 2);
        high_.lowpass(rate_, std::min<double>(std::exp2(highHz_.current), rate_ * 0.45), std::numbers::sqrt2 / 2);
    }
    // One microphone's level, polarity, delay and pan on its own signal, in place.
    float voice(Mic &mic, std::uint32_t c, std::uint32_t f, float gain, float balance, float t) noexcept {
        float y = mic.wet[c * block_ + f] * gain;
        // The line is always written, so a delay first set reads the signal, not silence.
        float *line = mic.line.data() + static_cast<std::size_t>(c) * lineLength_;
        line[cursor_] = y;
        if (mic.delayUsed) {
            const auto read = [&](std::uint32_t delay) { return line[(cursor_ + lineLength_ - delay) % lineLength_]; };
            y = t < 1 ? read(mic.from) + (read(mic.to) - read(mic.from)) * t : read(mic.to);
        }
        if (mic.panUsed && channels_ == 2) // Balance: the far side goes down, the centre is unchanged.
            y *= c == 0 ? std::min(1.f, 1 - balance) : std::min(1.f, 1 + balance);
        return y;
    }
    void shape(std::uint32_t count) noexcept {
        auto &a = mics_[0], &b = mics_[1];
        const bool hasB = b.source != nullptr;
        for (std::uint32_t f = 0; f < count; ++f) {
            for (std::uint32_t c = 0; c < channels_; ++c) heard_ = heard_ || a.wet[c * block_ + f] != 0;
            if (clock_++ % 16 == 0 && (lowHz_.moving() || highHz_.moving())) { lowHz_.advance(16); highHz_.advance(16); design(); }
            std::array<float, 2> gain{1, 1}, balance{}, t{1, 1};
            for (std::size_t m = 0; m < (hasB ? 2u : 1u); ++m) {
                auto &mic = mics_[m];
                if (mic.levelUsed) gain[m] = mic.level.next() * mic.sign.next();
                if (mic.panUsed) balance[m] = mic.balance.next();
                if (mic.fade == 0 && mic.pending != mic.to) { mic.from = mic.to; mic.to = mic.pending; mic.fade = cabDelayFadeFrames; }
                t[m] = mic.fade ? 1 - static_cast<float>(mic.fade) / cabDelayFadeFrames : 1;
                if (mic.fade) --mic.fade;
            }
            const float dual = hasB ? dual_.next() : 0.f;
            // A cut is skipped while it is Off and not fading.
            const bool lowOn = lowMix_.moving() || lowMix_.current != 0, highOn = highMix_.moving() || highMix_.current != 0;
            const float lowMix = lowOn ? lowMix_.next() : 0.f, highMix = highOn ? highMix_.next() : 0.f;
            for (std::uint32_t c = 0; c < channels_; ++c) {
                float y = voice(a, c, f, gain[0], balance[0], t[0]);
                if (hasB) {
                    const float other = voice(b, c, f, gain[1], balance[1], t[1]);
                    if (dual != 0) y += other * dual;
                }
                if (lowOn) { const float cut = low_.tick(y, c); y += (cut - y) * lowMix; }
                if (highOn) { const float cut = high_.tick(y, c); y += (cut - y) * highMix; }
                a.wet[c * block_ + f] = y;
            }
            if (++cursor_ == lineLength_) cursor_ = 0;
        }
    }
    std::uint32_t channels_, block_;
    double rate_;
    std::vector<float> staged_;
    std::size_t lineLength_, cursor_{};
    std::array<Mic, 2> mics_;
    Ramp dual_, lowHz_, highHz_, lowMix_, highMix_;
    Biquad low_, high_;
    bool heard_{};
    std::uint32_t clock_{};
};
} // namespace

std::span<const EffectTypeInfo> effectTypes() {
    static const std::vector<EffectTypeInfo> types = [] {
        std::vector<EffectTypeInfo> all;
        for (const auto set : {legacyHeadModels(), headModels()})
            for (const auto &m : set) all.push_back({m.typeId, m.title, "Amp", "HEAD"});
        // The catalogue cabs ("spkr", never the editor's own "cab" instance).
        for (const auto &m : cabModels()) all.push_back({m.typeId, m.title, "Cab", "SPKR"});
        // A base with preset models takes its family's numbered title; its models follow it.
        const auto withPresets = [&](const EffectTypeInfo &type) {
            const auto *family = findPresetFamily(type.typeId);
            all.push_back({type.typeId, family ? family->title : type.title, type.category, type.caption});
            if (family)
                for (const auto &m : presetModels())
                    if (m.base == type.typeId) all.push_back({m.typeId, m.title, type.category, type.caption});
        };
        withPresets(otherTypes[0]); // Gate,
        withPresets(otherTypes[1]); // compressor,
        constexpr std::array<std::string_view, 4> driveCaptions{"DRIVE", "MIDOD", "DIST", "FUZZ"};
        for (std::size_t i = 0; i < legacyDriveModels().size(); ++i) // then the drives.
            all.push_back({legacyDriveModels()[i].typeId, legacyDriveModels()[i].title, "Drive", driveCaptions[i]});
        for (const auto &m : driveModels()) all.push_back({m.typeId, m.title, "Drive", "DRIVE"});
        for (auto it = otherTypes.begin() + 2; it != otherTypes.end(); ++it) {
            withPresets(*it);
            if (it->typeId == "reverb.room") // The catalogue reverbs follow it.
                for (const auto &m : reverbModels()) all.push_back({m.typeId, m.title, "Reverb", "REVERB"});
            if (it->typeId == "delay.digital") // The catalogue delays follow it.
                for (const auto &m : delayModels()) all.push_back({m.typeId, m.title, "Delay", "DELAY"});
            if (it->typeId == "modulation.chorus")
                for (const auto &m : chorusModels()) all.push_back({m.typeId, m.title, "Modulation", m.kind == 1 ? "FLANGE" : "CHORUS"});
            if (it->typeId == "modulation.phaser")
                for (const auto &m : phaserModels()) all.push_back({m.typeId, m.title, "Modulation", "PHASER"});
            if (it->typeId == "modulation.flanger")
                for (const auto &m : flangerModels()) all.push_back({m.typeId, m.title, "Modulation", "FLANGE"});
        }
        return all;
    }();
    return types;
}

// ---------------------------------------------------------------- eq.tonematch (37): the curve
namespace {
// The magnitude (dB) at hz of the peaking biquad Biquad::peaking designs.
double peakDb(double rate, double centre, double q, double gainDb, double hz) noexcept {
    if (gainDb == 0 || centre >= rate * 0.45) return 0;
    Biquad b;
    b.peaking(rate, centre, q, gainDb);
    const std::complex<double> z = std::polar(1.0, -2 * std::numbers::pi * hz / rate);
    const auto h = (b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z);
    return 20 * std::log10(std::abs(h));
}
} // namespace
std::array<float, toneMatchBands> toneMatchCurve(const std::array<double, toneMatchBands> &reference,
                                                 const std::array<double, toneMatchBands> &local, int smoothing,
                                                 double sampleRate) {
    std::array<double, toneMatchBands> target{};
    std::array<bool, toneMatchBands> used{};
    // A band far below a side's loudest (toneMatchRelativeFloor) holds next to nothing there and
    // takes no correction.
    double loudestReference = 0, loudestLocal = 0;
    for (std::size_t k = 0; k < toneMatchBands; ++k)
        if (toneMatchCentresHz[k] < sampleRate * 0.45) {
            loudestReference = std::max(loudestReference, reference[k]);
            loudestLocal = std::max(loudestLocal, local[k]);
        }
    std::vector<double> differences;
    for (std::size_t k = 0; k < toneMatchBands; ++k) {
        used[k] = toneMatchCentresHz[k] < sampleRate * 0.45 && reference[k] > std::max(toneMatchFloor, loudestReference * toneMatchRelativeFloor) &&
                  local[k] > std::max(toneMatchFloor, loudestLocal * toneMatchRelativeFloor);
        if (!used[k]) continue;
        target[k] = 10 * std::log10(reference[k] / local[k]);
        differences.push_back(target[k]);
    }
    if (differences.empty()) return {};
    // Brightness, not loudness: the overall level difference (the median band's, so a few odd
    // bands do not move it) is left out.
    std::sort(differences.begin(), differences.end());
    const auto half = differences.size() / 2;
    const double offset = differences.size() % 2 ? differences[half] : (differences[half - 1] + differences[half]) / 2;
    for (std::size_t k = 0; k < toneMatchBands; ++k) target[k] = used[k] ? target[k] - offset : 0;
    if (smoothing == 1) { // One octave: each band with its neighbours.
        auto smooth = target;
        for (std::size_t k = 0; k < toneMatchBands; ++k) {
            if (!used[k]) continue;
            double sum = 0;
            int n = 0;
            for (std::size_t j = k == 0 ? 0 : k - 1; j <= std::min(k + 1, toneMatchBands - 1); ++j)
                if (used[j]) { sum += target[j]; ++n; }
            smooth[k] = sum / n;
        }
        target = smooth;
    }
    // Neighbouring peaks overlap: the gains are corrected a few times against the cascade's
    // own response at the band centres.
    std::array<double, toneMatchBands> gains = target;
    for (int pass = 0; pass < 8; ++pass) {
        for (std::size_t k = 0; k < toneMatchBands; ++k) {
            if (!used[k]) continue;
            double response = 0;
            for (std::size_t j = 0; j < toneMatchBands; ++j)
                response += peakDb(sampleRate, toneMatchCentresHz[j], toneMatchQ, gains[j], toneMatchCentresHz[k]);
            gains[k] += .7 * (target[k] - response);
        }
        for (auto &g : gains) g = std::clamp(g, -18.0, 18.0);
    }
    std::array<float, toneMatchBands> curve{};
    for (std::size_t k = 0; k < toneMatchBands; ++k) curve[k] = used[k] ? static_cast<float>(gains[k]) : 0.f;
    return curve;
}


EffectPorts effectPorts(std::string_view typeId) {
    static constexpr std::array<std::string_view, 1> in{"in"}, out{"out"};
    static constexpr std::array<std::string_view, 2> bands{"low", "high"};
    static constexpr std::array<std::string_view, 4> four{"a", "b", "c", "d"};
    static constexpr std::array<std::string_view, 2> carrierAndMod{"in", "mod"};
    static constexpr std::array<std::string_view, 2> localAndRef{"in", "ref"};
    if (typeId == "eq.tonematch") return {localAndRef, out};
    if (typeId == "pitch.vocoder") return {carrierAndMod, out};
    if (typeId == "routing.crossover") return {in, bands};
    if (typeId == "routing.mixer" || typeId == "routing.multiplexer") return {four, out};
    return {in, out};
}
bool sumsInputsWhenRemoved(std::string_view typeId) { return typeId == "routing.mixer"; }
bool hasPlainPorts(std::string_view typeId) {
    const auto ports = effectPorts(typeId);
    return ports.inputs.size() == 1 && ports.outputs.size() == 1;
}

std::vector<ParameterDefinition> effectParameters(std::string_view typeId) {
    // The catalogue compressors and tremolos: their own cores and panels (effect_topologies.hpp).
    if (isTopologyEffect(typeId)) return topologyEffectParameters(typeId);
    // A preset model: its base's parameters, its own settings as their defaults.
    if (const auto *preset = findPresetModel(typeId)) {
        auto out = effectParameters(preset->base);
        for (const auto &v : preset->values)
            for (auto &d : out) if (d.id == v.id) d.defaultValue = v.value;
        return out;
    }
    // {id, unit, minimum, maximum, default, schemaVersion, smoothingFrames, discrete}
    const ParameterDefinition bypass{"bypass", "boolean", 0, 1, 0, 1, 0, true};
    const ParameterDefinition driveInput{"input", "choice", 0, 1, 0, 1, 0, true}; // Instrument, Line.
    if (isTopologyHead(typeId)) return topologyHeadParameters(typeId); // The catalogue heads (amp_topologies.hpp).
    if (isTopologyDrive(typeId)) return topologyDriveParameters(typeId); // The catalogue drives (drive_topologies.hpp).
    if (const auto *h = findHeadModel(typeId)) {
            return {{"input", "dB", -24, 24, 0, 1, 64, false},     {"gain", "ratio", 0, 10, h->gain, 1, 64, false},
                    {"bass", "ratio", 0, 10, 5, 1, 64, false},          {"mid", "ratio", 0, 10, 5, 1, 64, false},
                    {"treble", "ratio", 0, 10, 5, 1, 64, false},        {"bright", "choice", 0, 1, 0, 1, 0, true},
                    {"power", "choice", 0, 1, 1, 1, 0, true},      {"master", "ratio", 0, 10, h->master, 1, 64, false},
                    {"presence", "ratio", 0, 10, 5, 1, 64, false},      {"depth", "ratio", 0, 10, 3, 1, 64, false},
                    {"feedback", "%", 0, 100, 50, 1, 64, false},   {"bias", "%", -100, 100, 0, 1, 64, false},
                    {"sag", "%", 0, 100, h->sag, 1, 64, false},
                    {"speaker", "choice", 0, 2, static_cast<float>(h->speaker), 1, 0, true},
                    {"level", "dB", -60, 12, 0, 1, 64, false},     bypass};
        }
    if (const auto *cab = findCabModel(typeId)) { // Catalogue cab (Phase 4): the Cab IR's mix, each microphone's voicing and placement.
        (void)cab;
        std::vector<ParameterDefinition> d{{"mic_a", "choice", 0, 5, 0, 1, 0, true},
                                           {"mic_a_axis", "%", 0, 100, 25, 1, 64, false},
                                           {"mic_a_distance", "%", 0, 100, 10, 1, 64, false}};
        for (auto &x : effectParameters("cab.ir")) {
            if (x.id == "bypass") continue;
            if (x.id == "mode") { // Microphone B's page: its voicing and placement after the switch.
                d.push_back(std::move(x));
                d.push_back({"mic_b", "choice", 0, 5, 2, 1, 0, true});
                d.push_back({"mic_b_axis", "%", 0, 100, 40, 1, 64, false});
                d.push_back({"mic_b_distance", "%", 0, 100, 20, 1, 64, false});
                continue;
            }
            d.push_back(std::move(x));
        }
        d.push_back(bypass);
        return d;
    }
    if (typeId == "cab.grid") // Multi-point IR grid (no type yet): the position among its IRs.
        return {{"axis", "%", 0, 100, 50, 1, 64, false}, {"distance", "%", 0, 100, 0, 1, 64, false}, bypass};
    if (typeId == "cab.ir") // Cab (03): microphone A, then the cuts (Off at the range ends).
        return {{"a_level", "dB", -60, 12, 0, 1, 64, false},   {"a_pan", "%", -100, 100, 0, 1, 64, false},
                {"a_polarity", "choice", 0, 1, 0, 1, 0, true},  {"a_delay", "ms", 0, 20, 0, 1, 0, false},
                {"low_cut", "Hz", 20, 400, 20, 1, 64, false, true},
                {"high_cut", "Hz", 1000, 20000, 20000, 1, 64, false, true},
                // Page 2: the second microphone (it needs a B file; Single leaves it silent).
                {"mode", "choice", 0, 1, 0, 1, 0, true},           {"b_level", "dB", -60, 12, cabMicBDefaultDb, 1, 64, false},
                {"b_pan", "%", -100, 100, 0, 1, 64, false},        {"b_polarity", "choice", 0, 1, 0, 1, 0, true},
                {"b_delay", "ms", 0, 20, 0, 1, 0, false},
                bypass};
    if (typeId == "routing.mixer") { // Mixer (19): inputs a-d, each level (bottom: silent) and pan.
        std::vector<ParameterDefinition> d{{"inputs", "count", 1, 4, 4, 1, 0, true}};
        for (const char *input : {"a", "b", "c", "d"}) {
            d.push_back({std::string(input) + "_level", "dB", mixerMuteDb, 12, 0, 1, 64, false});
            d.push_back({std::string(input) + "_pan", "%", -100, 100, 0, 1, 64, false});
        }
        d.push_back({"level", "dB", -60, 12, 0, 1, 64, false});
        d.push_back(bypass);
        return d;
    }
    if (typeId == "routing.multiplexer") // Multiplexer (21): A-D, crossfaded.
        // fade first: a Scene recalling both sends them in this order, and the switch takes the new time.
        return {{"fade", "ms", 0, 100, 10, 1, 0, false}, {"select", "segment", 0, 3, 0, 1, 0, true}, bypass};
    if (typeId == "eq.tonematch") { // Tone Match (37): captures, settings, then the stored curve.
        std::vector<ParameterDefinition> d{{"capture_ref", "button", 0, 1, 0, 1, 0, true},
                                           {"capture_local", "button", 0, 1, 0, 1, 0, true},
                                           {"smoothing", "choice", 0, 1, 0, 1, 0, true},
                                           {"limit", "dB", 0, 18, 6, 1, 0, false},
                                           {"amount", "%", 0, 100, 100, 1, 64, false}};
        for (std::size_t k = 0; k < toneMatchBands; ++k) d.push_back({"c_" + std::to_string(k), "curve", -18, 18, 0, 1, 64, false});
        d.push_back(bypass);
        return d;
    }
    if (typeId == "pitch.vocoder") // Vocoder (39): carrier "in", modulator "mod".
        return {{"carrier_trim", "dB", -24, 24, 0, 1, 64, false}, {"mod_trim", "dB", -24, 24, 0, 1, 64, false},
                {"bands", "choice", 0, 2, 1, 1, 0, true},         {"release", "ms", 10, 500, 80, 1, 0, false},
                {"mix", "%", 0, 100, 100, 1, 64, false},          bypass};
    if (typeId == "pitch.synth") { // Synth (35): voices (wave, interval, level), then the shared settings.
        std::vector<ParameterDefinition> d;
        for (std::size_t v = 0; v < synthVoices; ++v) {
            const auto p = "v" + std::to_string(v + 1) + "_";
            d.push_back({p + "wave", "choice", 0, 3, 2, 1, 0, true});
            d.push_back({p + "interval", "st", -24, 24, 0, 1, 0, true});
            d.push_back({p + "level", "dB", synthMuteDb, 0, v == 0 ? -6.f : synthMuteDb, 1, 64, false});
        }
        for (auto &x : std::vector<ParameterDefinition>{{"source", "choice", 0, 1, 0, 1, 0, true},
                                                        {"fixed_hz", "Hz", 30, 2000, 110, 1, 0, false, true},
                                                        {"attack", "ms", 1, 500, 10, 1, 0, false},
                                                        {"release", "ms", 5, 2000, 120, 1, 0, false},
                                                        {"mix", "%", 0, 100, 50, 1, 64, false}, bypass})
            d.push_back(std::move(x));
        return d;
    }
    if (typeId == "pitch.shifter") // Pitch (26): Fixed / Detune / Harmony.
        return {{"mode", "choice", 0, 2, 0, 1, 0, true},       {"semitones", "st", -24, 24, 0, 1, 0, true},
                {"cents", "cent", -100, 100, 0, 1, 0, false},  {"key", "choice", 0, 11, 0, 1, 0, true},
                {"scale", "choice", 0, 1, 0, 1, 0, true},      {"interval", "choice", -6, 6, 2, 1, 0, true},
                {"mix", "%", 0, 100, 50, 1, 64, false},        bypass};
    if (typeId == "routing.send") // Send (34): pair A-D, send level (bottom: none sent).
        return {{"pair", "choice", 0, 3, 0, 1, 0, true}, {"level", "dB", sendMuteDb, 0, 0, 1, 64, false}, bypass};
    if (typeId == "routing.return") // Return (34): pair, return level (silent at first), through level.
        return {{"pair", "choice", 0, 3, 0, 1, 0, true}, {"level", "dB", sendMuteDb, 0, sendMuteDb, 1, 64, false},
                {"through", "dB", sendMuteDb, 0, 0, 1, 64, false}, bypass};
    if (typeId == "tool.looper") // Looper (17): five buttons (act on 0 -> 1), playback level, overdub feedback.
        return {{"record", "button", 0, 1, 0, 1, 0, true}, {"play", "button", 0, 1, 0, 1, 0, true},
                {"overdub", "button", 0, 1, 0, 1, 0, true}, {"undo", "button", 0, 1, 0, 1, 0, true},
                {"stop", "button", 0, 1, 0, 1, 0, true},   {"level", "dB", -60, 12, 0, 1, 64, false},
                {"feedback", "%", 0, 100, 100, 1, 0, false}, bypass};
    if (typeId == "analysis.rta") // RTA (28): the display's settings; the audio passes unchanged.
        return {{"channel", "choice", 0, 2, 2, 1, 0, true},   {"axis", "choice", 0, 1, 0, 1, 0, true},
                {"floor", "dB", -120, -48, -96, 1, 0, false}, {"average", "ms", 0, 2000, 250, 1, 0, false},
                {"hold", "choice", 0, 2, 0, 1, 0, true},     bypass};
    if (typeId == "routing.crossover") // Crossover (06): 12, 24 or 48 dB/oct.
        return {{"freq", "Hz", 40, 8000, 180, 1, 64, false, true}, {"slope", "choice", 0, 2, 1, 1, 0, true},
                {"low_level", "dB", -60, 12, 0, 1, 64, false},     {"high_level", "dB", -60, 12, 0, 1, 64, false},
                bypass};
    if (typeId == "ir.player") // IR Player (16): Left, Right, Match.
        return {{"channel", "choice", 0, 2, 2, 1, 0, true}, {"level", "dB", -60, 12, 0, 1, 64, false}, bypass};
    if (typeId == "amp.nam.lstm" || typeId == "amp.nam.wavenet") // The NAM panel (23).
        return {{"input", "dB", -24, 24, 0, 1, 64, false},   {"gain", "dB", -24, 24, 0, 1, 64, false},
                {"tight", "%", 0, 100, 0, 1, 64, false},     {"bass", "dB", -12, 12, 0, 1, 64, false},
                {"mid", "dB", -12, 12, 0, 1, 64, false},     {"treble", "dB", -12, 12, 0, 1, 64, false},
                {"presence", "dB", -6, 6, 0, 1, 64, false},  {"level", "dB", -60, 12, 0, 1, 64, false},
                bypass};
    // Split (track model, 12-01): Balance (both paths at unity; balance turns one down), A/B (the
    // input shared out by balance: half each at 0 %) or Crossover (A the lows, B the highs, a
    // fourth-order Linkwitz-Riley pair whose sum is flat). The defaults pass the input unchanged.
    if (typeId == "utility.split")
        return {{"mode", "choice", 0, 2, 0, 1, 0, true}, {"balance", "%", -100, 100, 0, 1, 64, false},
                {"crossover", "Hz", 80, 8000, 500, 1, 64, false, true}};
    // Merge: each path's level (as stored on the node, NodeSpec::mixGains), its balance on a stereo
    // node, and B's polarity. The defaults sum the two paths as they always were.
    if (typeId == "utility.merge")
        return {{"level_a", "linear", -mergeLevelMaximum, mergeLevelMaximum, 1, 1, 64, false},
                {"level_b", "linear", -mergeLevelMaximum, mergeLevelMaximum, 1, 1, 64, false},
                {"pan_a", "%", -100, 100, 0, 1, 64, false}, {"pan_b", "%", -100, 100, 0, 1, 64, false},
                {"invert_b", "choice", 0, 1, 0, 1, 0, true}};
    if (typeId == "utility.output") // The OUT's jacks: as a stereo pair or both the mono sum; muted.
        return {{"channel", "choice", 0, 1, 0, 1, 0, true}, {"mute", "choice", 0, 1, 0, 1, 0, true}};
    if (typeId == "utility.input")
        return {{"channel", "choice", 0, 3, 3, 1, 0, true}, // Left, Right, Average, Stereo.
                {"threshold", "dB", inputGateOffDb, inputGateTopDb, inputGateOffDb, 1, 0, false}};
    if (typeId == "dynamics.gate")
        return {{"mode", "choice", 0, 1, 1, 1, 0, true}, // Gate, Expander.
                {"threshold", "dB", -90, 0, -55, 1, 0, false}, {"ratio", "ratio", 1, 20, 4, 1, 0, false},
                {"attack", "ms", .1f, 100, 2, 1, 0, false}, {"hold", "ms", 0, 1000, 40, 1, 0, false},
                {"release", "ms", 1, 3000, 150, 1, 0, false}, bypass};
    if (typeId == "filter.basic")
        return {{"type", "choice", 0, 4, 0, 1, 0, true}, // Low-pass, High-pass, Band-pass, Low shelf, High shelf.
                {"freq", "Hz", 20, 20000, 1000, 1, 64, false, true},
                {"q", "ratio", .25f, 16, .70710678f, 1, 64, false},
                {"gain", "dB", -18, 18, 0, 1, 64, false}, bypass};
    const auto division = [&](float initial) {
        return ParameterDefinition{"division", "choice", 0, static_cast<float>(delayDivisionBeats.size() - 1), initial, 1, 0, true};
    };
    if (typeId == "delay.multitap") {
        std::vector<ParameterDefinition> out;
        for (std::size_t t = 0; t < 4; ++t) {
            const auto tap = "t" + std::to_string(t + 1) + "_";
            out.push_back({tap + "on", "choice", 0, 1, t == 0 ? 1.f : 0.f, 1, 0, true}); // Off, On.
            out.push_back({tap + "time", "ms", 1, static_cast<float>(multitapMaximumMs), multitapDefaultMs[t], 1, 0, false});
            out.push_back({tap + "division", "choice", 0, static_cast<float>(delayDivisionBeats.size() - 1),
                           static_cast<float>(multitapDefaultDivision[t]), 1, 0, true});
            out.push_back({tap + "level", "dB", volumeMuteDb, 0, -6, 1, 64, false});
            out.push_back({tap + "pan", "%", -100, 100, 0, 1, 64, false});
            out.push_back({tap + "feedback", "%", 0, 90, 0, 1, 64, false});
        }
        out.push_back({"sync", "choice", 0, 1, 0, 1, 0, true}); // Free, Sync.
        out.push_back({"mix", "%", 0, 100, 25, 1, 64, false});
        out.push_back(bypass);
        return out;
    }
    if (typeId == "delay.tentap")
        return {{"taps", "count", 1, 10, 5, 1, 0, true},
                {"spacing", "ms", 10, 500, 120, 1, 0, false},
                {"sync", "choice", 0, 1, 0, 1, 0, true}, division(3),
                {"distribution", "choice", 0, 2, 0, 1, 0, true}, // Even, Accelerating, Decelerating.
                {"first", "dB", -60, 0, -3, 1, 0, false},
                {"decay", "dB", 0, 12, 2, 1, 0, false},
                {"pan_mode", "choice", 0, 2, 1, 1, 0, true}, // Centre, Alternate, Left to right.
                {"mix", "%", 0, 100, 25, 1, 64, false}, bypass};
    if (typeId == "delay.dense")
        return {{"taps", "count", 2, 64, 16, 1, 0, true},
                {"span", "ms", 10, static_cast<float>(denseMaximumMs), 150, 1, 0, false},
                {"spacing", "choice", 0, 2, 0, 1, 0, true}, // Even, Dense first, Dense last.
                {"last", "dB", -60, 0, -18, 1, 0, false},
                {"width", "%", 0, 100, 50, 1, 0, false},
                {"mix", "%", 0, 100, 25, 1, 64, false}, bypass};
    if (typeId == "delay.matrix")
        return {{"time", "ms", 10, static_cast<float>(matrixMaximumMs), 300, 1, 0, false},
                {"ratio_2", "%", 25, 150, 75, 1, 0, false},
                {"ratio_3", "%", 25, 150, 90, 1, 0, false},
                {"ratio_4", "%", 25, 150, 110, 1, 0, false},
                {"diffusion", "%", 0, 100, 35, 1, 64, false},
                {"feedback", "%", 0, 95, 40, 1, 64, false},
                {"pitch", "st", -12, 12, 0, 1, 0, false},
                {"high_cut", "Hz", 1000, 20000, 8000, 1, 0, false, true},
                {"mix", "%", 0, 100, 25, 1, 64, false}, bypass};
    if (typeId == "modulation.ring")
        return {{"freq", "Hz", .1f, 2000, 100, 1, 0, false, true}, {"mix", "%", 0, 100, 50, 1, 64, false},
                {"level", "dB", -60, 12, 0, 1, 64, false}, bypass};
    if (typeId == "modulation.rotary")
        return {{"speed", "choice", 0, 2, 0, 1, 0, true}, // Slow, Fast, Brake.
                {"slow", "Hz", .1f, 2, .8f, 1, 0, false}, {"fast", "Hz", 2, 10, 6, 1, 0, false},
                {"bass_ratio", "%", 50, 120, 85, 1, 0, false},
                {"accel", "s", .1f, 10, 1.5f, 1, 0, false}, {"decel", "s", .1f, 10, 2.5f, 1, 0, false},
                {"crossover", "Hz", 300, 1500, 800, 1, 0, false, true},
                {"width", "%", 0, 100, 75, 1, 64, false}, bypass};
    if (typeId == "filter.resonator") {
        // Two whole voices a knob page, then tuning, decay and mix.
        std::vector<ParameterDefinition> out;
        for (std::size_t v = 0; v < resonatorVoices; ++v) {
            const auto voice = "v" + std::to_string(v + 1) + "_";
            out.push_back({voice + "freq", "Hz", 55, 3520, resonatorDefaultHz[v], 1, 0, false, true});
            out.push_back({voice + "note", "choice", 0, 72, static_cast<float>(resonatorDefaultNote[v]), 1, 0, true});
            out.push_back({voice + "level", "dB", volumeMuteDb, 0, v == 0 ? -6.f : volumeMuteDb, 1, 64, false});
        }
        out.push_back({"tuning", "choice", 0, 1, 1, 1, 0, true}); // Frequency, Note.
        out.push_back({"decay", "s", .05f, 8, 1, 1, 0, false});
        out.push_back({"mix", "%", 0, 100, 25, 1, 64, false});
        out.push_back(bypass);
        return out;
    }
    if (typeId == "dynamics.multiband") {
        std::vector<ParameterDefinition> out{{"low_x", "Hz", 40, 1500, 140, 1, 0, false, true},
                                             {"high_x", "Hz", 300, 12000, 2500, 1, 0, false, true}};
        for (const auto *band : {"l_", "m_", "h_"}) {
            const std::string b = band;
            out.push_back({b + "threshold", "dB", -80, 0, -18, 1, 0, false});
            out.push_back({b + "ratio", "ratio", 1, 20, 1, 1, 0, false});
            out.push_back({b + "attack", "ms", .1f, 200, 20, 1, 0, false});
            out.push_back({b + "release", "ms", 5, 2000, 120, 1, 0, false});
        }
        out.push_back(bypass);
        return out;
    }
    if (typeId == "distortion.dynamic")
        return {{"drive", "ratio", 0, 10, 2, 1, 0, false}, {"response", "%", 0, 100, 50, 1, 0, false},
                {"level", "dB", -60, 12, 0, 1, 64, false}, bypass};
    if (typeId == "stereo.enhancer")
        return {{"width", "%", 0, 200, 100, 1, 64, false}, {"balance", "%", -100, 100, 0, 1, 64, false},
                {"mix", "%", 0, 100, 100, 1, 64, false}, bypass};
    if (typeId == "volume.pan")
        return {{"volume", "dB", volumeMuteDb, 12, 0, 1, 0, false}, {"pan", "%", -100, 100, 0, 1, 64, false},
                {"pedal", "%", 0, 100, 100, 1, 0, false}, {"heel", "dB", volumeMuteDb, 12, volumeMuteDb, 1, 0, false},
                {"toe", "dB", volumeMuteDb, 12, 0, 1, 0, false},
                {"curve", "choice", 0, 1, 1, 1, 0, true}, bypass}; // Linear gain, Log volume.
    if (typeId == "filter.wah")
        return {{"position", "%", 0, 100, 50, 1, 64, false},
                {"heel", "Hz", 100, 4000, 350, 1, 64, false, true},
                {"toe", "Hz", 100, 4000, 2200, 1, 64, false, true},
                {"q", "ratio", .5f, 12, 3, 1, 64, false},
                {"auto", "choice", 0, 2, 0, 1, 0, true}, // Off, Heel, Motion.
                {"threshold", "%", 1, 20, 5, 1, 0, false},
                {"wait", "ms", 50, 2000, 300, 1, 0, false}, bypass};
    if (typeId == "filter.formant")
        return {{"vowel_a", "choice", 0, 4, 0, 1, 0, true}, // A, E, I, O, U.
                {"vowel_b", "choice", 0, 4, 2, 1, 0, true},
                {"position", "%", 0, 100, 0, 1, 64, false},
                {"mix", "%", 0, 100, 75, 1, 64, false}, bypass};
    if (typeId == "eq.graphic") {
        std::vector<ParameterDefinition> out;
        for (const auto id : geqIds) out.push_back({std::string{id}, "dB", -12, 12, 0, 1, 64, false});
        out.push_back({"level", "dB", -24, 12, 0, 1, 64, false});
        out.push_back(bypass);
        return out;
    }
    if (typeId == "eq.parametric") {
        std::vector<ParameterDefinition> out;
        for (std::size_t b = 0; b < peqBands; ++b) {
            const auto band = "b" + std::to_string(b + 1) + "_";
            out.push_back({band + "on", "choice", 0, 1, 1, 1, 0, true});    // Off, On.
            out.push_back({band + "type", "choice", 0, 4, 0, 1, 0, true});  // Peak ... Low-pass.
            out.push_back({band + "freq", "Hz", 20, 20000, peqDefaultHz[b], 1, 64, false, true});
            out.push_back({band + "q", "ratio", .2f, 16, 1, 1, 64, false});
            out.push_back({band + "gain", "dB", -18, 18, 0, 1, 64, false});
            out.push_back({band + "slope", "choice", 0, 1, 0, 1, 0, true}); // 12, 24 dB/oct.
        }
        out.push_back(bypass);
        return out;
    }
    if (typeId == "dynamics.compressor")
        return {{"threshold", "dB", -80, 0, -18, 1, 0, false}, {"ratio", "ratio", 1, 20, 3, 1, 0, false},
                {"attack", "ms", .1f, 200, 20, 1, 0, false}, {"release", "ms", 5, 2000, 100, 1, 0, false},
                {"makeup", "dB", -24, 24, 0, 1, 64, false}, bypass};
    // Drive models (parameter index): drive 0-10, low cut (off at 20 Hz), tone 0-100 % dark to
    // bright, level -60..+24 dB. The drive starts where each model sits best.
    // The catalogue models start at their own Drive, Tone and Level.
    if (const auto *d = findDriveModel(typeId))
        return std::vector<ParameterDefinition>{
            {"drive", "ratio", 0, 10, d->drive, 1, 64, false},
            {"low_cut", "Hz", static_cast<float>(driveLowCutOffHz), 1000, static_cast<float>(driveLowCutOffHz), 1, 0, false},
            {"tone", "%", 0, 100, d->tone, 1, 0, false},
            {"level", "dB", driveLevelMinimumDb, driveLevelMaximumDb, d->level, 1, 64, false}, driveInput, bypass};
    if (typeId == "modulation.chorus")
        return {{"voices", "count", 1, 4, 2, 1, 0, true}, {"rate", "Hz", .05f, 10, .6f, 1, 0, false},
                {"depth", "%", 0, 100, 25, 1, 64, false}, {"phase", "°", 0, 180, 90, 1, 0, false},
                {"mix", "%", 0, 100, 25, 1, 64, false}, bypass};
    if (typeId == "modulation.tremolo")
        return {{"mode", "choice", 0, 1, 0, 1, 0, true}, // Tremolo, Auto-pan.
                {"rate", "Hz", .05f, 20, 4, 1, 0, false},
                {"waveform", "choice", 0, 2, 0, 1, 0, true}, // Sine, Triangle, Square.
                {"depth", "%", 0, 100, 50, 1, 64, false}, {"phase", "°", 0, 180, 0, 1, 0, false}, bypass};
    if (const auto *m = findModulationModel(typeId)) { // A catalogue chorus, vibrato or flanger: its own defaults.
        if (m->kind == 1)
            return {{"delay", "ms", .2f, static_cast<float>(flangerMaximumMs), m->delayMs, 1, 64, false},
                    {"rate", "Hz", .02f, 10, m->rate, 1, 0, false}, {"depth", "%", 0, 100, m->depth, 1, 64, false},
                    {"feedback", "%", -95, 95, m->feedback, 1, 64, false}, {"mix", "%", 0, 100, m->mix, 1, 64, false}, bypass};
        return {{"voices", "count", 1, 8, m->voices, 1, 0, true}, {"rate", "Hz", .05f, 10, m->rate, 1, 0, false},
                {"depth", "%", 0, 100, m->depth, 1, 64, false}, {"phase", "°", 0, 180, m->phase, 1, 0, false},
                {"mix", "%", 0, 100, m->mix, 1, 64, false}, bypass};
    }
    // 3C: the one-knob phasers (Speed; the mix on the Expert page) and the vibe ones (Speed,
    // Intensity, Chorus / Vibrato, Volume). Their other settings stay the model's own.
    if (const auto *m = findPhaserModel(typeId); m && phaserPanel(*m) == PhaserPanel::oneKnob)
        return {{"speed", "Hz", .05f, 10, m->rate, 1, 0, false}, {"ex_mix", "%", 0, 100, m->mix, 1, 64, false}, bypass};
    if (const auto *m = findPhaserModel(typeId); m && phaserPanel(*m) == PhaserPanel::vibe)
        return {{"speed", "Hz", .05f, 10, m->rate, 1, 0, false}, {"intensity", "%", 0, 100, m->depth, 1, 64, false},
                {"mode", "choice", 0, 1, 0, 1, 0, true}, {"volume", "dB", -24, 12, 0, 1, 64, false}, bypass};
    if (const auto *m = findPhaserModel(typeId))
        return {{"stages", "choice", 0, 4, m->stages, 1, 0, true},
                {"rate", "Hz", .05f, 10, m->rate, 1, 0, false}, {"centre", "Hz", 100, 4000, m->centre, 1, 0, false},
                {"depth", "%", 0, 100, m->depth, 1, 64, false}, {"feedback", "%", -90, 90, m->feedback, 1, 64, false},
                {"mix", "%", 0, 100, m->mix, 1, 64, false}, bypass};
    if (typeId == "modulation.phaser")
        return {{"stages", "choice", 0, 4, 1, 1, 0, true}, // 2, 4, 6, 8, 12.
                {"rate", "Hz", .05f, 10, .4f, 1, 0, false}, {"centre", "Hz", 100, 4000, 800, 1, 0, false},
                {"depth", "%", 0, 100, 60, 1, 64, false}, {"feedback", "%", -90, 90, 20, 1, 64, false},
                {"mix", "%", 0, 100, 50, 1, 64, false}, bypass};
    if (typeId == "modulation.flanger")
        return {{"delay", "ms", .2f, static_cast<float>(flangerMaximumMs), 3, 1, 64, false},
                {"rate", "Hz", .02f, 10, .2f, 1, 0, false}, {"depth", "%", 0, 100, 40, 1, 64, false},
                {"feedback", "%", -95, 95, 25, 1, 64, false}, {"mix", "%", 0, 100, 50, 1, 64, false}, bypass};
    // A catalogue reverb: its space is fixed (no type); it starts at its own settings. 3C: the
    // springs' and plates' own panels.
    if (const auto *r = findReverbModel(typeId); r && reverbPanel(r) == ReverbPanel::spring)
        return {{"dwell", "ratio", 0, 10, 5, 1, 64, false}, {"tone", "%", 0, 100, 61, 1, 64, false},
                {"decay", "s", .2f, 20, r->decay, 1, 0, false}, {"mix", "%", 0, 100, r->mix, 1, 64, false},
                {"ex_predelay", "ms", 0, static_cast<float>(reverbPredelayMaximumMs), r->predelay, 1, 0, false},
                {"ex_damping", "%", 0, 100, r->damping, 1, 0, false},
                {"ex_low_cut", "Hz", static_cast<float>(reverbLowCutOffHz), 500, r->lowCut, 1, 0, false}, bypass};
    if (const auto *r = findReverbModel(typeId); r && reverbPanel(r) == ReverbPanel::plate)
        return {{"predelay", "ms", 0, static_cast<float>(reverbPredelayMaximumMs), r->predelay, 1, 0, false},
                {"decay", "s", .2f, 20, r->decay, 1, 0, false}, {"damping", "%", 0, 100, r->damping, 1, 0, false},
                {"low_cut", "Hz", static_cast<float>(reverbLowCutOffHz), 500, r->lowCut, 1, 0, false},
                {"mix", "%", 0, 100, r->mix, 1, 64, false}, bypass};
    if (const auto *r = findReverbModel(typeId))
        return {{"predelay", "ms", 0, static_cast<float>(reverbPredelayMaximumMs), r->predelay, 1, 0, false},
                {"decay", "s", .2f, 20, r->decay, 1, 0, false}, {"damping", "%", 0, 100, r->damping, 1, 0, false},
                {"early", "dB", reverbEarlyOffDb, 0, r->early, 1, 64, false},
                {"low_cut", "Hz", static_cast<float>(reverbLowCutOffHz), 500, r->lowCut, 1, 0, false},
                {"mix", "%", 0, 100, r->mix, 1, 64, false}, bypass};
    if (typeId == "reverb.room")
        return {{"type", "choice", 0, 3, 0, 1, 0, true}, // Room, Hall, Plate, Spring.
                {"predelay", "ms", 0, static_cast<float>(reverbPredelayMaximumMs), 20, 1, 0, false},
                {"decay", "s", .2f, 20, 1.8f, 1, 0, false}, {"damping", "%", 0, 100, 45, 1, 0, false},
                {"early", "dB", reverbEarlyOffDb, 0, -9, 1, 64, false},
                {"low_cut", "Hz", static_cast<float>(reverbLowCutOffHz), 500, 100, 1, 0, false},
                {"mix", "%", 0, 100, 20, 1, 64, false}, bypass};
    if (const auto *d = findDelayModel(typeId)) { // A catalogue delay: delay.digital's controls, its own defaults.
        std::vector<ParameterDefinition> out{{"mode", "choice", 0, 1, 0, 1, 0, true},
                {"time", "ms", 1, static_cast<float>(delayMaximumMs), d->time, 1, 0, false},
                {"division", "choice", 0, static_cast<float>(delayDivisionBeats.size() - 1), 2, 1, 0, true},
                {"feedback", "%", 0, 98, d->feedback, 1, 64, false},
                {"high_cut", "Hz", 200, static_cast<float>(delayHighCutOffHz), d->highCut, 1, 0, false},
                {"mix", "%", 0, 100, d->mix, 1, 64, false}};
        switch (delayExtras(*d)) { // 3C: the models' own extra controls.
        case DelayExtras::tape:
            out.push_back({"wow_flutter", "%", 0, 100, 50, 1, 64, false});
            out.push_back({"saturation", "ratio", 0, 10, d->drive, 1, 64, false});
            break;
        case DelayExtras::modulated:
            out.push_back({"mod_rate", "Hz", .05f, 10, d->modRateHz, 1, 64, false});
            out.push_back({"mod_depth", "ms", 0, 5, d->modDepthMs, 1, 64, false});
            break;
        case DelayExtras::ducking:
            out.push_back({"threshold", "dB", -60, 0, -20, 1, 64, false});
            out.push_back({"ducking", "%", 0, 100, d->duck * 100, 1, 64, false});
            break;
        case DelayExtras::none: break;
        }
        out.push_back(bypass);
        return out;
    }
    if (typeId == "delay.digital")
        return {{"mode", "choice", 0, 1, 0, 1, 0, true}, // Free, Sync.
                {"time", "ms", 1, static_cast<float>(delayMaximumMs), 375, 1, 0, false},
                {"division", "choice", 0, static_cast<float>(delayDivisionBeats.size() - 1), 2, 1, 0, true},
                {"feedback", "%", 0, 98, 30, 1, 64, false},
                {"high_cut", "Hz", 200, static_cast<float>(delayHighCutOffHz), 6000, 1, 0, false},
                {"mix", "%", 0, 100, 20, 1, 64, false}, bypass};
    return {};
}

std::span<const std::string_view> effectParameterChoices(std::string_view typeId,
                                                         std::string_view parameterId) {
    if (isTopologyEffect(typeId)) return topologyEffectChoices(parameterId);
    if (const auto *preset = findPresetModel(typeId)) return effectParameterChoices(preset->base, parameterId);
    static constexpr std::array<std::string_view, 2> delayMode{"Free", "Sync"};
    static constexpr std::array<std::string_view, delayDivisionBeats.size()> delayDivision{
        "1/16", "1/8", "1/8 dotted", "1/4", "1/2", "1/8 triplet"};
    static constexpr std::array<std::string_view, 2> gateMode{"Gate", "Expander"};
    static constexpr std::array<std::string_view, 5> phaserStages{"2", "4", "6", "8", "12"};
    static constexpr std::array<std::string_view, 2> tremoloMode{"Tremolo", "Auto-pan"};
    static constexpr std::array<std::string_view, 3> tremoloWave{"Sine", "Triangle", "Square"};
    static constexpr std::array<std::string_view, 2> driveInput{"Instrument", "Line"};
    static constexpr std::array<std::string_view, 4> inputChannel{"Left", "Right", "Average", "Stereo"};
    static constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
    static constexpr std::array<std::string_view, 2> outputChannel{"Stereo", "Mono"};
    static constexpr std::array<std::string_view, 5> peqType{"Peak", "Low shelf", "High shelf", "High-pass", "Low-pass"};
    static constexpr std::array<std::string_view, 2> peqSlope{"12 dB/oct", "24 dB/oct"};
    static constexpr std::array<std::string_view, 5> filterType{"Low-pass", "High-pass", "Band-pass", "Low shelf",
                                                                "High shelf"};
    if (typeId == "filter.basic" && parameterId == "type") return filterType;
    static constexpr std::array<std::string_view, 2> polarity{"Normal", "Inverted"};
    static constexpr std::array<std::string_view, 2> pickup{"Single", "Dual"};
    const bool cab = typeId == "cab.ir" || findCabModel(typeId);
    if (cab && (parameterId == "a_polarity" || parameterId == "b_polarity")) return polarity;
    if (cab && parameterId == "mode") return pickup;
    if (findCabModel(typeId) && (parameterId == "mic_a" || parameterId == "mic_b")) return cabMicNames;
    static constexpr std::array<std::string_view, 3> speakerLoad{"Flat", "Open back", "Closed back"};
    if (isTopologyHead(typeId)) return topologyHeadChoices(parameterId);
    if (isTopologyDrive(typeId)) return topologyDriveChoices(parameterId);
    if (typeId.rfind("head.", 0) == 0) {
        if (parameterId == "bright" || parameterId == "power") return offOn;
        if (parameterId == "speaker") return speakerLoad;
    }
    static constexpr std::array<std::string_view, 3> crossoverSlope{"12 dB/oct", "24 dB/oct", "48 dB/oct"};
    if (typeId == "routing.crossover" && parameterId == "slope") return crossoverSlope;
    static constexpr std::array<std::string_view, 4> multiplexerInput{"A", "B", "C", "D"};
    if (typeId == "routing.multiplexer" && parameterId == "select") return multiplexerInput;
    if ((typeId == "routing.send" || typeId == "routing.return") && parameterId == "pair") return multiplexerInput;
    static constexpr std::array<std::string_view, 3> pitchMode{"Fixed", "Detune", "Harmony"};
    static constexpr std::array<std::string_view, 12> keys{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    static constexpr std::array<std::string_view, 2> scaleNames{"Major", "Natural minor"};
    static constexpr std::array<std::string_view, 13> intervals{"7th below", "6th below", "5th below", "4th below", "3rd below",
                                                                "2nd below", "Unison", "2nd above", "3rd above", "4th above",
                                                                "5th above", "6th above", "7th above"};
    static constexpr std::array<std::string_view, 2> toneSmoothing{"1/3 octave", "1 octave"};
    if (typeId == "eq.tonematch" && parameterId == "smoothing") return toneSmoothing;
    static constexpr std::array<std::string_view, 3> vocoderBands{"8", "16", "24"};
    if (typeId == "pitch.vocoder" && parameterId == "bands") return vocoderBands;
    static constexpr std::array<std::string_view, 4> waves{"Sine", "Triangle", "Saw", "Square"};
    static constexpr std::array<std::string_view, 2> synthSource{"Track", "Fixed"};
    if (typeId == "pitch.synth") {
        if (parameterId == "source") return synthSource;
        if (parameterId.size() > 3 && parameterId.substr(2) == "_wave") return waves;
    }
    if (typeId == "pitch.shifter") {
        if (parameterId == "mode") return pitchMode;
        if (parameterId == "key") return keys;
        if (parameterId == "scale") return scaleNames;
        if (parameterId == "interval") return intervals;
    }
    static constexpr std::array<std::string_view, 3> rtaChannel{"Left", "Right", "Both"};
    static constexpr std::array<std::string_view, 2> rtaAxis{"Log", "Linear"};
    static constexpr std::array<std::string_view, 3> rtaHold{"Off", "1 s", "Hold"};
    if (typeId == "analysis.rta") {
        if (parameterId == "channel") return rtaChannel;
        if (parameterId == "axis") return rtaAxis;
        if (parameterId == "hold") return rtaHold;
    }
    static constexpr std::array<std::string_view, 3> irChannel{"Left", "Right", "Match"};
    if (typeId == "ir.player" && parameterId == "channel") return irChannel;
    static constexpr std::array<std::string_view, 3> wahAuto{"Off", "Heel", "Motion"};
    static constexpr std::array<std::string_view, 5> vowels{"A", "E", "I", "O", "U"};
    if (typeId == "filter.wah" && parameterId == "auto") return wahAuto;
    static constexpr std::array<std::string_view, 2> volumeCurve{"Linear gain", "Log volume"};
    if (typeId == "volume.pan" && parameterId == "curve") return volumeCurve;
    static constexpr std::array<std::string_view, 4> reverbType{"Room", "Hall", "Plate", "Spring"};
    if (typeId == "reverb.room" && parameterId == "type") return reverbType;
    static constexpr std::array<std::string_view, 3> rotarySpeed{"Slow", "Fast", "Brake"};
    static constexpr std::array<std::string_view, 2> resonatorTuning{"Frequency", "Note"};
    static constexpr std::array<std::string_view, 73> noteNames{"A1", "A#1", "B1", "C2", "C#2", "D2", "D#2", "E2", "F2", "F#2", "G2", "G#2", "A2", "A#2", "B2", "C3", "C#3", "D3", "D#3", "E3", "F3", "F#3", "G3", "G#3", "A3", "A#3", "B3", "C4", "C#4", "D4", "D#4", "E4", "F4", "F#4", "G4", "G#4", "A4", "A#4", "B4", "C5", "C#5", "D5", "D#5", "E5", "F5", "F#5", "G5", "G#5", "A5", "A#5", "B5", "C6", "C#6", "D6", "D#6", "E6", "F6", "F#6", "G6", "G#6", "A6", "A#6", "B6", "C7", "C#7", "D7", "D#7", "E7", "F7", "F#7", "G7", "G#7", "A7"};
    if (typeId == "modulation.rotary" && parameterId == "speed") return rotarySpeed;
    if (typeId == "filter.resonator" && parameterId == "tuning") return resonatorTuning;
    if (typeId == "filter.resonator" && parameterId.size() > 3 && parameterId.substr(3) == "note") return noteNames;
    static constexpr std::array<std::string_view, 2> freeSync{"Free", "Sync"};
    static constexpr std::array<std::string_view, 3> tenTapDistribution{"Even", "Accelerating", "Decelerating"};
    static constexpr std::array<std::string_view, 3> tenTapPan{"Centre", "Alternate", "Left to right"};
    static constexpr std::array<std::string_view, 3> denseSpacing{"Even", "Dense first", "Dense last"};
    if ((typeId == "delay.multitap" || typeId == "delay.tentap") && parameterId == "sync") return freeSync;
    if ((typeId == "delay.multitap" && parameterId.size() > 3 && parameterId.substr(3) == "division") ||
        (typeId == "delay.tentap" && parameterId == "division"))
        return delayDivision;
    if (typeId == "delay.multitap" && parameterId.size() > 3 && parameterId.substr(3) == "on") return offOn;
    if (typeId == "delay.tentap" && parameterId == "distribution") return tenTapDistribution;
    if (typeId == "delay.tentap" && parameterId == "pan_mode") return tenTapPan;
    if (typeId == "delay.dense" && parameterId == "spacing") return denseSpacing;
    if (typeId == "filter.formant" && (parameterId == "vowel_a" || parameterId == "vowel_b")) return vowels;
    if (typeId == "eq.parametric" && parameterId.size() > 3) {
        const auto name = parameterId.substr(3);
        if (name == "on") return offOn;
        if (name == "type") return peqType;
        if (name == "slope") return peqSlope;
    }
    if (typeId == "utility.input" && parameterId == "channel") return inputChannel;
    if (typeId == "utility.output" && parameterId == "channel") return outputChannel;
    if (typeId == "utility.output" && parameterId == "mute") return offOn;
    static constexpr std::array<std::string_view, 3> splitMode{"Balance", "A/B", "Crossover"};
    if (typeId == "utility.split" && parameterId == "mode") return splitMode;
    if (typeId == "utility.merge" && parameterId == "invert_b") return offOn;
    const bool delay = typeId == "delay.digital" || findDelayModel(typeId);
    if (delay && parameterId == "mode") return delayMode;
    if (delay && parameterId == "division") return delayDivision;
    if (typeId == "dynamics.gate" && parameterId == "mode") return gateMode;
    if ((typeId == "modulation.phaser" || findPhaserModel(typeId)) && parameterId == "stages") return phaserStages;
    static constexpr std::array<std::string_view, 2> vibeMode{"Chorus", "Vibrato"};
    if (const auto *m = findPhaserModel(typeId); m && phaserPanel(*m) == PhaserPanel::vibe && parameterId == "mode") return vibeMode;
    if (typeId == "modulation.tremolo" && parameterId == "mode") return tremoloMode;
    if (typeId == "modulation.tremolo" && parameterId == "waveform") return tremoloWave;
    if (typeId.starts_with("drive.") && parameterId == "input") return driveInput;
    return {};
}

ModuleDefinition makeAmpPanel(std::uint32_t channels, const ProcessSpec &spec, ModuleDefinition inner) {
    const auto &d = inner.descriptor;
    if (!inner.processor || channels == 0 || channels > maxChannels || spec.maxBlockFrames == 0 ||
        d.inputs.size() != 1 || d.outputs.size() != 1 || d.inputs[0].channels != channels ||
        d.outputs[0].channels != channels)
        throw std::invalid_argument("amp panel needs one input and one output of the node's width");
    ModuleDescriptor descriptor = d;
    for (auto &definition : effectParameters("amp.nam.lstm"))
        if (definition.id != "bypass") descriptor.parameters.push_back(std::move(definition));
    return {std::move(descriptor), std::make_unique<AmpPanel>(channels, spec, std::move(inner.processor))};
}
ModuleDefinition makeToneMatchModule(const NodeSpec &node, const ProcessSpec &spec, std::shared_ptr<ToneMatchStatus> status) {
    if (node.channels != 1 && node.channels != 2) throw std::invalid_argument("tone match takes one or two channels");
    ModuleDescriptor descriptor;
    for (const auto port : effectPorts("eq.tonematch").inputs) descriptor.inputs.push_back({std::string(port), node.channels, PortKind::audio});
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.parameters = effectParameters("eq.tonematch");
    return {std::move(descriptor), std::make_unique<ToneMatch>(node, spec, std::move(status))};
}
ModuleDefinition makeLooperModule(const NodeSpec &node, const ProcessSpec &spec, std::shared_ptr<LooperStatus> status) {
    if (node.channels != 1 && node.channels != 2) throw std::invalid_argument("the looper takes one or two channels");
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.parameters = effectParameters("tool.looper");
    return {std::move(descriptor), std::make_unique<Looper>(node, spec, std::move(status))};
}
double peqBandResponseDb(const PeqBand &band, double sampleRate, double hz) {
    if (!band.on || !(sampleRate > 0)) return 0;
    Biquad first, second;
    // As the module designs it: its parameters' ranges, its frequency limit.
    designPeqBand(first, second, std::clamp(band.type, 0, 4), band.slope ? 1 : 0, sampleRate,
                  std::min(std::clamp(band.hz, 20.0, 20000.0), sampleRate * 0.45), std::clamp(band.q, .2, 16.0),
                  std::clamp(band.gainDb, -18.0, 18.0));
    const auto power = [w = 2 * std::numbers::pi * hz / sampleRate](const Biquad &b) {
        const std::complex<double> z = std::polar(1.0, -w), z2 = z * z;
        return std::norm((b.b0 + b.b1 * z + b.b2 * z2) / (1.0 + b.a1 * z + b.a2 * z2));
    };
    double p = power(first);
    if ((band.type == 3 || band.type == 4) && band.slope) p *= power(second);
    return 10 * std::log10(std::max(p, 1e-30));
}
double peqResponseDb(std::span<const PeqBand> bands, double sampleRate, double hz) {
    double db = 0;
    for (const auto &band : bands) db += peqBandResponseDb(band, sampleRate, hz);
    return db;
}
ModuleDefinition makeParametricEqModule(const NodeSpec &node, const ProcessSpec &spec, std::shared_ptr<SignalTap> tap) {
    if (node.channels != 1 && node.channels != 2) throw std::invalid_argument("effects require one or two channels");
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.parameters = effectParameters("eq.parametric");
    return {std::move(descriptor), std::make_unique<ParametricEq>(node, spec, std::move(tap))};
}
ModuleDefinition makeRtaModule(const NodeSpec &node, const ProcessSpec &, std::shared_ptr<SignalTap> tap) {
    if (node.channels != 1 && node.channels != 2) throw std::invalid_argument("the analyser takes one or two channels");
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.parameters = effectParameters("analysis.rta");
    return {std::move(descriptor), std::make_unique<Rta>(node, std::move(tap))};
}
ModuleDefinition makeCabControls(std::uint32_t channels, const ProcessSpec &spec, ModuleDefinition mic,
                                 std::optional<ModuleDefinition> micB) {
    const auto &d = mic.descriptor;
    if (micB && (!micB->processor || micB->descriptor.inputs.size() != 1 || micB->descriptor.outputs.size() != 1 ||
                 micB->descriptor.inputs[0].channels != channels || micB->descriptor.outputs[0].channels != channels))
        throw std::invalid_argument("Cab microphone B needs one input and one output of the node's width");
    if (!mic.processor || channels == 0 || channels > maxChannels || spec.maxBlockFrames == 0 ||
        d.inputs.size() != 1 || d.outputs.size() != 1 || d.inputs[0].channels != channels ||
        d.outputs[0].channels != channels)
        throw std::invalid_argument("Cab controls need one input and one output of the node's width");
    ModuleDescriptor descriptor = d;
    for (auto &definition : effectParameters("cab.ir"))
        if (definition.id != "bypass") descriptor.parameters.push_back(std::move(definition));
    if (micB) descriptor.tailFrames = std::max(descriptor.tailFrames, micB->descriptor.tailFrames);
    return {std::move(descriptor), std::make_unique<CabControls>(channels, spec, std::move(mic.processor),
                                                                 micB ? std::move(micB->processor) : nullptr)};
}
std::uint64_t cabControlsStateSamples(std::uint32_t channels, const ProcessSpec &spec) {
    // Staging plus, per microphone, its output and delay line.
    return channels * (3ull * spec.maxBlockFrames +
                       2 * (static_cast<std::uint64_t>(std::ceil(cabDelayMaximumMs * 0.001 * spec.sampleRate)) + 2)) + 64;
}
std::uint64_t ampPanelStateSamples(std::uint32_t channels, const ProcessSpec &spec) {
    return 2ull * channels * spec.maxBlockFrames + 64;
}

// Modules with several ports: their ports from effectPorts, at the node's width.
template <class T> void addRouting(ModuleRegistry &registry, const char *typeId) {
    registry.add(typeId, [typeId](const NodeSpec &node, const ProcessSpec &spec) {
        if (node.channels != 1 && node.channels != 2)
            throw std::invalid_argument("routing modules require one or two channels");
        ModuleDescriptor descriptor;
        const auto ports = effectPorts(typeId);
        for (const auto port : ports.inputs) descriptor.inputs.push_back({std::string(port), node.channels, PortKind::audio});
        for (const auto port : ports.outputs) descriptor.outputs.push_back({std::string(port), node.channels, PortKind::audio});
        descriptor.parameters = effectParameters(typeId);
        return ModuleDefinition{std::move(descriptor), std::make_unique<T>(node, spec)};
    });
}

void registerEffects(ModuleRegistry &registry) {
    for (const auto &m : cabModels())
        registry.add(std::string(m.typeId), [&m](const NodeSpec &node, const ProcessSpec &spec) { return makeCatalogueCab(m.typeId, node, spec); },
                     [](const NodeSpec &node, const ProcessSpec &spec) { return catalogueCabStateSamples(node, spec); });
    registry.add("analysis.rta", [](const NodeSpec &node, const ProcessSpec &spec) { return makeRtaModule(node, spec, nullptr); });
    registry.add("tool.looper", [](const NodeSpec &node, const ProcessSpec &spec) { return makeLooperModule(node, spec, nullptr); },
                 [](const NodeSpec &node, const ProcessSpec &) {
                     return 2ull * node.channels * looperMaximumFrames; // The loop and its undo.
                 });
    // Not wrapped (the engine hands them the plan's buses); their bypass passes the signal on.
    addRouting<Send>(registry, "routing.send");
    addRouting<Return>(registry, "routing.return");
    addRouting<Vocoder>(registry, "pitch.vocoder");
    registry.add("eq.tonematch", [](const NodeSpec &node, const ProcessSpec &spec) { return makeToneMatchModule(node, spec, nullptr); });
    addRouting<Crossover>(registry, "routing.crossover");
    addRouting<Mixer>(registry, "routing.mixer");
    addRouting<Multiplexer>(registry, "routing.multiplexer");
    for (const auto set : {legacyHeadModels(), headModels()})
        for (const auto &model : set)
            registry.add(std::string(model.typeId), [&model](const NodeSpec &node, const ProcessSpec &spec) {
                if (node.channels != 1 && node.channels != 2)
                    throw std::invalid_argument("effects require one or two channels");
                ModuleDescriptor descriptor;
                descriptor.inputs = {{"in", node.channels, PortKind::audio}};
                descriptor.outputs = {{"out", node.channels, PortKind::audio}};
                if (isTopologyHead(model.typeId)) return makeTopologyHead(model.typeId, node, spec);
                descriptor.parameters = effectParameters(model.typeId);
                return ModuleDefinition{std::move(descriptor), std::make_unique<Head>(node, spec, model)};
            });
    add<PitchShift>(registry, "pitch.shifter", 1);
    add<Synth>(registry, "pitch.synth", 15); // The longest release (2 s) is a time constant.
    add<NoiseGate>(registry, "dynamics.gate", 0);
    add<Compressor>(registry, "dynamics.compressor", 0);
    add<Overdrive>(registry, "drive.overdrive", 0);
    add<ClassicDrive<DriveKind::midBoost>>(registry, "drive.mid_boost", 0);
    add<ClassicDrive<DriveKind::hardClip>>(registry, "drive.hard_clip", 0);
    add<ClassicDrive<DriveKind::fuzz>>(registry, "drive.fuzz", 0);
    for (const auto &model : driveModels()) // The catalogue drives (drive_topologies.hpp).
        registry.add(std::string(model.typeId), [&model](const NodeSpec &node, const ProcessSpec &spec) {
            return makeTopologyDrive(model.typeId, node, spec);
        });
    add<ParametricEq>(registry, "eq.parametric", 0);
    add<GraphicEq>(registry, "eq.graphic", 0);
    add<BasicFilter>(registry, "filter.basic", 0);
    add<Wah>(registry, "filter.wah", 0);
    add<Formant>(registry, "filter.formant", 0);
    add<MultibandCompressor>(registry, "dynamics.multiband", 0);
    add<DynamicDistortion>(registry, "distortion.dynamic", 0);
    add<StereoEnhancer>(registry, "stereo.enhancer", 0);
    add<VolumePan>(registry, "volume.pan", 0);
    // Tails: the longest line plus room for feedback to die away.
    add<MultitapDelay>(registry, "delay.multitap", 20, [](const NodeSpec &, const ProcessSpec &spec) {
        return static_cast<std::uint64_t>(4 * framesFor(multitapMaximumMs, spec.sampleRate));
    });
    add<TenTapDelay>(registry, "delay.tentap", 6, [](const NodeSpec &, const ProcessSpec &spec) {
        return static_cast<std::uint64_t>(framesFor(tenTapMaximumMs, spec.sampleRate));
    });
    add<RingModulator>(registry, "modulation.ring", 0);
    add<Rotary>(registry, "modulation.rotary", 0, [](const NodeSpec &, const ProcessSpec &spec) {
        return static_cast<std::uint64_t>(framesFor(rotaryHornDelayMs * 3, spec.sampleRate));
    });
    add<Resonator>(registry, "filter.resonator", 8);
    add<DenseDelay>(registry, "delay.dense", 5, [](const NodeSpec &, const ProcessSpec &spec) {
        return static_cast<std::uint64_t>(framesFor(denseMaximumMs, spec.sampleRate));
    });
    add<MatrixDelay>(registry, "delay.matrix", 30, [](const NodeSpec &, const ProcessSpec &spec) {
        std::uint64_t frames = 4 * (framesFor(matrixMaximumMs * 1.5, spec.sampleRate) +
                                    static_cast<std::size_t>(matrixPitchWindowMs * 0.001 * spec.sampleRate));
        for (const auto &pair : matrixDiffuserMs)
            for (const double ms : pair) frames += framesFor(ms, spec.sampleRate);
        return frames;
    });
    add<Chorus>(registry, "modulation.chorus", 1);
    const auto addModel = [&](std::string_view typeId, auto make, std::uint32_t tailSeconds, ModuleStateEstimator estimator) {
        registry.add(std::string(typeId), [typeId, make, tailSeconds](const NodeSpec &node, const ProcessSpec &spec) {
            if (node.channels != 1 && node.channels != 2)
                throw std::invalid_argument("effects require one or two channels");
            ModuleDescriptor descriptor;
            descriptor.inputs = {{"in", node.channels, PortKind::audio}};
            descriptor.outputs = {{"out", node.channels, PortKind::audio}};
            descriptor.parameters = effectParameters(typeId);
            descriptor.tailFrames = static_cast<std::uint32_t>(std::min(1'000'000.0, tailSeconds * spec.sampleRate));
            return ModuleDefinition{std::move(descriptor), make(node, spec)};
        }, std::move(estimator));
    };
    for (const auto set : {chorusModels(), flangerModels()})
        for (const auto &model : set)
            addModel(model.typeId, [&model](const NodeSpec &node, const ProcessSpec &spec) -> std::unique_ptr<Processor> {
                return std::make_unique<VoicedChorus>(node, spec, model);
            }, 1, [&model](const NodeSpec &node, const ProcessSpec &spec) {
                return static_cast<std::uint64_t>(node.channels) * voicedModulationFrames(spec, model) * (model.thruZero ? 2 : 1);
            });
    for (const auto &model : phaserModels())
        addModel(model.typeId, [&model](const NodeSpec &node, const ProcessSpec &spec) -> std::unique_ptr<Processor> {
            return std::make_unique<VoicedPhaser>(node, spec, model);
        }, 1, {});
    add<Tremolo>(registry, "modulation.tremolo", 0);
    add<Phaser>(registry, "modulation.phaser", 1);
    add<Flanger>(registry, "modulation.flanger", 1, [](const NodeSpec &node, const ProcessSpec &spec) {
        return static_cast<std::uint64_t>(node.channels) *
               (static_cast<std::uint64_t>(std::ceil(flangerMaximumMs * 2 * spec.sampleRate / 1000.0)) + 8);
    });
    for (const auto &model : reverbModels())
        registry.add(std::string(model.typeId), [&model](const NodeSpec &node, const ProcessSpec &spec) {
            if (node.channels != 1 && node.channels != 2)
                throw std::invalid_argument("effects require one or two channels");
            ModuleDescriptor descriptor;
            descriptor.inputs = {{"in", node.channels, PortKind::audio}};
            descriptor.outputs = {{"out", node.channels, PortKind::audio}};
            descriptor.parameters = effectParameters(model.typeId);
            descriptor.tailFrames = static_cast<std::uint32_t>(std::min(1'000'000.0, 20 * spec.sampleRate));
            return ModuleDefinition{std::move(descriptor), std::make_unique<Reverb>(node, spec, &model)};
        }, [&model](const NodeSpec &, const ProcessSpec &spec) { return reverbMemoryFrames(spec.sampleRate, &model); });
    add<Reverb>(registry, "reverb.room", 20, [](const NodeSpec &, const ProcessSpec &spec) {
        // What the constructor claims: lines for the longest type, all-passes, a pre-delay line
        // and six spring all-passes per channel.
        const double rate = spec.sampleRate;
        const double longest = *std::max_element(reverbTypeLines.begin(), reverbTypeLines.end());
        const double earliest = *std::max_element(reverbTypeEarly.begin(), reverbTypeEarly.end());
        std::uint64_t frames = 0;
        for (const double ms : reverbLineMs) frames += msFrames(ms * longest, rate);
        for (const double ms : reverbAllpassMs) frames += msFrames(ms, rate);
        frames += static_cast<std::uint64_t>(maxChannels) *
                  (msFrames(reverbPredelayMaximumMs + reverbEarlyMs.back() * earliest, rate) + 1 +
                   6 * msFrames(reverbSpringMs.back(), rate));
        return frames;
    });
    for (const auto &model : delayModels())
        registry.add(std::string(model.typeId), [&model](const NodeSpec &node, const ProcessSpec &spec) {
            if (node.channels != 1 && node.channels != 2)
                throw std::invalid_argument("effects require one or two channels");
            ModuleDescriptor descriptor;
            descriptor.inputs = {{"in", node.channels, PortKind::audio}};
            descriptor.outputs = {{"out", node.channels, PortKind::audio}};
            descriptor.parameters = effectParameters(model.typeId);
            descriptor.tailFrames = static_cast<std::uint32_t>(std::min(1'000'000.0, 10 * spec.sampleRate));
            return ModuleDefinition{std::move(descriptor), std::make_unique<VoicedDelay>(node, spec, model)};
        }, [&model](const NodeSpec &node, const ProcessSpec &spec) {
            std::uint64_t diffusers = 0;
            for (const double ms : voicedDelayDiffuserMs) diffusers += static_cast<std::uint64_t>(std::ceil(ms * spec.sampleRate / 1000.0)) + 4;
            return static_cast<std::uint64_t>(node.channels) * (voicedDelayFrames(spec, model) + diffusers);
        });
    add<DigitalDelay>(registry, "delay.digital", 10, [](const NodeSpec &node, const ProcessSpec &spec) {
        return static_cast<std::uint64_t>(node.channels) * delayLineFrames(spec);
    });
}

float fx::dbToGain(float db) noexcept { return std::pow(10.f, db / 20.f); }

} // namespace bessel
