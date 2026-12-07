#include "bessel/modules/cab_models.hpp"
#include "bessel/modules/cab.hpp"
#include "bessel/modules/effects.hpp"
#include "../effects/effect_core.hpp"
#include "convolution.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>

namespace bessel {
namespace {
using fx::Biquad;
using fx::Ramp;
using namespace cabdsp;

// clang-format off
constexpr std::array<CabModel, 14> catalogue{{
    // typeId, title, group, lowHz lowQ  resHz resDb resQ  dipHz dipDb  lmHz lmDb   pk1Hz pk1Db pk2Hz pk2Db notchHz notchDb rollHz slope ripple seed
    {"cab.m001", "01 1x12 Twd 5E2",    0, 95, .90f, 110, 3.0f, 1.5f, 160, -3.0f, 400, 1.0f,  2200, 3.0f, 4300, 4.0f, 3100, -4.0f, 5200, 30, 2.5f, 11},
    {"cab.m002", "02 1x12 Blkfce 64",  0, 90, .85f, 105, 2.5f, 1.4f, 170, -3.5f, 500, 0.0f,  2600, 3.0f, 5000, 4.5f, 3500, -3.0f, 5800, 28, 2.0f, 23},
    {"cab.m003", "03 1x12 Open V31",   0, 85, .90f, 115, 3.0f, 1.6f, 180, -3.0f, 450, 1.5f,  1900, 4.0f, 3800, 5.0f, 2700, -5.0f, 5000, 32, 3.0f, 37},
    {"cab.m004", "04 2x12 Voks Blue",  1, 80, .80f, 100, 3.0f, 1.3f, 150, -2.5f, 700, 1.5f,  2400, 4.5f, 4600, 3.0f, 3300, -3.0f, 5600, 30, 2.5f, 41},
    {"cab.m005", "05 2x12 Open 67",    1, 75, .80f,  95, 2.5f, 1.3f, 140, -2.5f, 400, 1.0f,  2100, 3.0f, 4200, 3.5f, 3000, -3.5f, 5400, 28, 2.0f, 53},
    {"cab.m006", "06 2x12 Closed V31", 1, 70, 1.1f, 105, 4.0f, 1.8f,   0,  0.0f, 300, 2.0f,  1900, 4.0f, 3700, 5.0f, 2600, -4.5f, 5000, 32, 2.5f, 67},
    {"cab.m007", "07 4x12 Grnbk 68",   2, 75, 1.2f,  95, 4.5f, 2.0f,   0,  0.0f, 250, 2.5f,  1700, 3.0f, 3000, 2.5f, 2400, -3.0f, 4400, 34, 2.0f, 71},
    {"cab.m008", "08 4x12 V31 Ovr",    2, 70, 1.2f, 100, 5.0f, 2.0f,   0,  0.0f, 280, 2.0f,  2000, 4.5f, 3900, 5.5f, 2800, -5.0f, 5000, 32, 2.5f, 83},
    {"cab.m009", "09 4x12 Brit T76",   2, 72, 1.15f,105, 4.0f, 1.8f,   0,  0.0f, 320, 1.5f,  2300, 3.5f, 4400, 4.0f, 3200, -3.0f, 5300, 30, 2.0f, 97},
    {"cab.m010", "10 4x12 Frdmn Mix",  2, 68, 1.2f,  98, 4.5f, 1.9f,   0,  0.0f, 260, 2.0f,  1800, 3.5f, 4000, 4.5f, 2700, -4.0f, 5100, 32, 2.5f, 101},
    {"cab.m011", "11 4x12 Mod Tight",  2, 65, 1.0f,  90, 3.0f, 1.6f,   0,  0.0f, 220, 1.0f,  2200, 3.0f, 4500, 3.5f, 3100, -2.5f, 5600, 34, 1.5f, 113},
    {"cab.m012", "12 1x15 Prtflx B16", 3, 45, 1.1f,  70, 4.0f, 1.6f,   0,  0.0f, 200, 2.0f,   900, 2.0f, 2000, 2.0f, 1500, -3.0f, 3200, 26, 1.5f, 127},
    {"cab.m013", "13 4x10 Mod Bass",   3, 50, 1.0f,  85, 3.5f, 1.5f,   0,  0.0f, 350, 1.0f,  1600, 3.0f, 3500, 4.0f, 2500, -3.0f, 4800, 26, 2.0f, 131},
    {"cab.m014", "14 8x10 Ampek SV7",  3, 40, 1.1f,  65, 4.0f, 1.5f,   0,  0.0f, 250, 2.5f,  1200, 2.5f, 2600, 3.0f, 1900, -3.0f, 4000, 28, 1.5f, 149},
}};
// clang-format on

// Microphone voicings (fixed biquads) and the proximity boost at 0 % Distance. Designs of a
// microphone type's character, not measurements of any particular microphone.
struct MicVoice {
    float hpHz, hpQ, peakHz, peakDb, peakQ, shelfHz, shelfDb, lpHz, proximityDb;
};
constexpr std::array<MicVoice, cabMicNames.size()> voices{{
    {90, .70f, 5500, 5.0f, 1.1f, 9000, -2.0f, 14000, 6.0f},  // Dynamic, presence peak.
    {60, .60f, 4200, 3.0f, .8f, 10000, 0.0f, 16000, 5.0f},   // Dynamic, flatter and wider.
    {30, .70f, 300, 1.5f, .8f, 5000, -7.0f, 15000, 8.0f},    // Ribbon, dark top.
    {45, .70f, 1200, 2.0f, 1.0f, 6000, -4.0f, 9500, 7.0f},   // Ribbon, smooth mids.
    {30, .70f, 3000, .5f, 1.0f, 10000, 2.0f, 20000, 4.0f},   // Condenser, open.
    {35, .70f, 3200, 2.0f, 1.0f, 9000, 3.0f, 20000, 4.0f},   // Condenser, bright.
}};

// ---------------------------------------------------------------- offline FFT (any power of two)
using Complex = std::complex<double>;
void fft(std::vector<Complex> &a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        auto bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t length = 2; length <= n; length *= 2) {
        const double angle = (inverse ? 2 : -2) * std::numbers::pi / static_cast<double>(length);
        const Complex step{std::cos(angle), std::sin(angle)};
        for (std::size_t start = 0; start < n; start += length) {
            Complex w{1, 0};
            for (std::size_t k = 0; k < length / 2; ++k, w *= step) {
                const auto even = a[start + k], odd = a[start + k + length / 2] * w;
                a[start + k] = even + odd;
                a[start + k + length / 2] = even - odd;
            }
        }
    }
    if (inverse) for (auto &v : a) v /= static_cast<double>(n);
}
std::size_t powerOfTwoAtLeast(std::size_t n) {
    std::size_t p = 1;
    while (p < n) p *= 2;
    return p;
}
// A minimum-phase spectrum from log magnitudes (natural log) of all n bins (symmetric).
std::vector<Complex> minimumPhaseSpectrum(const std::vector<double> &logMagnitude) {
    const auto n = logMagnitude.size();
    std::vector<Complex> c(n);
    for (std::size_t k = 0; k < n; ++k) c[k] = logMagnitude[k];
    fft(c, true); // Real cepstrum.
    for (std::size_t k = 1; k < n / 2; ++k) { c[k] *= 2; c[n - k] = 0; }
    fft(c, false);
    for (auto &v : c) v = std::exp(v);
    return c;
}

// The cone's magnitude (dB) at f: flat below the peaks, so the box biquads own the low end.
double coneDb(const CabModel &m, double f) {
    f = std::max(f, 1.0);
    const auto bump = [&](double centre, double db, double octaves) {
        if (centre <= 0) return 0.0;
        const double x = std::log2(f / centre) / octaves;
        return db * std::exp(-.5 * x * x);
    };
    double db = bump(m.peak1Hz, m.peak1Db, .35) + bump(m.peak2Hz, m.peak2Db, .3) + bump(m.notchHz, m.notchDb, .12);
    const double above = std::log2(f / m.rollHz) * 3;
    db -= m.rollSlope * (above > 30 ? above : std::log1p(std::exp(above))) / 3; // Soft knee into the slope.
    // The cone's fine structure: grows in from 1 kHz.
    const double octave = std::log2(f / 1000);
    if (octave > 0) {
        const double grow = std::min(1.0, octave / 2);
        const double phase1 = (m.seed % 97) * .0648, phase2 = (m.seed % 89) * .0706;
        db += m.ripple * grow * (.6 * std::sin(2 * std::numbers::pi * 3.7 * octave + phase1) +
                                 .4 * std::sin(2 * std::numbers::pi * 7.3 * octave + phase2));
    }
    return db;
}

// Box biquads: high-pass (with its bump), resonance, open-back dip, low-mid.
std::array<Biquad, 4> boxFilters(const CabModel &m, double rate) {
    std::array<Biquad, 4> b;
    b[0].highpass(rate, m.lowHz, m.lowQ);
    b[1].peaking(rate, m.resonanceHz, m.resonanceQ, m.resonanceDb);
    if (m.dipHz > 0) b[2].peaking(rate, m.dipHz, 1.4, m.dipDb);
    b[3].peaking(rate, m.lowMidHz, .9, m.lowMidDb);
    return b;
}
double biquadPower(const Biquad &b, double w) {
    const Complex z = std::polar(1.0, -w), z2 = z * z;
    const auto h = (b.b0 + b.b1 * z + b.b2 * z2) / (1.0 + b.a1 * z + b.a2 * z2);
    return std::norm(h);
}

// ---------------------------------------------------------------- one microphone
// Voicing (crossfaded on a change), proximity, axis, air, then the distance delay and the floor
// bounce. Its input is the cabinet's body (shared by both microphones).
class MicChain final : public Processor {
  public:
    MicChain(std::uint32_t channels, double rate, int mic, float axis, float distance)
        : channels_(channels), rate_(rate),
          lineLength_(powerOfTwoAtLeast(static_cast<std::size_t>(
              std::ceil((cabMicMaxInches * cabMicMsPerInch + cabReflectionMs) * 1e-3 * rate)) + 8)),
          line_(static_cast<std::size_t>(channels) * lineLength_) {
        mic_ = from_ = pending_ = mic;
        voice(now_, mic_);
        axis_.snap(axis / 100);
        distance_.snap(distance / 100);
        proximity_.snap(voices[static_cast<std::size_t>(mic)].proximityDb);
        delay_ = delayTarget();
        reflectionLowpass_ = 1 - std::exp(-2 * std::numbers::pi * 3000 / rate);
        design();
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        const double glide = 1 - std::exp(-1 / (cabPlacementGlideMs * 1e-3 * rate_ / 4)); // ~ glide time to settle.
        const auto fadeFrames = static_cast<std::uint32_t>(cabMicFadeMs * 1e-3 * rate_);
        for (std::uint32_t f = 0; f < frames; ++f) {
            bool loud = false;
            for (std::uint32_t c = 0; c < channels_; ++c) loud = loud || inputs[0].channels[c][f] != 0;
            heard_ = heard_ || loud;
            if (fade_ == 0 && pending_ != mic_) { // A new microphone crossfades in.
                then_ = now_;
                from_ = mic_;
                mic_ = pending_;
                voice(now_, mic_); // Keeps its state: the new voicing starts where the old one is.
                proximity_.set(voices[static_cast<std::size_t>(mic_)].proximityDb, fadeFrames);
                fade_ = fadeFrames;
            }
            // Redesign every 16 samples while a ramp moves, and once more on the sample it lands,
            // so the filters end exactly on the target.
            const bool moving = axis_.moving() || distance_.moving() || proximity_.moving();
            axis_.next(); distance_.next(); proximity_.next();
            if (moving) {
                const bool landed = !(axis_.moving() || distance_.moving() || proximity_.moving());
                if (landed || countdown_ == 0 || --countdown_ == 0) {
                    design();
                    countdown_ = landed ? 0 : 16;
                }
            }
            const double target = delayTarget();
            delay_ += (target - delay_) * glide;
            if (std::abs(target - delay_) < 1e-6) delay_ = target;
            const float t = fade_ ? 1 - static_cast<float>(fade_) / static_cast<float>(fadeFrames) : 1;
            if (fade_) --fade_;
            for (std::uint32_t c = 0; c < channels_; ++c) {
                const float x = inputs[0].channels[c][f];
                float y = x;
                for (auto &b : now_) y = b.tick(y, c);
                if (t < 1) {
                    float old = x;
                    for (auto &b : then_) old = b.tick(old, c);
                    y = old + (y - old) * t;
                }
                for (auto &b : placement_) y = b.tick(y, c);
                auto *line = line_.data() + static_cast<std::size_t>(c) * lineLength_;
                line[at_] = y;
                float bounce = read(line, delay_ + cabReflectionMs * 1e-3 * rate_);
                auto &lp = reflection_[c];
                lp += (bounce - lp) * static_cast<float>(reflectionLowpass_);
                if (std::abs(lp) < 1e-30f) lp = 0;
                outputs[0].channels[c][f] = read(line, delay_) + lp * reflectionGain_;
            }
            at_ = (at_ + 1) & (lineLength_ - 1);
        }
    }
    void reset() noexcept override {
        for (auto &b : now_) b.clear();
        for (auto &b : then_) b.clear();
        for (auto &b : placement_) b.clear();
        std::fill(line_.begin(), line_.end(), 0.f);
        reflection_ = {};
        mic_ = from_ = pending_;
        voice(now_, mic_);
        fade_ = 0;
        for (auto *r : {&axis_, &distance_}) r->snap(r->target);
        proximity_.snap(voices[static_cast<std::size_t>(mic_)].proximityDb);
        delay_ = delayTarget();
        heard_ = false;
        design();
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        const auto glide = heard_ ? std::max(frames, static_cast<std::uint32_t>(cabPlacementGlideMs * 1e-3 * rate_)) : 0u;
        if (id == "mic") {
            if (value < 0 || value >= static_cast<float>(voices.size()) || std::trunc(value) != value) return false;
            pending_ = static_cast<int>(value);
            if (!heard_) { // Loading: at once.
                mic_ = from_ = pending_;
                voice(now_, mic_);
                fade_ = 0;
                proximity_.snap(voices[static_cast<std::size_t>(mic_)].proximityDb);
                design();
            }
            return true;
        }
        if (id == "axis" || id == "distance") {
            if (!(value >= 0 && value <= 100)) return false;
            auto &ramp = id == "axis" ? axis_ : distance_;
            ramp.set(value / 100, glide);
            if (!glide) { design(); if (id == "distance") delay_ = delayTarget(); }
            return true;
        }
        return false;
    }

