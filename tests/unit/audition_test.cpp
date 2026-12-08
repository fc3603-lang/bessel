// DI audition player (Phase 6): resampling, the loop, live input muted while the DI plays, the
// loudness measurement and the trim. References come from what each part is meant to do (a sine
// stays a sine through the resampler and through a loop of whole periods, BS.1770's -3.01 for a
// full-scale 1 kHz sine in one channel), not from the code under test.
#include "bessel/engine/audition.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>
using namespace bessel;
namespace {
constexpr double pi = std::numbers::pi;
AuditionClip sine(double rate, double hz, double seconds, float amplitude = .5f, std::size_t channels = 1) {
    AuditionClip clip;
    clip.sampleRate = rate;
    const auto frames = static_cast<std::size_t>(std::llround(seconds * rate));
    clip.channels.assign(channels, std::vector<float>(frames));
    for (std::size_t c = 0; c < channels; ++c)
        for (std::size_t n = 0; n < frames; ++n)
            clip.channels[c][n] = amplitude * static_cast<float>(std::sin(2 * pi * hz * static_cast<double>(n) / rate));
    return clip;
}
AuditionClip constant(double rate, float value, double seconds) {
    AuditionClip clip;
    clip.sampleRate = rate;
    clip.channels.assign(1, std::vector<float>(static_cast<std::size_t>(std::llround(seconds * rate)), value));
    return clip;
}
bool refused(const AuditionClip &clip) {
    try {
        checkAuditionClip(clip);
    } catch (const std::invalid_argument &) {
        return true;
    }
    return false;
}
// Runs the player over `frames` frames in blocks of `block`: a live input of `live` on a mono main
// input and one other input channel, an identity chain (output = input), applied request `applied`.
struct Run {
    std::vector<float> main, other;
};
Run play(AuditionPlayer &player, std::uint32_t frames, std::uint32_t block = 256, float live = 0,
         std::uint64_t applied = 1, bool gated = false, std::uint64_t controls = 0) {
    Run run;
    std::vector<float> a(block), b(block);
    for (std::uint32_t done = 0; done < frames; done += block) {
        const auto count = std::min(block, frames - done);
        std::fill(a.begin(), a.end(), live);
        std::fill(b.begin(), b.end(), live);
        float *main[] = {a.data()};
        float *other[] = {b.data()};
        player.processInput(main, other, count);
        player.processOutput(main, count, applied, gated, controls);
        run.main.insert(run.main.end(), a.begin(), a.begin() + count);
        run.other.insert(run.other.end(), b.begin(), b.begin() + count);
    }
    return run;
}
} // namespace

BESSEL_TEST(audition_clips_are_checked, "audition") {
    CHECK(!refused(sine(48000, 100, 1)));
    CHECK(refused(sine(48000, 100, .2)));                 // Too short.
    CHECK(refused(sine(48000, 100, 1, .5f, 3)));          // Three channels.
    auto bad = sine(48000, 100, 1);
    bad.channels[0][100] = std::nanf("");
    CHECK(refused(bad));
    auto uneven = sine(48000, 100, 1, .5f, 2);
    uneven.channels[1].pop_back();
    CHECK(refused(uneven));
    CHECK(refused(sine(4000, 100, 1)));                   // Rate.
    CHECK(auditionHash(sine(48000, 100, 1)) == auditionHash(sine(48000, 100, 1)));
    CHECK(auditionHash(sine(48000, 100, 1)) != auditionHash(sine(48000, 101, 1)));
}

