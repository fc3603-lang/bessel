#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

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

struct NoteReading {
    std::string_view name; // "C", "C#", ... "B"
    int octave{};          // Scientific: A4 = 440 Hz.
    double cents{};        // -50..+50 from that note.
};
[[nodiscard]] NoteReading noteOf(double hz, double a4 = 440.0);

} // namespace bessel