  private:
    void voice(std::array<Biquad, 4> &b, int mic) const noexcept {
        const auto &v = voices[static_cast<std::size_t>(mic)];
        const double top = .45 * rate_;
        b[0].highpass(rate_, v.hpHz, v.hpQ);
        b[1].peaking(rate_, std::min<double>(v.peakHz, top), v.peakQ, v.peakDb);
        b[2].shelf(rate_, std::min<double>(v.shelfHz, top), v.shelfDb, true);
        if (v.lpHz < top) b[3].lowpass(rate_, v.lpHz, .707);
        else b[3].normalise(1, 0, 0, 1, 0, 0);
    }
    // Proximity (low shelf), the axis's peak and low-pass, the air (high shelf), from the gliding
    // placement.
    void design() noexcept {
        const double a = axis_.current, d = distance_.current, top = .45 * rate_;
        placement_[0].shelf(rate_, 180, proximity_.current * (1 - d) * (1 - d), false);
        placement_[1].peaking(rate_, std::min(top, 3800 * std::pow(2300.0 / 3800, a)), 1.2, 4 - 5 * a);
        placement_[2].lowpass(rate_, std::min(top, 12000 * std::pow(2800.0 / 12000, a)), .6);
        placement_[3].shelf(rate_, std::min(top, 8000.0), -4 * d, true);
        reflectionGain_ = static_cast<float>(std::pow(10.0, (-30 + 16 * d) / 20));
    }
    double delayTarget() const noexcept {
        return distance_.target * cabMicMaxInches * cabMicMsPerInch * 1e-3 * rate_;
    }
    // Four-point Lagrange read d samples back (d >= 0; exact at whole samples, and at 0 the
    // current sample: no delay at the grille).
    float read(const float *line, double d) const noexcept {
        const auto whole = static_cast<std::size_t>(d);
        const std::size_t first = whole > 0 ? whole - 1 : 0;
        const double x = d - static_cast<double>(first); // Position among the nodes 0..3.
        std::array<float, 4> s{};
        for (std::size_t k = 0; k < 4; ++k) s[k] = line[(at_ + lineLength_ - first - k) & (lineLength_ - 1)];
        const double l0 = -(x - 1) * (x - 2) * (x - 3) / 6, l1 = x * (x - 2) * (x - 3) / 2,
                     l2 = -x * (x - 1) * (x - 3) / 2, l3 = x * (x - 1) * (x - 2) / 6;
        return static_cast<float>(l0 * s[0] + l1 * s[1] + l2 * s[2] + l3 * s[3]);
    }
    std::uint32_t channels_;
    double rate_;
    std::size_t lineLength_, at_{};
    std::vector<float> line_;
    std::array<Biquad, 4> now_{}, then_{}, placement_{};
    std::array<float, fx::maxChannels> reflection_{};
    double reflectionLowpass_{}, delay_{};
    float reflectionGain_{};
    Ramp axis_, distance_, proximity_;
    int mic_{}, from_{}, pending_{};
    std::uint32_t fade_{}, countdown_{};
    bool heard_{};
};

// ---------------------------------------------------------------- the cabinet
// The box and cone (shared), then the two microphones mixed by the Cab IR's controls.
class CatalogueCab final : public fx::Effect {
  public:
    CatalogueCab(const CabModel &m, const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), box_(boxFilters(m, spec.sampleRate)), body_(static_cast<std::size_t>(node.channels) * spec.maxBlockFrames) {
        const auto impulse = cabBodyImpulse(m, spec.sampleRate);
        for (std::uint32_t c = 0; c < node.channels; ++c) cone_.emplace_back(impulse, fft_);
        const auto mic = [&](int voice, float axis, float distance) {
            ModuleDefinition d;
            d.descriptor.inputs = {{"in", node.channels, PortKind::audio}};
            d.descriptor.outputs = {{"out", node.channels, PortKind::audio}};
            d.processor = std::make_unique<MicChain>(node.channels, spec.sampleRate, voice, axis, distance);
            return d;
        };
        const auto defaults = effectParameters(m.typeId);
        const auto value = [&](std::string_view id) {
            for (const auto &p : defaults) if (p.id == id) return p.defaultValue;
            return 0.f;
        };
        controls_ = makeCabControls(node.channels, spec,
                                    mic(static_cast<int>(value("mic_a")), value("mic_a_axis"), value("mic_a_distance")),
                                    mic(static_cast<int>(value("mic_b")), value("mic_b_axis"), value("mic_b_distance")))
                        .processor;
    }
    void setTempo(double beatsPerMinute) noexcept override { controls_->setTempo(beatsPerMinute); }