BESSEL_TEST(audition_resampling_keeps_a_sine, "audition") {
    for (const auto [from, to] : {std::pair{44100.0, 48000.0}, std::pair{48000.0, 44100.0}, std::pair{48000.0, 96000.0},
                                  std::pair{96000.0, 48000.0}}) {
        const auto clip = sine(from, 1000, 1, .5f, 2);
        const auto out = resampleAudition(clip, to);
        CHECK(out.sampleRate == to);
        CHECK(out.channels.size() == 2);
        CHECK(std::llabs(static_cast<long long>(out.frames()) - std::llround(to)) <= 1);
        // Away from the ends (the kernel's half width), the converted sine is the sine at the new rate.
        double error = 0, power = 0;
        for (std::size_t n = static_cast<std::size_t>(to * .1); n < static_cast<std::size_t>(to * .9); ++n) {
            const double want = .5 * std::sin(2 * pi * 1000 * static_cast<double>(n) / to);
            error += (out.channels[1][n] - want) * (out.channels[1][n] - want);
            power += want * want;
        }
        CHECK(10 * std::log10(error / power) < -80);
    }
    const auto same = sine(48000, 1000, .5);
    CHECK(resampleAudition(same, 48000).channels == same.channels);
    std::stop_source stop;
    stop.request_stop();
    CHECK(resampleAudition(sine(44100, 1000, 1), 48000, stop.get_token()).channels.empty());
}

BESSEL_TEST(audition_never_plays_by_itself_and_replaces_the_live_input, "audition") {
    AuditionPlayer player;
    player.prepare(48000);
    CHECK(!player.setPlaying(true)); // No clip.
    auto clip = std::make_shared<const AuditionClip>(constant(48000, .25f, 1));
    auto wrong = std::make_shared<const AuditionClip>(constant(44100, .25f, 1));
    CHECK(!player.setClip(wrong));
    CHECK(player.setClip(clip) && !clip);
    // Loaded, never started: the live input passes untouched.
    auto run = play(player, 4800, 256, .5f);
    CHECK(std::all_of(run.main.begin(), run.main.end(), [](float v) { return v == .5f; }));
    CHECK(std::all_of(run.other.begin(), run.other.end(), [](float v) { return v == .5f; }));
    CHECK(!player.playing() && !player.sounding());
    // Playing: the DI in place of every live input, crossed over 10 ms with no step larger than
    // the straight crossfade's.
    CHECK(player.setPlaying(true));
    run = play(player, 4800, 256, .5f);
    const std::size_t fade = 480;
    for (std::size_t n = fade; n < run.main.size(); ++n) {
        CHECK(run.main[n] == .25f);
        CHECK(run.other[n] == 0.f);
    }
    for (std::size_t n = 1; n < run.main.size(); ++n) CHECK(std::abs(run.main[n] - run.main[n - 1]) <= .25f / fade + 1e-6f);
    CHECK(player.sounding());
    // Stopped: back to the live input the same way.
    CHECK(player.setPlaying(false));
    run = play(player, 4800, 256, .5f);
    for (std::size_t n = fade; n < run.main.size(); ++n) CHECK(run.main[n] == .5f && run.other[n] == .5f);
    for (std::size_t n = 1; n < run.main.size(); ++n) CHECK(std::abs(run.main[n] - run.main[n - 1]) <= .25f / fade + 1e-6f);
    CHECK(!player.sounding());
    // prepare stops it and drops the clip: nothing plays again until asked.
    CHECK(player.setPlaying(true));
    player.prepare(48000);
    CHECK(!player.playing() && !player.hasClip());
}

