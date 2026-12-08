// Catalogue cabs and the multi-point IR grid (Phase 4). References are derived from the design
// (a microphone's physical delay, comb filtering of two microphones, convolution linearity), not
// recomputed from the module's own formulas.
#include "bessel/modules/cab.hpp"
#include "bessel/modules/cab_models.hpp"
#include "bessel/modules/effects.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <tuple>
using namespace bessel;
using namespace bessel::test;
namespace {
using Signal = std::vector<std::vector<float>>;
using Settings = std::vector<std::pair<std::string, float>>;
NodeSpec cabNode(std::string type, unsigned channels = 1) {
    NodeSpec n; n.instanceId = "cabinet"; n.typeId = std::move(type); n.channels = channels; return n;
}
Signal render(Processor &p, const Signal &in, std::size_t block = 128) {
    Signal out(in.size(), std::vector<float>(in[0].size()));
    for (std::size_t at = 0; at < in[0].size(); at += block) {
        const auto n = std::min(block, in[0].size() - at);
        std::array<const float *, 2> ip{}; std::array<float *, 2> op{};
        for (std::size_t c = 0; c < in.size(); ++c) { ip[c] = in[c].data() + at; op[c] = out[c].data() + at; }
        const ConstAudioPort i{std::span<const float *const>(ip.data(), in.size())};
        const AudioPort o{std::span<float *const>(op.data(), in.size())};
        p.process({&i, 1}, {&o, 1}, static_cast<std::uint32_t>(n));
    }
    return out;
}
// A catalogue cab's impulse response with these settings (sent as a rig sends them on loading).
std::vector<float> impulseOf(const std::string &type, const Settings &set = {}, double rate = 48000, std::size_t frames = 32768) {
    auto m = makeCatalogueCab(type, cabNode(type), {rate, 128, 2});
    for (const auto &[id, v] : set) CHECK(m.processor->setParameter(id, v));
    std::vector<float> x(frames, 0.f);
    x[0] = 1;
    return render(*m.processor, {x})[0];
}
double responseDb(const std::vector<float> &h, double hz, double rate = 48000) {
    double re = 0, im = 0;
    for (std::size_t n = 0; n < h.size(); ++n) {
        const double phase = -2 * std::numbers::pi * hz * static_cast<double>(n) / rate;
        re += h[n] * std::cos(phase);
        im += h[n] * std::sin(phase);
    }
    return 20 * std::log10(std::hypot(re, im) + 1e-20);
}
// Mean dB over a band (log-spaced points).
double bandDb(const std::vector<float> &h, double from, double to, double rate = 48000) {
    double sum = 0;
    for (int k = 0; k < 8; ++k) sum += responseDb(h, from * std::pow(to / from, k / 7.0), rate);
    return sum / 8;
}
std::vector<float> noise(std::size_t n, std::uint32_t seed, float amplitude = .25f) {
    std::vector<float> x(n);
    for (auto &v : x) { seed = seed * 1664525u + 1013904223u; v = amplitude * static_cast<float>((seed >> 8) / 8388608.0 - 1); }
    return x;
}
std::vector<float> sine(double hz, std::size_t n, float amplitude = .25f, double rate = 48000) {
    std::vector<float> x(n);
    for (std::size_t k = 0; k < n; ++k) x[k] = amplitude * static_cast<float>(std::sin(2 * std::numbers::pi * hz * static_cast<double>(k) / rate));
    return x;
}
// The largest step between neighbouring samples in [from, to).
float largestStep(const std::vector<float> &y, std::size_t from, std::size_t to) {
    float step = 0;
    for (std::size_t n = std::max<std::size_t>(from, 1); n < to; ++n) step = std::max(step, std::abs(y[n] - y[n - 1]));
    return step;
}
}

