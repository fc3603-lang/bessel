#include "bessel/engine/audition.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace bessel {
namespace {
constexpr double pi = 3.14159265358979323846;
double besselI0(double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 50; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < sum * 1e-17) break;
    }
    return sum;
}
float flush(double v) noexcept { return std::abs(v) < 1e-25 ? 0.f : static_cast<float>(v); }
} // namespace

void checkAuditionClip(const AuditionClip &clip) {
    if (clip.channels.empty() || clip.channels.size() > 2)
        throw std::invalid_argument("The DI must be mono or stereo");
    if (!std::isfinite(clip.sampleRate) || clip.sampleRate < 8000 || clip.sampleRate > 384000)
        throw std::invalid_argument("The DI's sample rate is not supported (8-384 kHz)");
    const auto frames = clip.channels[0].size();
    for (const auto &channel : clip.channels)
        if (channel.size() != frames) throw std::invalid_argument("The DI's channels differ in length");
    const double seconds = static_cast<double>(frames) / clip.sampleRate;
    if (seconds < auditionMinimumClipSeconds)
        throw std::invalid_argument("The DI is too short (at least 0.25 s)");
    if (seconds > auditionMaximumClipSeconds)
        throw std::invalid_argument("The DI is too long (at most 5 minutes)");
    for (const auto &channel : clip.channels)
        for (const float v : channel)
            if (!std::isfinite(v)) throw std::invalid_argument("The DI has samples that are not numbers");
}

AuditionClip resampleAudition(const AuditionClip &clip, double sampleRate, std::stop_token stop) {
    if (!std::isfinite(sampleRate) || sampleRate < 8000 || sampleRate > 384000)
        throw std::invalid_argument("Unsupported audition sample rate");
    if (clip.sampleRate == sampleRate) return clip;
    // Kaiser-windowed sinc, 32 zero crossings a side, cut just below the lower Nyquist; the kernel
    // is tabulated 256 times per source sample and read with linear interpolation.
    const double ratio = sampleRate / clip.sampleRate;
    const double cutoff = std::min(1.0, ratio) * 0.95; // Relative to the source Nyquist.
    const double halfWidth = 32.0 / cutoff;            // In source samples.
    constexpr int resolution = 256;
    constexpr double beta = 9.0;
    const double window0 = besselI0(beta);
    std::vector<float> table(static_cast<std::size_t>(std::ceil(halfWidth * resolution)) + 2);
    for (std::size_t i = 0; i < table.size(); ++i) {
        const double t = static_cast<double>(i) / resolution;
        if (t >= halfWidth) continue;
        const double x = cutoff * t;
        const double sinc = x == 0 ? 1.0 : std::sin(pi * x) / (pi * x);
        const double r = t / halfWidth;
        table[i] = static_cast<float>(cutoff * sinc * besselI0(beta * std::sqrt(1 - r * r)) / window0);
    }
    const auto in = clip.frames();
    const auto out = static_cast<std::size_t>(std::llround(static_cast<double>(in) * ratio));
    AuditionClip result;
    result.sampleRate = sampleRate;
    result.channels.assign(clip.channels.size(), std::vector<float>(out));
    for (std::size_t n = 0; n < out; ++n) {
        if ((n & 4095) == 0 && stop.stop_requested()) return {};
        const double centre = static_cast<double>(n) / ratio;
        const auto first = std::max<std::ptrdiff_t>(0, static_cast<std::ptrdiff_t>(std::ceil(centre - halfWidth)));
        const auto last = std::min<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(in) - 1,
                                                   static_cast<std::ptrdiff_t>(std::floor(centre + halfWidth)));
        for (std::size_t c = 0; c < clip.channels.size(); ++c) {
            const float *source = clip.channels[c].data();
            double sum = 0;
            for (auto i = first; i <= last; ++i) {
                const double position = std::abs(static_cast<double>(i) - centre) * resolution;
                const auto index = static_cast<std::size_t>(position);
                if (index + 1 >= table.size()) continue;
                const double fraction = position - static_cast<double>(index);
                const double weight = table[index] + (table[index + 1] - table[index]) * fraction;
                sum += weight * source[i];
            }
            result.channels[c][n] = static_cast<float>(sum);
        }
    }
    return result;
}