  protected:
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        const auto block = body_.size() / channels_;
        std::array<const float *, fx::maxChannels> body{};
        for (std::size_t c = 0; c < channels_; ++c) {
            auto *b = body_.data() + c * block;
            for (std::uint32_t f = 0; f < frames; ++f) {
                float x = in[c][f];
                for (auto &q : box_) x = q.tick(x, c);
                b[f] = cone_[c].tick(x, fft_);
            }
            body[c] = b;
        }
        const ConstAudioPort ip{std::span<const float *const>(body.data(), channels_)};
        const AudioPort op{std::span<float *const>(out, channels_)};
        controls_->process({&ip, 1}, {&op, 1}, frames);
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        return controls_->setParameterSmooth(id, value, frames);
    }
    void clear() noexcept override {
        for (auto &q : box_) q.clear();
        for (auto &c : cone_) c.reset();
        controls_->reset();
    }

  private:
    std::array<Biquad, 4> box_;
    Fourier fft_;
    std::vector<Convolver> cone_;
    std::vector<float> body_;
    std::unique_ptr<Processor> controls_;
};

// ---------------------------------------------------------------- the IR grid
// Overlap-save partitions (no state depends on the blend, so any blend is exact): each block's
// input spectrum is of the last two blocks; partition p of an IR adds the second half of its
// product with the spectrum p blocks back.
struct GridKernel {
    std::vector<std::array<double, blockSize>> direct; // Per point: taps 0..63.
    std::vector<std::vector<Spectrum>> parts;          // Per point: taps 64.. in 64-tap partitions.
    std::size_t partitions{};
};
class GridChannel {
  public:
    explicit GridChannel(std::size_t partitions) : spectra_(std::max<std::size_t>(partitions, 1)) {}
    // One sample: the direct part with the blend moving from start to end across the block, plus
    // the tail computed for this block.
    float tick(float x, const GridKernel &k, const std::vector<float> &start, const std::vector<float> &end,
               const std::vector<std::size_t> &active, double t) noexcept {
        history_[position_] = x;
        double direct = 0;
        for (const auto p : active) {
            const double w = start[p] + (end[p] - start[p]) * t;
            if (w == 0) continue;
            double sum = 0;
            for (std::size_t j = 0; j < blockSize; ++j) sum += k.direct[p][j] * history_[(position_ + blockSize - j) % blockSize];
            direct += w * sum;
        }
        const double y = direct + tailStart_[position_] + (tailEnd_[position_] - tailStart_[position_]) * t;
        ++position_;
        return static_cast<float>(y);
    }
    // At a block's end: this block into the spectra, then the next block's tails for the blend at
    // its start and at its end.
    void completeBlock(const GridKernel &k, const std::vector<float> &start, const std::vector<float> &end,
                       const std::vector<std::size_t> &active, const Fourier &fft) noexcept {
        position_ = 0;
        auto &input = spectra_[cursor_];
        for (std::size_t j = 0; j < blockSize; ++j) { input[j] = previous_[j]; input[j + blockSize] = history_[j]; }
        previous_ = history_;
        fft.transform(input);
        Spectrum a{}, b{};
        if (k.partitions)
            for (const auto p : active) {
                if (start[p] == 0 && end[p] == 0) continue;
                Spectrum sum{};
                auto cursor = cursor_;
                for (std::size_t q = 0; q < k.partitions; ++q) {
                    for (std::size_t j = 0; j < fftSize; ++j) sum[j] += k.parts[p][q][j] * spectra_[cursor][j];
                    cursor = cursor == 0 ? spectra_.size() - 1 : cursor - 1;
                }
                for (std::size_t j = 0; j < fftSize; ++j) { a[j] += static_cast<double>(start[p]) * sum[j]; b[j] += static_cast<double>(end[p]) * sum[j]; }
            }
        fft.transform(a, true);
        fft.transform(b, true);
        for (std::size_t j = 0; j < blockSize; ++j) {
            tailStart_[j] = flush(a[j + blockSize].real());
            tailEnd_[j] = flush(b[j + blockSize].real());
        }
        cursor_ = (cursor_ + 1) % spectra_.size();
    }
    void reset() noexcept {
        history_.fill(0); previous_.fill(0); tailStart_.fill(0); tailEnd_.fill(0);
        for (auto &s : spectra_) s.fill({});
        position_ = cursor_ = 0;
    }