BESSEL_TEST(audition_loop_seams_are_seamless, "audition") {
    AuditionPlayer player;
    player.prepare(48000);
    // 480 Hz is 100 frames a period: a loop 0.1-0.3 s is 96 whole periods, and must play as the
    // unbroken sine (a crossfade that bumps correlated material fails this).
    auto clip = std::make_shared<const AuditionClip>(sine(48000, 480, 1, .5f));
    CHECK(player.setClip(clip));
    player.setLoop(.1, .3);
    CHECK(player.setPlaying(true));
    const auto run = play(player, 48000, 333);
    for (std::size_t n = 480; n < run.main.size(); ++n) {
        const double want = .5 * std::sin(2 * pi * 480 * static_cast<double>(n + 4800) / 48000);
        CHECK(std::abs(run.main[n] - want) < 2e-5);
    }
    // A seam that is not whole periods: crossfaded, never a step larger than the sine's own.
    player.setLoop(.1, .30123);
    const auto other = play(player, 48000, 333);
    double steady = 0, worst = 0;
    for (std::size_t n = 1; n < run.main.size(); ++n) steady = std::max(steady, double(std::abs(run.main[n] - run.main[n - 1])));
    for (std::size_t n = 1; n < other.main.size(); ++n) worst = std::max(worst, double(std::abs(other.main[n] - other.main[n - 1])));
    CHECK(worst <= steady * 1.05);
    // The loop moved after the head and restarted: still bounded.
    player.setLoop(.5, .7);
    player.restart();
    const auto moved = play(player, 9600, 128);
    for (std::size_t n = 1; n < moved.main.size(); ++n) CHECK(std::abs(moved.main[n] - moved.main[n - 1]) <= steady * 1.05);
    CHECK(player.positionSeconds() >= .5 && player.positionSeconds() <= .7);
    // A loop to the clip's very end (the whole clip, as the bar starts): the outgoing side has no
    // samples past the end, so the loop ends a fade earlier and the wrap is still crossfaded.
    auto level = std::make_shared<const AuditionClip>(constant(48000, .25f, 1));
    CHECK(player.setClip(level));
    for (const double end : {1.0, .995}) {
        player.setLoop(0, end);
        player.restart();
        const auto whole = play(player, 48000 * 3, 256);
        for (std::size_t n = 960; n < whole.main.size(); ++n) CHECK(whole.main[n] == .25f);
    }
}

BESSEL_TEST(audition_stereo_di_folds_onto_a_mono_input, "audition") {
    AuditionPlayer player;
    player.prepare(48000);
    AuditionClip stereo = constant(48000, .5f, 1);
    stereo.channels.push_back(std::vector<float>(stereo.channels[0].size(), .1f));
    auto clip = std::make_shared<const AuditionClip>(std::move(stereo));
    CHECK(player.setClip(clip));
    CHECK(player.setPlaying(true));
    const auto run = play(player, 4800);
    CHECK_NEAR(run.main.back(), .3, 1e-6); // The two channels' mean.
    // And onto a stereo input, each to its own side.
    std::vector<float> l(256), r(256);
    float *main[] = {l.data(), r.data()};
    player.processInput(main, {}, 256);
    CHECK(l.back() == .5f && r.back() == .1f);
}

BESSEL_TEST(audition_measures_whole_passes_k_weighted, "audition") {
    AuditionPlayer player;
    player.prepare(48000);
    // A full-scale 1 kHz sine in one channel reads -3.01 (BS.1770's K-weighting is about 0 dB at 1 kHz).
    auto clip = std::make_shared<const AuditionClip>(sine(48000, 1000, 2, 1.f));
    CHECK(player.setClip(clip));
    player.setLoop(0, 1); // One second a pass.
    CHECK(player.setPlaying(true));
    play(player, 48000 * 2, 256, 0, 7);
    auto level = player.level();
    CHECK(level.passes >= 1 && !level.valid()); // Under the 2 s minimum.
    play(player, 48000 * 2, 256, 0, 7);
    level = player.level();
    CHECK(level.valid() && level.applied == 7);
    CHECK(level.seconds == static_cast<double>(level.passes));
    CHECK_NEAR(level.averageDb, -3.01, .1);
    CHECK_NEAR(level.peakDb, 0, .01);
    CHECK_NEAR(level.shortDb, -3.01, .3);
    // Another rig applied: starts over (with a warm-up) under the new request.
    play(player, 4800, 256, 0, 8);
    level = player.level();
    CHECK(level.applied == 8 && level.passes == 0);
    // So does a knob (the engine's control revision): no pass mixes before and after it.
    play(player, 48000 * 3, 256, 0, 8, false, 1);
    CHECK(player.level().passes >= 1);
    play(player, 4800, 256, 0, 8, false, 2);
    CHECK(player.level().passes == 0);
    // Gated blocks and the live input never count; the last whole passes stay readable.
    play(player, 48000 * 3, 256, 0, 8);
    CHECK(player.level().valid());
    play(player, 48000, 256, 0, 8, true);
    CHECK(player.level().valid() && player.level().applied == 8);
    // restartLevel: no reading from before it passes for one after it.
    const auto generation = player.levelGeneration();
    player.restartLevel();
    CHECK(player.level().generation != player.levelGeneration());
    play(player, 256, 256, 0, 8);
    CHECK(player.level().generation == player.levelGeneration() && player.level().passes == 0);
    CHECK(player.levelGeneration() == generation + 1);
    // Silence measures as silence (the caller refuses to match it), never as a number of infinity.
    auto quiet = std::make_shared<const AuditionClip>(constant(48000, 0, 1));
    CHECK(player.setClip(quiet));
    player.setLoop(0, 1);
    play(player, 48000 * 4, 256, 0, 9);
    level = player.level();
    CHECK(level.valid() && level.averageDb < auditionSilentDb && std::isfinite(level.averageDb));
}