std::uint64_t auditionHash(const AuditionClip &clip) {
    std::uint64_t hash = 1469598103934665603ull;
    const auto mix = [&hash](std::uint64_t value, int bytes) {
        for (int b = 0; b < bytes; ++b) {
            hash ^= (value >> (8 * b)) & 0xff;
            hash *= 1099511628211ull;
        }
    };
    mix(std::bit_cast<std::uint64_t>(clip.sampleRate), 8);
    mix(clip.channels.size(), 8);
    mix(clip.frames(), 8);
    for (const auto &channel : clip.channels)
        for (const float v : channel) mix(std::bit_cast<std::uint32_t>(v), 4);
    return hash;
}

void AuditionPlayer::prepare(double sampleRate) {
    std::shared_ptr<const AuditionClip> old;
    {
        std::lock_guard lock(mutex_);
        old = std::move(clip_);
        raw_ = nullptr;
    }
    rate_ = sampleRate;
    playing_.store(false);
    sounding_.store(false);
    trimDb_.store(0);
    position_.store(0);
    head_ = oldHead_ = 0;
    fadeLeft_ = 0;
    fadeFrames_ = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::lround(auditionFadeSeconds * sampleRate)));
    mix_ = 0;
    wasPlaying_ = false;
    seenRestarts_ = restarts_.load();
    trim_ = trimTarget_ = 1;
    trimStep_ = 0;
    fullBlock_ = false;
    loopFrames_ = 0;
    // K-weighting (BS.1770): a high shelf then the RLB high-pass, designed for this rate.
    {
        const double f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan(pi * f0 / sampleRate);
        const double vh = std::pow(10.0, gain / 20.0), vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1 + k / q + k * k;
        kStages_[0] = {(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                       2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0};
    }
    {
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan(pi * f0 / sampleRate);
        const double a0 = 1 + k / q + k * k;
        kStages_[1] = {1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0};
    }
    kState_ = {};
    shortMean_ = 0;
    shortCoefficient_ = 1 - std::exp(-1 / (0.4 * sampleRate));
    measuring_ = false;
    seenLevelRestarts_ = levelRestarts_.load();
    sequence_.fetch_add(1);
    publishedSum_.store(0);
    publishedFrames_.store(0);
    publishedPasses_.store(0);
    publishedApplied_.store(0);
    publishedPeak_.store(0);
    publishedShort_.store(0);
    publishedRestart_.store(seenLevelRestarts_);
    sequence_.fetch_add(1);
}
bool AuditionPlayer::setClip(std::shared_ptr<const AuditionClip> &clip) {
    if (clip && (clip->sampleRate != rate_ || clip->frames() == 0)) return false;
    if (!clip) playing_.store(false);
    std::lock_guard lock(mutex_);
    std::swap(clip, clip_);
    raw_ = clip_.get();
    return true;
}
bool AuditionPlayer::hasClip() const {
    std::lock_guard lock(mutex_);
    return clip_ != nullptr;
}
bool AuditionPlayer::setPlaying(bool playing) {
    if (playing && !hasClip()) return false;
    playing_.store(playing);
    return true;
}
void AuditionPlayer::setLoop(double startSeconds, double endSeconds) noexcept {
    if (!std::isfinite(startSeconds) || !std::isfinite(endSeconds)) return;
    loopStart_.store(std::max(0.0, std::min(startSeconds, endSeconds)));
    loopEnd_.store(std::max(0.0, std::max(startSeconds, endSeconds)));
}
std::array<double, 2> AuditionPlayer::loop() const noexcept { return {loopStart_.load(), loopEnd_.load()}; }
void AuditionPlayer::restart() noexcept {
    restarts_.fetch_add(1);
    restartLevel();
}
void AuditionPlayer::setTrimDb(float db) noexcept {
    trimDb_.store(std::isfinite(db) ? std::clamp(db, -auditionTrimLimitDb, auditionTrimLimitDb) : 0.f);
}
double AuditionPlayer::positionSeconds() const noexcept {
    return static_cast<double>(position_.load(std::memory_order_relaxed)) / rate_;
}
void AuditionPlayer::restartLevel() noexcept { levelRestarts_.fetch_add(1); }
std::uint32_t AuditionPlayer::levelGeneration() const noexcept { return levelRestarts_.load(); }
AuditionLevel AuditionPlayer::level() const noexcept {
    AuditionLevel level;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const auto before = sequence_.load();
        if (before % 2) continue;
        const double sum = publishedSum_.load();
        const auto frames = publishedFrames_.load();
        level.passes = publishedPasses_.load();
        level.applied = publishedApplied_.load();
        level.generation = publishedRestart_.load();
        const float peak = publishedPeak_.load();
        if (sequence_.load() != before) continue;
        level.seconds = static_cast<double>(frames) / rate_;
        level.averageDb = frames && sum > 0 ? static_cast<float>(-0.691 + 10 * std::log10(sum / static_cast<double>(frames))) : -200.f;
        level.peakDb = peak > 0 ? 20 * std::log10(peak) : -200.f;
        break;
    }
    const float mean = publishedShort_.load();
    level.shortDb = mean > 0 ? static_cast<float>(-0.691 + 10 * std::log10(mean)) : -200.f;
    return level;
}