  private:
    static double flush(double v) noexcept { return std::abs(v) < 1e-30 ? 0 : v; }
    std::array<double, blockSize> history_{}, previous_{}, tailStart_{}, tailEnd_{};
    std::vector<Spectrum> spectra_;
    std::size_t position_{}, cursor_{};
};
class GridProcessor final : public Processor {
  public:
    GridProcessor(std::uint32_t channels, double rate, const CabGrid &grid)
        : rate_(rate), axes_(grid.axes), distances_(grid.distances),
          start_(grid.points.size()), end_(grid.points.size()) {
        std::size_t longest = 0;
        for (const auto &ir : grid.points) longest = std::max(longest, ir.size());
        kernel_.partitions = longest > blockSize ? (longest - blockSize + blockSize - 1) / blockSize : 0;
        for (const auto &ir : grid.points) {
            std::array<double, blockSize> direct{};
            for (std::size_t j = 0; j < std::min(blockSize, ir.size()); ++j) direct[j] = ir[j];
            kernel_.direct.push_back(direct);
            std::vector<Spectrum> parts(kernel_.partitions);
            for (std::size_t q = 0; q < kernel_.partitions; ++q) {
                for (std::size_t j = 0; j < blockSize; ++j) {
                    const auto index = blockSize + q * blockSize + j;
                    if (index < ir.size()) parts[q][j] = ir[index];
                }
                fft_.transform(parts[q]);
            }
            kernel_.parts.push_back(std::move(parts));
        }
        for (std::uint32_t c = 0; c < channels; ++c) channels_.emplace_back(kernel_.partitions);
        active_.reserve(8);
        axis_.snap(.5f);
        distance_.snap(0);
        blend(start_);
        end_ = start_;
        activate();
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            const double t = static_cast<double>(step_) / blockSize;
            for (std::size_t c = 0; c < channels_.size(); ++c) {
                const float x = inputs[0].channels[c][f];
                heard_ = heard_ || x != 0;
                outputs[0].channels[c][f] = channels_[c].tick(x, kernel_, start_, end_, active_, t);
            }
            if (++step_ == blockSize) {
                step_ = 0;
                // The blend moves on one block: the next block glides from here to there.
                start_ = end_;
                axis_.advance(static_cast<std::uint32_t>(blockSize));
                distance_.advance(static_cast<std::uint32_t>(blockSize));
                blend(end_);
                activate();
                for (auto &c : channels_) c.completeBlock(kernel_, start_, end_, active_, fft_);
            }
        }
    }
    void reset() noexcept override {
        for (auto &c : channels_) c.reset();
        axis_.snap(axis_.target);
        distance_.snap(distance_.target);
        blend(start_);
        end_ = start_;
        activate();
        step_ = 0;
        heard_ = false;
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value) || (id != "axis" && id != "distance") || !(value >= 0 && value <= 100)) return false;
        auto &ramp = id == "axis" ? axis_ : distance_;
        if (heard_) ramp.set(value / 100, std::max(frames, static_cast<std::uint32_t>(cabPlacementGlideMs * 1e-3 * rate_)));
        else { ramp.snap(value / 100); blend(start_); end_ = start_; activate(); }
        return true;
    }

  private:
    // Bilinear weights of the four points around (axis, distance).
    void blend(std::vector<float> &w) const noexcept {
        std::fill(w.begin(), w.end(), 0.f);
        const auto locate = [](const std::vector<float> &at, float v, std::size_t &i, float &u) {
            if (at.size() == 1 || v <= at.front()) { i = 0; u = 0; return; }
            if (v >= at.back()) { i = at.size() - 2; u = 1; return; }
            i = 0;
            while (v > at[i + 1]) ++i;
            u = (v - at[i]) / (at[i + 1] - at[i]);
        };
        std::size_t a = 0, d = 0;
        float u = 0, v = 0;
        locate(axes_, axis_.current, a, u);
        locate(distances_, distance_.current, d, v);
        const auto D = distances_.size();
        const auto a1 = std::min(a + 1, axes_.size() - 1), d1 = std::min(d + 1, D - 1);
        w[a * D + d] += (1 - u) * (1 - v);
        w[a1 * D + d] += u * (1 - v);
        w[a * D + d1] += (1 - u) * v;
        w[a1 * D + d1] += u * v;
    }
    // The points weighted at the block's start or end (at most eight: two neighbouring cells).
    void activate() noexcept {
        active_.clear();
        for (std::size_t p = 0; p < start_.size() && active_.size() < active_.capacity(); ++p)
            if (start_[p] != 0 || end_[p] != 0) active_.push_back(p);
    }
    double rate_;
    std::vector<float> axes_, distances_;
    Fourier fft_;
    GridKernel kernel_;
    std::vector<GridChannel> channels_;
    std::vector<float> start_, end_;
    std::vector<std::size_t> active_;
    Ramp axis_, distance_;
    std::size_t step_{};
    bool heard_{};
};
} // namespace