BESSEL_TEST(audition_trim_ramps_and_is_limited, "audition") {
    AuditionPlayer player;
    player.prepare(48000);
    auto clip = std::make_shared<const AuditionClip>(constant(48000, .25f, 1));
    CHECK(player.setClip(clip));
    CHECK(player.setPlaying(true));
    play(player, 4800);
    player.setTrimDb(6.0206f);
    auto run = play(player, 4800);
    CHECK_NEAR(run.main.back(), .5, 1e-4);
    for (std::size_t n = 1; n < run.main.size(); ++n) CHECK(std::abs(run.main[n] - run.main[n - 1]) <= .25f / 960 + 1e-6f);
    // Never on the live input: stopped, the trim ramps back to unity while the DI fades out.
    CHECK(player.setPlaying(false));
    run = play(player, 4800, 256, .25f);
    CHECK(run.main.back() == .25f);
    for (std::size_t n = 1; n < run.main.size(); ++n) CHECK(std::abs(run.main[n] - run.main[n - 1]) <= .5f / 480 + 1e-6f);
    CHECK(player.setPlaying(true));
    play(player, 4800);
    player.setTrimDb(40);
    CHECK(player.trimDb() == auditionTrimLimitDb);
    player.setTrimDb(std::nanf(""));
    CHECK(player.trimDb() == 0);
    run = play(player, 4800);
    CHECK(run.main.back() == .25f);
}

BESSEL_TEST(audition_audio_thread_does_not_allocate, "audition") {
    AuditionPlayer player;
    player.prepare(48000);
    auto clip = std::make_shared<const AuditionClip>(sine(48000, 220, 1, .5f, 2));
    CHECK(player.setClip(clip));
    player.setLoop(.2, .4);
    std::vector<float> l(512), r(512), o(512);
    float *main[] = {l.data(), r.data()};
    float *other[] = {o.data()};
    const auto block = [&](std::uint64_t applied) {
        bessel::test::AllocationProbe probe;
        player.processInput(main, other, 512);
        player.processOutput(main, 512, applied, false);
        CHECK(bessel::test::allocationCount == 0 && bessel::test::deallocationCount == 0);
    };
    player.setPlaying(true);
    for (int i = 0; i < 200; ++i) block(1);                 // Start, many loop wraps, passes published.
    player.setLoop(.6, .9);
    player.restart();
    player.setTrimDb(-6);
    for (int i = 0; i < 50; ++i) block(2);                  // Loop change, restart, new rig, trim.
    player.setPlaying(false);
    for (int i = 0; i < 4; ++i) block(2);                   // Stop.
}