bool AuditionPlayer::processInput(std::span<float *const> main, std::span<float *const> others,
                                  std::uint32_t frames) noexcept {
    const bool playing = playing_.load(std::memory_order_relaxed);
    fullBlock_ = false;
    if (!playing && mix_ == 0) {
        wasPlaying_ = false;
        sounding_.store(false, std::memory_order_relaxed);
        return false;
    }
    std::unique_lock lock(mutex_, std::try_to_lock);
    const AuditionClip *clip = lock.owns_lock() ? raw_ : nullptr;
    const std::uint64_t length = clip ? clip->frames() : 0;
    std::uint64_t start = 0, end = length;
    if (clip) {
        const auto at = [&](double seconds) {
            return std::min<std::uint64_t>(length, static_cast<std::uint64_t>(std::max(0.0, std::round(seconds * rate_))));
        };
        start = at(loopStart_.load(std::memory_order_relaxed));
        end = at(loopEnd_.load(std::memory_order_relaxed));
        const auto shortest = static_cast<std::uint64_t>(std::ceil(auditionMinimumLoopSeconds * rate_));
        if (end <= start || end - start < std::max<std::uint64_t>(shortest, 2ull * fadeFrames_)) {
            start = 0;
            end = length;
        }
        // The outgoing side of a wrap reads on past the end for the fade: a loop that ends within
        // a fade of the clip's end ends a fade earlier (else that side would be cut, not faded).
        if (end + fadeFrames_ > length && length > start + 2ull * fadeFrames_) end = length - fadeFrames_;
    }
    const auto jump = [&] {
        oldHead_ = head_;
        fadeLeft_ = fadeFrames_;
        head_ = start;
    };
    if (playing && !wasPlaying_) {
        if (mix_ > 0) jump(); // Played again while fading out: cross back to the start.
        else {
            head_ = start;
            fadeLeft_ = 0;
        }
        seenRestarts_ = restarts_.load(std::memory_order_relaxed);
    }
    wasPlaying_ = playing;
    if (const auto r = restarts_.load(std::memory_order_relaxed); r != seenRestarts_) {
        seenRestarts_ = r;
        if (clip) jump();
    }
    const bool fullBefore = mix_ == 1;
    const float step = 1.f / static_cast<float>(fadeFrames_);
    const std::size_t sourceChannels = clip ? clip->channels.size() : 0;
    for (std::uint32_t f = 0; f < frames; ++f) {
        mix_ = playing ? std::min(1.f, mix_ + step) : std::max(0.f, mix_ - step);
        std::array<float, 2> di{};
        if (clip) {
            if (head_ >= end || head_ < start) jump();
            const float k = fadeLeft_ ? 1.f - static_cast<float>(fadeLeft_) / static_cast<float>(fadeFrames_) : 1.f;
            for (std::size_t c = 0; c < sourceChannels; ++c) {
                const auto &channel = clip->channels[c];
                float value = channel[head_];
                if (fadeLeft_) value = k * value + (1 - k) * (oldHead_ < length ? channel[oldHead_] : 0.f);
                di[c] = value;
            }
            ++head_;
            if (fadeLeft_) {
                ++oldHead_;
                --fadeLeft_;
            }
        }
        const float live = 1 - mix_;
        for (std::size_t c = 0; c < main.size(); ++c) {
            float value = sourceChannels == 2 ? (main.size() == 1 ? .5f * (di[0] + di[1]) : di[std::min<std::size_t>(c, 1)])
                                              : di[0];
            main[c][f] = main[c][f] * live + value * mix_;
        }
        for (auto *channel : others) channel[f] *= live;
    }
    position_.store(head_, std::memory_order_relaxed);
    if (lock.owns_lock() && !raw_) playing_.store(false, std::memory_order_relaxed); // The clip was removed.
    sounding_.store(mix_ > 0, std::memory_order_relaxed);
    fullBlock_ = clip && playing && fullBefore && mix_ == 1;
    loopFrames_ = end - start;
    return true;
}