std::span<const CabModel> cabModels() { return catalogue; }
const CabModel *findCabModel(std::string_view typeId) {
    for (const auto &m : catalogue) if (m.typeId == typeId) return &m;
    return nullptr;
}

std::vector<float> minimumPhase(std::span<const float> ir) {
    if (ir.empty()) return {};
    const auto n = powerOfTwoAtLeast(std::max<std::size_t>(1024, 4 * ir.size()));
    std::vector<Complex> h(n);
    for (std::size_t k = 0; k < ir.size(); ++k) h[k] = ir[k];
    fft(h, false);
    double peak = 0;
    for (const auto &v : h) peak = std::max(peak, std::abs(v));
    if (!(peak > 0)) return std::vector<float>(ir.size(), 0.f);
    std::vector<double> logMagnitude(n);
    for (std::size_t k = 0; k < n; ++k) logMagnitude[k] = std::log(std::max(std::abs(h[k]), peak * 1e-9));
    auto spectrum = minimumPhaseSpectrum(logMagnitude);
    fft(spectrum, true);
    std::vector<float> out(ir.size());
    for (std::size_t k = 0; k < out.size(); ++k) out[k] = static_cast<float>(spectrum[k].real());
    return out;
}

std::vector<float> cabBodyImpulse(const CabModel &m, double rate) {
    const auto n = powerOfTwoAtLeast(static_cast<std::size_t>(rate * .17));
    std::vector<double> logMagnitude(n);
    for (std::size_t k = 0; k <= n / 2; ++k) {
        const double f = static_cast<double>(k) * rate / static_cast<double>(n);
        // Nothing above 20 kHz (higher rates keep the same audible response).
        const double extra = f > 20000 ? -48 * std::log2(f / 20000) : 0;
        logMagnitude[k] = (coneDb(m, f) + extra) * std::numbers::ln10 / 20;
        if (k > 0 && k < n / 2) logMagnitude[n - k] = logMagnitude[k];
    }
    auto spectrum = minimumPhaseSpectrum(logMagnitude);
    fft(spectrum, true);
    const auto length = static_cast<std::size_t>(std::lround(cabBodyMs * 1e-3 * rate));
    std::vector<float> h(length);
    const auto fadeFrom = length * 7 / 10;
    for (std::size_t k = 0; k < length; ++k) {
        double v = spectrum[k].real();
        if (k >= fadeFrom) v *= .5 + .5 * std::cos(std::numbers::pi * static_cast<double>(k - fadeFrom) / static_cast<double>(length - fadeFrom));
        h[k] = static_cast<float>(v);
    }
    // Box and cone together at unit energy, as at 48 kHz (as a Cab IR is played).
    std::vector<Complex> c(n);
    for (std::size_t k = 0; k < length; ++k) c[k] = h[k];
    fft(c, false);
    const auto box = boxFilters(m, rate);
    double energy = 0;
    for (std::size_t k = 0; k <= n / 2; ++k) {
        const double w = 2 * std::numbers::pi * static_cast<double>(k) / static_cast<double>(n);
        double power = std::norm(c[k]);
        for (const auto &b : box) power *= biquadPower(b, w);
        energy += (k == 0 || k == n / 2 ? 1 : 2) * power;
    }
    energy /= static_cast<double>(n);
    energy *= rate / cabReferenceRate;
    const auto gain = static_cast<float>(1 / std::sqrt(energy));
    for (auto &v : h) v *= gain;
    return h;
}