// Every model is a different voicing: size shows in the low end (a 1x12 open back, a closed
// 4x12, an 8x10 bass cabinet), the cone in where its presence peak sits.
BESSEL_TEST(catalogue_cabs_differ_by_size_and_voicing, "cabs") {
    CHECK(cabModels().size() == 14);
    std::array<int, 4> perGroup{};
    for (const auto &m : cabModels()) ++perGroup[m.group];
    CHECK((perGroup == std::array<int, 4>{3, 3, 5, 3}));
    const auto open1x12 = impulseOf("cab.m001"), closed4x12 = impulseOf("cab.m008"), bass8x10 = impulseOf("cab.m014");
    // Low extension (35-55 Hz, below a guitar cabinet's box resonance) against the 1 kHz region.
    const auto low = [](const std::vector<float> &h) { return bandDb(h, 35, 55) - bandDb(h, 800, 1200); };
    std::printf("  low: 1x12 %.1f  4x12 %.1f  8x10 %.1f dB\n", low(open1x12), low(closed4x12), low(bass8x10));
    CHECK(low(closed4x12) > low(open1x12) + 3);
    CHECK(low(bass8x10) > low(closed4x12) + 3);
    // The bass cabinet's top rolls off lower than a guitar 4x12's.
    const auto top = [](const std::vector<float> &h) { return bandDb(h, 5000, 7000) - bandDb(h, 800, 1200); };
    CHECK(top(bass8x10) < top(closed4x12) - 6);
    // Each pair of models differs by at least 1.5 dB somewhere in third-octave steps 63 Hz-8 kHz.
    std::vector<std::vector<double>> curves;
    for (const auto &m : cabModels()) {
        const auto h = impulseOf(std::string(m.typeId));
        std::vector<double> c;
        for (double f = 63; f <= 8000; f *= std::pow(2.0, 1.0 / 3)) c.push_back(responseDb(h, f));
        curves.push_back(std::move(c));
    }
    for (std::size_t i = 0; i < curves.size(); ++i)
        for (std::size_t j = i + 1; j < curves.size(); ++j) {
            double most = 0;
            for (std::size_t k = 0; k < curves[i].size(); ++k) most = std::max(most, std::abs((curves[i][k] - curves[i][0]) - (curves[j][k] - curves[j][0])));
            if (most < 1.5) std::printf("  alike: %zu %zu (%.2f dB)\n", i + 1, j + 1, most);
            CHECK(most >= 1.5);
        }
}

// The same cabinet at 44.1 and 96 kHz as at 48 kHz (the design is in Hz).
BESSEL_TEST(catalogue_cab_response_does_not_depend_on_the_rate, "cabs") {
    for (const char *type : {"cab.m001", "cab.m008", "cab.m014"}) {
        const auto at48 = impulseOf(type);
        for (const double rate : {44100.0, 96000.0}) {
            const auto other = impulseOf(type, {}, rate, static_cast<std::size_t>(rate * .7));
            for (const double f : {60.0, 100.0, 250.0, 500.0, 1000.0, 2000.0, 3000.0, 4000.0, 6000.0, 8000.0})
                CHECK_NEAR(responseDb(other, f, rate), responseDb(at48, f), 1.0);
        }
    }
}

// Axis: off the dust cap towards the cone's edge the highs fall away. Distance: the proximity
// boost fades, and the sound arrives later by the path (0.074 ms per inch, 24 inches at 100 %).
BESSEL_TEST(catalogue_cab_axis_and_distance_follow_the_acoustics, "cabs") {
    const auto cap = impulseOf("cab.m008", {{"mic_a_axis", 0}}), edge = impulseOf("cab.m008", {{"mic_a_axis", 100}});
    const auto tilt = [](const std::vector<float> &h) { return bandDb(h, 4000, 7000) - bandDb(h, 400, 700); };
    std::printf("  axis: cap %.1f edge %.1f dB\n", tilt(cap), tilt(edge));
    CHECK(tilt(edge) < tilt(cap) - 6);
    const auto near = impulseOf("cab.m008", {{"mic_a_distance", 0}}), far = impulseOf("cab.m008", {{"mic_a_distance", 100}});
    const auto bass = [](const std::vector<float> &h) { return bandDb(h, 80, 160) - bandDb(h, 800, 1200); };
    std::printf("  distance: near %.1f far %.1f dB\n", bass(near), bass(far));
    CHECK(bass(far) < bass(near) - 4);
    // The delay: the lag that best lines up far with near (a common response shape, shifted).
    const auto lagOf = [](const std::vector<float> &a, const std::vector<float> &b) {
        int best = 0; double bestSum = -1e30;
        for (int lag = 0; lag < 200; ++lag) {
            double sum = 0;
            for (std::size_t n = 0; n + lag < b.size() && n < 4000; ++n) sum += double(a[n]) * b[n + lag];
            if (sum > bestSum) { bestSum = sum; best = lag; }
        }
        return best;
    };
    // Same voicing, delay only: compare the 100 % output with a 0 % output carrying the far
    // filters is not possible, so measure each against the grille position's response shape.
    const double expected = 24 * .074e-3 * 48000; // 85.2 samples.
    const auto lag = lagOf(near, far);
    std::printf("  delay: %d samples (expected %.1f)\n", lag, expected);
    CHECK(std::abs(lag - expected) <= 2);
    const auto half = impulseOf("cab.m008", {{"mic_a_distance", 50}});
    CHECK(std::abs(lagOf(near, half) - expected / 2) <= 2);
}