void AuditionPlayer::publish(bool cleared) noexcept {
    sequence_.fetch_add(1);
    publishedSum_.store(cleared ? 0 : totalSum_);
    publishedFrames_.store(cleared ? 0 : totalFrames_);
    publishedPasses_.store(cleared ? 0 : passes_);
    publishedPeak_.store(cleared ? 0 : totalPeak_);
    publishedApplied_.store(measuredApplied_);
    publishedRestart_.store(seenLevelRestarts_);
    sequence_.fetch_add(1);
}
void AuditionPlayer::startMeasuring(std::uint64_t applied, std::uint64_t loopFrames) noexcept {
    measuring_ = true;
    warmupLeft_ = static_cast<std::uint64_t>(std::llround(auditionWarmupSeconds * rate_));
    passFrames_ = 0;
    passSum_ = totalSum_ = 0;
    passPeak_ = totalPeak_ = 0;
    totalFrames_ = passes_ = 0;
    measuredApplied_ = applied;
    passLength_ = loopFrames;
    publish(true);
}

void AuditionPlayer::processOutput(std::span<float *const> main, std::uint32_t frames, std::uint64_t applied,
                                   bool gated, std::uint64_t controls) noexcept {
    if (const auto r = levelRestarts_.load(std::memory_order_relaxed); r != seenLevelRestarts_) {
        seenLevelRestarts_ = r;
        measuring_ = false;
        measuredApplied_ = 0;
        publish(true);
    }
    const bool measure = fullBlock_ && !gated && loopFrames_ > 0;
    if (!measure) measuring_ = false; // The last whole passes stay published until it starts again.
    else if (!measuring_ || applied != measuredApplied_ || controls != measuredControls_ || loopFrames_ != passLength_) {
        startMeasuring(applied, loopFrames_);
        measuredControls_ = controls; // A knob moved: what came before was another sound.
    }
    fullBlock_ = false;
    const std::size_t channels = std::min<std::size_t>(main.size(), 2);
    for (std::uint32_t f = 0; f < frames; ++f) {
        double power = 0;
        float peak = 0;
        for (std::size_t c = 0; c < channels; ++c) {
            float x = main[c][f];
            if (!std::isfinite(x)) {
                x = 0;
                kState_[c] = {};
            }
            peak = std::max(peak, std::abs(x));
            auto &z = kState_[c];
            double v = x;
            for (int s = 0; s < 2; ++s) {
                const auto &b = kStages_[static_cast<std::size_t>(s)];
                auto &z1 = z[static_cast<std::size_t>(2 * s)], &z2 = z[static_cast<std::size_t>(2 * s + 1)];
                const double y = b.b0 * v + z1;
                z1 = flush(b.b1 * v - b.a1 * y + z2);
                z2 = flush(b.b2 * v - b.a2 * y);
                v = y;
            }
            if (!std::isfinite(v)) { // Overflowed on a huge (finite) input: start the filter over.
                z = {};
                v = 0;
            }
            power += v * v;
        }
        shortMean_ += shortCoefficient_ * (power - shortMean_);
        if (!measuring_) continue;
        if (warmupLeft_) {
            --warmupLeft_;
            continue;
        }
        passSum_ += power;
        passPeak_ = std::max(passPeak_, peak);
        if (++passFrames_ == passLength_) {
            totalSum_ += passSum_;
            totalFrames_ += passLength_;
            totalPeak_ = std::max(totalPeak_, passPeak_);
            ++passes_;
            passSum_ = 0;
            passPeak_ = 0;
            passFrames_ = 0;
            publish(false);
        }
    }
    if (shortMean_ < 1e-30) shortMean_ = 0;
    publishedShort_.store(static_cast<float>(shortMean_), std::memory_order_relaxed);
    // The trim: a straight ramp over 20 ms from wherever it is to each new value.
    // Only while the DI plays: the live input after it is never trimmed.
    const float target = playing_.load(std::memory_order_relaxed) ? std::pow(10.f, trimDb_.load(std::memory_order_relaxed) / 20.f) : 1.f;
    if (target != trimTarget_) {
        trimTarget_ = target;
        trimStep_ = (target - trim_) / static_cast<float>(std::max(1.0, 0.02 * rate_));
    }
    if (trim_ == 1.f && target == 1.f) return;
    for (std::uint32_t f = 0; f < frames; ++f) {
        if (trim_ != target) trim_ = std::abs(target - trim_) <= std::abs(trimStep_) ? target : trim_ + trimStep_;
        for (std::size_t c = 0; c < main.size(); ++c) main[c][f] *= trim_;
    }
}

} // namespace bessel