ModuleDefinition makeCatalogueCab(std::string_view typeId, const NodeSpec &node, const ProcessSpec &spec) {
    const auto *model = findCabModel(typeId);
    if (!model) throw std::invalid_argument("not a catalogue cab");
    if (node.channels != 1 && node.channels != 2) throw std::invalid_argument("effects require one or two channels");
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.parameters = effectParameters(typeId);
    // The box's ring, the body, the microphones' delay and bounce, and the mix's delay.
    descriptor.tailFrames = static_cast<std::uint32_t>(std::ceil(.3 * spec.sampleRate));
    return {std::move(descriptor), std::make_unique<CatalogueCab>(*model, node, spec)};
}
std::uint64_t catalogueCabStateSamples(const NodeSpec &node, const ProcessSpec &spec) {
    const auto body = static_cast<std::uint64_t>(std::ceil(cabBodyMs * 1e-3 * spec.sampleRate));
    const auto partitions = body > blockSize ? (body - blockSize + blockSize - 1) / blockSize : 0;
    const auto line = powerOfTwoAtLeast(static_cast<std::size_t>(
        std::ceil((cabMicMaxInches * cabMicMsPerInch + cabReflectionMs) * 1e-3 * spec.sampleRate)) + 8);
    return node.channels * (2 * partitions * sizeof(Spectrum) / sizeof(float) + 2ull * spec.maxBlockFrames + 2 * line) +
           cabControlsStateSamples(node.channels, spec) +
           (sizeof(CatalogueCab) + 2 * sizeof(MicChain) + node.channels * sizeof(Convolver)) / sizeof(float) + 256;
}