// Two microphones: the same voicing and place, B inverted at A's level, cancel; B 6 inches further
// back combs the sum, a notch at 1 / (2 dt) and a peak at 1 / dt.
BESSEL_TEST(catalogue_cab_two_microphones_interfere_as_sound_does, "cabs") {
    const Settings same{{"mode", 1}, {"mic_b", 0}, {"mic_b_axis", 25}, {"mic_a_distance", 0}, {"b_level", 0}};
    auto inverted = same;
    inverted.push_back({"mic_b_distance", 0});
    inverted.push_back({"b_polarity", 1});
    const auto x = noise(48000, 5);
    const auto alone = impulseOf("cab.m006", {{"mic_a_distance", 0}});
    const auto nulled = impulseOf("cab.m006", inverted);
    double a = 0, z = 0;
    for (std::size_t n = 0; n < 8000; ++n) { a += double(alone[n]) * alone[n]; z += double(nulled[n]) * nulled[n]; }
    std::printf("  null: %.1f dB\n", 10 * std::log10(z / a + 1e-30));
    CHECK(z < a * 1e-6);
    auto combed = same;
    combed.push_back({"mic_b_distance", 25}); // 6 inches: 0.444 ms.
    const auto both = impulseOf("cab.m006", combed);
    const double dt = 6 * .074e-3, notch = 1 / (2 * dt), peak = 1 / dt;
    const double atNotch = responseDb(both, notch) - responseDb(alone, notch), atPeak = responseDb(both, peak) - responseDb(alone, peak);
    std::printf("  comb: notch %.0f Hz %.1f dB, peak %.0f Hz %+.1f dB\n", notch, atNotch, peak, atPeak);
    CHECK(atNotch < -12);
    CHECK(atPeak > 3);
}

