#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <stop_token>
#include <vector>

namespace bessel {

// DI audition (design 13.1): a decoded, authorised dry DI played in place of the live input, a
// loop between two points, and the loudness of what the chain makes of it. Nothing here is saved
// with a preset or a host state.

// A decoded DI: one or two channels of equal length at sampleRate.
struct AuditionClip {
    double sampleRate{};
    std::vector<std::vector<float>> channels;
    [[nodiscard]] std::uint64_t frames() const noexcept { return channels.empty() ? 0 : channels[0].size(); }
};
inline constexpr double auditionMinimumClipSeconds = 0.25, auditionMaximumClipSeconds = 300;
inline constexpr double auditionFadeSeconds = 0.01;          // Start, stop and every jump (loop wrap).
inline constexpr double auditionMinimumLoopSeconds = 0.1;
inline constexpr double auditionWarmupSeconds = 0.5;         // Not measured after a (re)start.
inline constexpr double auditionMinimumMeasureSeconds = 2;   // Whole loop passes, at least this long.
inline constexpr float auditionTrimLimitDb = 18;
inline constexpr float auditionSilentDb = -70;               // Quieter than this is not matched.

// Non-RT: throws std::invalid_argument (a sentence for the user) unless the clip is one or two
// equal, finite channels, 8-384 kHz, between the minimum and maximum length.
void checkAuditionClip(const AuditionClip &);
// Non-RT: band-limited conversion (Kaiser-windowed sinc); the clip itself at the same rate. Stops
// early, returning an empty clip, once stop is requested.
[[nodiscard]] AuditionClip resampleAudition(const AuditionClip &, double sampleRate, std::stop_token = {});
// FNV-1a over the rate, channel count and every sample's bits: which DI a comparison used.
[[nodiscard]] std::uint64_t auditionHash(const AuditionClip &);

// What the chain played from the DI, K-weighted (the BS.1770 pre-filter and RLB high-pass, channels
// summed, no gating), over whole passes of the loop since the measurement last started.
struct AuditionLevel {
    std::uint64_t passes{};      // Whole loop passes measured.
    double seconds{};            // Their length.
    float averageDb{-200};       // K-weighted mean of those passes (dB, about LUFS without gating).
    float peakDb{-200};          // Sample peak over them (dBFS), before the trim.
    float shortDb{-200};         // About the last 400 ms, measured or not (a meter).
    std::uint64_t applied{};     // The applied rig request it was measured under.
    std::uint32_t generation{};  // The restartLevel() count it was measured after.
    [[nodiscard]] bool valid() const noexcept { return passes > 0 && seconds >= auditionMinimumMeasureSeconds; }
};

// Plays one clip on the audio thread. Messages: any thread but audio; prepare with audio stopped.
class AuditionPlayer {
  public:
    // Audio stopped: everything for this rate, no clip, not playing, trim 0 dB.
    void prepare(double sampleRate);
    double sampleRate() const noexcept { return rate_; }
    // Hands over a clip at the prepared rate (null removes it and stops). Waits while the audio
    // thread is using the current one (one block at most). Returns the previous clip, to be freed
    // by the caller; false (and the clip given back) when the rate does not match.
    bool setClip(std::shared_ptr<const AuditionClip> &clip);
    bool hasClip() const;
    // Never starts by itself: only setPlaying(true) starts, from the loop start. False without a clip.
    bool setPlaying(bool playing);
    bool playing() const noexcept { return playing_.load(std::memory_order_relaxed); }
    // Loop points in seconds (kept inside the clip; a loop shorter than the minimum plays the whole clip).
    void setLoop(double startSeconds, double endSeconds) noexcept;
    std::array<double, 2> loop() const noexcept;
    void restart() noexcept; // Back to the loop start (crossfaded), and the measurement restarts.
    void setTrimDb(float db) noexcept;
    float trimDb() const noexcept { return trimDb_.load(std::memory_order_relaxed); }
    double positionSeconds() const noexcept;
    bool sounding() const noexcept { return sounding_.load(std::memory_order_relaxed); }
    // Drops the measurement; level().generation then reaches levelGeneration() once the audio
    // thread has started over (an older reading never passes for a newer one).
    void restartLevel() noexcept;
    std::uint32_t levelGeneration() const noexcept;
    AuditionLevel level() const noexcept;

    // Audio thread. While the DI sounds, main (the main input's channels) gets it and every live
    // input (main and others) is faded out; the two cross over auditionFadeSeconds. Returns whether
    // the DI sounds this block.
    bool processInput(std::span<float *const> main, std::span<float *const> others, std::uint32_t frames) noexcept;
    // The main output after the chain: measured before the trim (only while nothing but the DI
    // sounds and the block is not gated; started over when applied or controls, the engine's
    // control revision, changes), then the trim applied (ramped) while the DI plays.
    void processOutput(std::span<float *const> main, std::uint32_t frames, std::uint64_t applied, bool gated,
                       std::uint64_t controls = 0) noexcept;

  private:
    std::atomic<double> rate_{48000}; // Written by prepare; read by messages too.
    // The clip: held by clip_ (message side), read by the audio thread through raw_ under mutex_
    // (it only try-locks; a missed block plays silence).
    mutable std::mutex mutex_;
    std::shared_ptr<const AuditionClip> clip_;
    const AuditionClip *raw_{};
    std::atomic<bool> playing_{}, sounding_{};
    std::atomic<double> loopStart_{0}, loopEnd_{0};
    std::atomic<std::uint32_t> restarts_{}, levelRestarts_{};
    std::atomic<float> trimDb_{0};
    std::atomic<std::uint64_t> position_{};
    // Audio thread only.
    std::uint64_t head_{}, oldHead_{};
    std::uint32_t fadeLeft_{}, fadeFrames_{1};
    float mix_{};
    bool wasPlaying_{};
    std::uint32_t seenRestarts_{}, seenLevelRestarts_{};
    float trim_{1}, trimTarget_{1}, trimStep_{};
    bool fullBlock_{};          // The last input block was DI only, all of it.
    std::uint64_t loopFrames_{};
    // Measurement (audio thread), published at each whole pass under a sequence count.
    struct Biquad {
        double b0{1}, b1{}, b2{}, a1{}, a2{};
    };
    std::array<Biquad, 2> kStages_{};
    std::array<std::array<double, 4>, 2> kState_{}; // Per channel: two stages' two states.
    bool measuring_{};
    std::uint64_t warmupLeft_{}, passFrames_{}, passLength_{}, measuredApplied_{}, measuredControls_{};
    double passSum_{}, totalSum_{};
    float passPeak_{}, totalPeak_{};
    std::uint64_t totalFrames_{}, passes_{};
    double shortMean_{}, shortCoefficient_{};
    std::atomic<std::uint64_t> sequence_{};
    std::atomic<double> publishedSum_{};
    std::atomic<std::uint64_t> publishedFrames_{}, publishedPasses_{}, publishedApplied_{};
    std::atomic<float> publishedPeak_{}, publishedShort_{};
    std::atomic<std::uint32_t> publishedRestart_{};
    void startMeasuring(std::uint64_t applied, std::uint64_t loopFrames) noexcept;
    void publish(bool cleared) noexcept;
};

} // namespace bessel
