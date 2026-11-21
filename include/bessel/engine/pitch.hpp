#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bessel {

// Monophonic pitch detection for the tuner. Not realtime: call it away from
// the audio thread on a snapshot of recent input.
struct PitchReading {
    double hz{};
    double clarity{}; // 0..1: how periodic the signal is at that pitch.
};
inline constexpr double pitchMinimumHz = 55.0, pitchMaximumHz = 1400.0;
// Frames of signal needed at a sample rate to resolve pitchMinimumHz.
[[nodiscard]] std::uint32_t pitchWindowFrames(double sampleRate);
// The fundamental of `signal` (its newest pitchWindowFrames are used), or
// nothing when it is too quiet, too short or not clearly pitched.
[[nodiscard]] std::optional<PitchReading> detectPitch(std::span<const float> signal, double sampleRate);

// Monophonic pitch tracking inside a module's process (Pitch, Synth): the tuner's YIN on the
// signal decimated to about realtimePitchRate, every realtimePitchHop decimated frames, over
// buffers made by prepare. push never allocates and does at most one analysis (bounded work).
// The reading holds the last pitch found; clear() forgets it.
inline constexpr double realtimePitchRate = 12000.0;
inline constexpr std::uint32_t realtimePitchHop = 128;
inline constexpr std::uint32_t realtimePitchRefineFrames = 2048; // The fine period's span at most.
class RealtimePitchTracker {
  public:
    void prepare(double sampleRate);
    void push(float sample) noexcept;
    void clear() noexcept;
    // The latest pitch found (Hz), or 0 before any; heard() is false while the input is too
    // quiet or not clearly pitched.
    [[nodiscard]] double hz() const noexcept { return hz_; }
    [[nodiscard]] bool heard() const noexcept { return heard_; }

  private:
    void analyse() noexcept;
    double rate_{}, decimatedRate_{};
    std::uint32_t factor_{1}, phase_{}, since_{}, filled_{}, cursor_{};
    std::vector<float> ring_, full_; // Decimated, and at the input rate (for the fine period).
    std::uint32_t fullCursor_{};
    std::vector<double> difference_;
    std::vector<float> window_, fullWindow_;
    double z1a_{}, z2a_{}, z1b_{}, z2b_{}; // Two anti-alias biquad stages.
    double b0_{}, b1_{}, b2_{}, a1_{}, a2_{};
    double hz_{};
    bool heard_{};
};

struct NoteReading {
    std::string_view name; // "C", "C#", ... "B"
    int octave{};          // Scientific: A4 = 440 Hz.
    double cents{};        // -50..+50 from that note.
};
[[nodiscard]] NoteReading noteOf(double hz, double a4 = 440.0);

} // namespace bessel