// Loading sends the defaults: the module starts as it would with them; a microphone change, a
// jump of Axis or Distance while playing glide (no step larger than the music's own); silence
// leaves no subnormals.
BESSEL_TEST(catalogue_cab_changes_glide_and_silence_settles, "cabs") {
    for (const auto &model : cabModels()) {
        const std::string type(model.typeId);
        auto fresh = makeCatalogueCab(type, cabNode(type, 2), {48000, 128, 2});
        auto loaded = makeCatalogueCab(type, cabNode(type, 2), {48000, 128, 2});
        for (const auto &d : effectParameters(type)) CHECK(loaded.processor->setParameter(d.id, d.defaultValue));
        const auto x = noise(4800, 9);
        CHECK(render(*fresh.processor, {x, x}) == render(*loaded.processor, {x, x}));
    }
    for (const auto &[id, from, to] : std::vector<std::tuple<const char *, float, float>>{
             {"mic_a", 0, 2}, {"mic_a", 2, 5}, {"mic_a_axis", 0, 100}, {"mic_a_distance", 0, 100}, {"mic_a_distance", 100, 0}}) {
        auto m = makeCatalogueCab("cab.m008", cabNode("cab.m008"), {48000, 128, 2});
        CHECK(m.processor->setParameter(id, from));
        const auto x = sine(110, 48000, .25f);
        Signal y(1, std::vector<float>(x.size()));
        for (std::size_t at = 0; at < x.size(); at += 128) {
            if (at == 24064) CHECK(m.processor->setParameterSmooth(id, to, 64));
            const float *in[] = {x.data() + at};
            float *out[] = {y[0].data() + at};
            const ConstAudioPort ip{std::span<const float *const>(in, 1)};
            const AudioPort op{std::span<float *const>(out, 1)};
            m.processor->process({&ip, 1}, {&op, 1}, 128);
        }
        const auto steady = std::max(largestStep(y[0], 12000, 24064), largestStep(y[0], 40000, 48000));
        const auto change = largestStep(y[0], 24064, 30000);
        std::printf("  %s %g->%g: step %.4f (steady %.4f)\n", id, from, to, change, steady);
        CHECK(change <= steady * 1.5f);
    }
    auto m = makeCatalogueCab("cab.m014", cabNode("cab.m014", 2), {48000, 128, 2});
    CHECK(m.processor->setParameter("mode", 1));
    auto x = noise(96000, 3);
    std::fill(x.begin() + 4800, x.end(), 0.f);
    const auto y = render(*m.processor, {x, x});
    for (const auto &channel : y)
        for (std::size_t n = 48000; n < channel.size(); ++n) CHECK(std::fpclassify(channel[n]) != FP_SUBNORMAL);
}

// A glide ends exactly where a direct setting is: once the change has settled, a cab that glided
// there plays what one loaded at those settings plays (the filters land on the target).
BESSEL_TEST(catalogue_cab_glides_end_on_the_target, "cabs") {
    const Settings start{{"mic_a", 0}, {"mic_a_axis", 0}, {"mic_a_distance", 0}};
    const Settings end{{"mic_a", 3}, {"mic_a_axis", 100}, {"mic_a_distance", 100}};
    for (const auto &[id, target] : end) {
        auto glided = makeCatalogueCab("cab.m008", cabNode("cab.m008"), {48000, 128, 2});
        auto direct = makeCatalogueCab("cab.m008", cabNode("cab.m008"), {48000, 128, 2});
        for (const auto &[i, v] : start) {
            CHECK(glided.processor->setParameter(i, v));
            CHECK(direct.processor->setParameter(i, i == id ? target : v));
        }
        const auto x = noise(96000, 5);
        Signal a(1, std::vector<float>(x.size())), b = a;
        for (std::size_t at = 0; at < x.size(); at += 128) {
            if (at == 24064) CHECK(glided.processor->setParameterSmooth(id, target, 64));
            for (auto [m, out] : {std::pair{glided.processor.get(), &a}, std::pair{direct.processor.get(), &b}}) {
                const float *in[] = {x.data() + at};
                float *o[] = {(*out)[0].data() + at};
                const ConstAudioPort ip{std::span<const float *const>(in, 1)};
                const AudioPort op{std::span<float *const>(o, 1)};
                m->process({&ip, 1}, {&op, 1}, 128);
            }
        }
        double diff = 0, level = 0;
        for (std::size_t n = 72000; n < x.size(); ++n) { diff += std::pow(a[0][n] - b[0][n], 2); level += std::pow(b[0][n], 2); }
        const double db = 10 * std::log10(diff / level + 1e-30);
        std::printf("  %s: settled residual %.1f dB\n", id.c_str(), db);
        CHECK(db < -80);
    }
}