CabGrid prepareCabGrid(const CabGrid &grid, double rate) {
    const auto increasing = [](const std::vector<float> &v) {
        if (v.empty()) return false;
        for (std::size_t i = 0; i < v.size(); ++i)
            if (!(v[i] >= 0 && v[i] <= 1) || (i && !(v[i] > v[i - 1]))) return false;
        return true;
    };
    if (!increasing(grid.axes) || !increasing(grid.distances) ||
        grid.points.size() != grid.axes.size() * grid.distances.size() || grid.points.size() > cabGridMaximumPoints)
        throw std::invalid_argument("IR grid positions must increase within 0..1 and have one IR each (at most 64)");
    CabGrid out{rate, grid.axes, grid.distances, {}};
    for (const auto &ir : grid.points) {
        if (ir.empty() || !std::all_of(ir.begin(), ir.end(), [](float x) { return std::isfinite(x); }))
            throw std::invalid_argument("IR grid points must hold finite samples");
        auto at = resampleCabImpulse(CabImpulse{grid.sampleRate, {ir}}, rate);
        if (at.channels[0].size() > cabGridMaximumFrames) throw std::invalid_argument("IR grid point too long (limit 4096 samples)");
        at.channels[0] = minimumPhase(at.channels[0]);
        out.points.push_back(normalizeCabImpulse(std::move(at)).channels[0]);
    }
    return out;
}
ModuleDefinition makeCabGridModule(const NodeSpec &node, const ProcessSpec &spec, const CabGrid &grid) {
    if ((node.channels != 1 && node.channels != 2) || grid.sampleRate != spec.sampleRate || grid.points.empty() ||
        grid.points.size() != grid.axes.size() * grid.distances.size() || grid.points.size() > cabGridMaximumPoints)
        throw std::invalid_argument("IR grid and process specification mismatch");
    std::size_t longest = 0;
    for (const auto &ir : grid.points) {
        if (ir.empty() || ir.size() > cabGridMaximumFrames) throw std::invalid_argument("IR grid point length");
        longest = std::max(longest, ir.size());
    }
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.tailFrames = static_cast<std::uint32_t>(longest - 1);
    for (auto &definition : effectParameters("cab.grid"))
        if (definition.id != "bypass") descriptor.parameters.push_back(std::move(definition));
    return {std::move(descriptor), std::make_unique<GridProcessor>(node.channels, spec.sampleRate, grid)};
}
} // namespace bessel
