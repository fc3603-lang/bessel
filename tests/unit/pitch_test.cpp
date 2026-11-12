#include "bessel/engine/pitch.hpp"
#include "support/test_harness.hpp"
#include <cmath>
#include <vector>
using namespace bessel;
namespace {
constexpr double tau = 6.28318530717958647692;
double cents(double measured, double expected) { return 1200 * std::log2(measured / expected); }
// A plucked-string-like tone: decaying partials, the upper ones slightly sharp
// as on a real string, and (optionally) a weak fundamental.
std::vector<float> stringTone(double hz, double rate, std::size_t frames, double level = .2,
                              double fundamental = 1, double phase = .3) {
    std::vector<float> out(frames);
    const double partials[] = {fundamental, .6, .45, .3, .2, .12};
    for (std::size_t n = 0; n < frames; ++n) {
        double sample = 0;
        for (int k = 1; k <= 6; ++k) {
            const double stretched = k * hz * std::sqrt(1 + 4e-5 * k * k);
            if (stretched < rate * .45)
                sample += partials[k - 1] * std::sin(tau * stretched * static_cast<double>(n) / rate + phase * k);
        }
        out[n] = static_cast<float>(level * sample * std::exp(-1.5 * static_cast<double>(n) / rate));
    }
    return out;
}
}
BESSEL_TEST(pitch_reads_guitar_and_bass_notes_within_a_cent_or_two, "pitch") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const auto frames = static_cast<std::size_t>(rate / 2);
        CHECK(pitchWindowFrames(rate) > 3 * rate / pitchMinimumHz && pitchWindowFrames(rate) < frames);
        // Open strings of a bass (from A1) and a guitar, a high fretted note,
        // and pitches between the notes.
        for (const double hz : {55.0, 61.74, 73.42, 82.41, 98.0, 110.0, 146.83, 196.0, 246.94, 329.63,
                                659.26, 1318.51, 84.0, 112.3, 441.7}) {
            const auto reading = detectPitch(stringTone(hz, rate, frames), rate);
            CHECK(reading.has_value());
            if (!reading) continue;
            // The stretched upper partials pull the period very slightly; a
            // pure tone must read tighter still.
            CHECK(std::abs(cents(reading->hz, hz)) < 2.0);
            CHECK(reading->clarity > .8 && reading->clarity <= 1);
            std::vector<float> pure(frames);
            for (std::size_t n = 0; n < frames; ++n) pure[n] = static_cast<float>(.1 * std::sin(tau * hz * static_cast<double>(n) / rate));
            const auto exact = detectPitch(pure, rate);
            CHECK(exact && std::abs(cents(exact->hz, hz)) < .5);
        }
    }
}
BESSEL_TEST(pitch_is_not_fooled_by_level_weak_fundamentals_or_noise, "pitch") {
    const double rate = 48000;
    const auto frames = static_cast<std::size_t>(rate / 2);
    // Quiet and loud playing read the same.
    for (const double level : {.002, .9}) {
        const auto reading = detectPitch(stringTone(110, rate, frames, level), rate);
        CHECK(reading && std::abs(cents(reading->hz, 110)) < 2);
    }
    // A weak fundamental (neck pickup far from it, small speaker) is still the pitch, not its octave.
    const auto weak = detectPitch(stringTone(82.41, rate, frames, .2, .15), rate);
    CHECK(weak && std::abs(cents(weak->hz, 82.41)) < 3);
    // Nothing to read: silence, a signal too short, hiss, and a DC offset.
    CHECK(!detectPitch(std::vector<float>(frames, 0.f), rate));
    CHECK(!detectPitch(std::vector<float>(100, .5f), rate));
    CHECK(!detectPitch(std::vector<float>(frames, .25f), rate));
    std::vector<float> hiss(frames);
    std::uint32_t seed = 7;
    for (auto &sample : hiss) { seed = seed * 1664525u + 1013904223u; sample = static_cast<float>(seed >> 8) / 8388608.f - 1; }
    CHECK(!detectPitch(hiss, rate));
    // A tone under steady hum-free noise 20 dB below it still reads.
    auto noisy = stringTone(196, rate, frames, .2);
    for (std::size_t n = 0; n < frames; ++n) noisy[n] += .01f * hiss[n];
    const auto reading = detectPitch(noisy, rate);
    CHECK(reading && std::abs(cents(reading->hz, 196)) < 3);
    CHECK(pitchWindowFrames(1000) == 0 && !detectPitch(hiss, 1000));
}
BESSEL_TEST(pitch_note_names_octaves_and_cents, "pitch") {
    const auto a = noteOf(440);
    CHECK(a.name == "A" && a.octave == 4 && std::abs(a.cents) < 1e-9);
    const auto e2 = noteOf(82.4069);
    CHECK(e2.name == "E" && e2.octave == 2 && std::abs(e2.cents) < .01);
    const auto c4 = noteOf(261.6256);
    CHECK(c4.name == "C" && c4.octave == 4 && std::abs(c4.cents) < .01);
    const auto b3 = noteOf(246.9417);
    CHECK(b3.name == "B" && b3.octave == 3);
    // 445 Hz is 19.56 cents above A4; a quarter tone below A4 rounds to G#4 +50 or A4 -50.
    CHECK_NEAR(noteOf(445).cents, 19.56, .01);
    CHECK(noteOf(445).name == "A");
    const auto flat = noteOf(440 * std::pow(2.0, -30.0 / 1200));
    CHECK(flat.name == "A" && std::abs(flat.cents + 30) < 1e-6);
    // Another reference pitch moves every note with it.
    const auto baroque = noteOf(415, 415);
    CHECK(baroque.name == "A" && baroque.octave == 4 && std::abs(baroque.cents) < 1e-9);
    CHECK(noteOf(0).name == "A" && noteOf(-5).cents == 0);
}