// The grid: its points at unit energy and minimum phase; at a point exactly that point's
// convolution; between points the bilinear blend of theirs (convolution is linear); a sweep
// across the grid while playing does not click; nothing allocates.
BESSEL_TEST(cab_grid_blends_its_points_exactly_and_smoothly, "cabs") {
    CabGrid raw{48000, {0, .5f, 1}, {0, 1}, {}};
    for (std::uint32_t p = 0; p < 6; ++p) {
        auto h = noise(700, 100 + p, 1);
        for (std::size_t n = 0; n < h.size(); ++n) h[n] *= static_cast<float>(std::exp(-double(n) / 120) * (n < 20 + 5 * p ? .2 : 1));
        raw.points.push_back(std::move(h));
    }
    const auto grid = prepareCabGrid(raw, 48000);
    for (std::size_t p = 0; p < grid.points.size(); ++p) {
        const auto &h = grid.points[p];
        double energy = 0;
        for (const float v : h) energy += double(v) * v;
        CHECK_NEAR(energy, 1.0, 1e-3);
        // Minimum phase: at every point at least as much of its energy has arrived as of the
        // original's (same magnitude).
        double original = 0, total = 0, sofar = 0, osofar = 0;
        for (const float v : raw.points[p]) total += double(v) * v;
        for (std::size_t n = 0; n < 200; ++n) {
            sofar += double(h[n]) * h[n];
            osofar += double(raw.points[p][n]) * raw.points[p][n] / total;
            CHECK(sofar >= osofar - 1e-3);
        }
        (void)original;
    }
    const auto convolve = [](const std::vector<float> &x, const std::vector<float> &h) {
        std::vector<float> y(x.size());
        for (std::size_t n = 0; n < x.size(); ++n) {
            double s = 0;
            for (std::size_t k = 0; k <= n && k < h.size(); ++k) s += double(h[k]) * x[n - k];
            y[n] = static_cast<float>(s);
        }
        return y;
    };
    const auto x = noise(3000, 77);
    struct Place { float axis, distance; std::array<float, 6> weights; };
    for (const auto &place : std::vector<Place>{{0, 0, {1, 0, 0, 0, 0, 0}}, {100, 100, {0, 0, 0, 0, 0, 1}},
                                                {50, 0, {0, 0, 1, 0, 0, 0}}, {25, 50, {.25f, .25f, .25f, .25f, 0, 0}},
                                                {75, 20, {0, 0, .4f, .1f, .4f, .1f}}}) {
        auto m = makeCabGridModule(cabNode("cab.grid"), {48000, 128, 2}, grid);
        CHECK(m.processor->setParameter("axis", place.axis));
        CHECK(m.processor->setParameter("distance", place.distance));
        std::vector<float> h(grid.points[0].size(), 0.f);
        for (std::size_t p = 0; p < 6; ++p)
            for (std::size_t n = 0; n < h.size(); ++n) h[n] += place.weights[p] * grid.points[p][n];
        const auto expected = convolve(x, h);
        const auto y = render(*m.processor, {x}, 97)[0];
        float worst = 0;
        for (std::size_t n = 0; n < y.size(); ++n) worst = std::max(worst, std::abs(y[n] - expected[n]));
        CHECK(worst < 1e-4f);
    }
    // A sweep across the whole grid while a tone plays.
    auto m = makeCabGridModule(cabNode("cab.grid"), {48000, 128, 2}, grid);
    const auto tone = sine(220, 48000);
    std::vector<float> y(tone.size());
    std::size_t allocations = 0;
    for (std::size_t at = 0; at < tone.size(); at += 128) {
        AllocationProbe probe;
        if (at == 12032) { CHECK(m.processor->setParameterSmooth("axis", 0, 64)); CHECK(m.processor->setParameterSmooth("distance", 100, 64)); }
        if (at == 24064) CHECK(m.processor->setParameterSmooth("axis", 100, 64));
        const float *in[] = {tone.data() + at};
        float *out[] = {y.data() + at};
        const ConstAudioPort ip{std::span<const float *const>(in, 1)};
        const AudioPort op{std::span<float *const>(out, 1)};
        m.processor->process({&ip, 1}, {&op, 1}, 128);
        allocations += allocationCount + deallocationCount;
    }
    CHECK(allocations == 0);
    // Each position's own gain at the tone differs: the steps while moving stay within the
    // larger of the two ends'.
    const auto steady = std::max(largestStep(y, 4000, 12032), largestStep(y, 40000, 48000));
    const auto moving = largestStep(y, 12032, 40000);
    std::printf("  grid sweep: step %.4f (steady %.4f)\n", moving, steady);
    CHECK(moving <= steady * 1.5f);
}
