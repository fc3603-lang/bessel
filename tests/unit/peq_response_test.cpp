// eq.parametric's response function (the curve an editor draws, Phase 5) against the module's
// sound: steady sines through the module, measured by a least-squares fit, and design anchors
// derived from what each filter is meant to do (a peak's gain at its centre, Butterworth's
// -3.01 dB at the corner and 12 / 24 dB per octave, a shelf's gain and its half at the corner),
// not from the function under test.
#include "bessel/engine/engine.hpp"
#include "bessel/engine/signal_tap.hpp"
#include "bessel/modules/effects.hpp"
#include "support/test_harness.hpp"
#include <cmath>
#include <numbers>
#include <vector>
using namespace bessel;
namespace {
std::string key(std::size_t band, const char *name) { return "b" + std::to_string(band + 1) + "_" + name; }
// A module set to these bands (each band's on, type, slope, frequency, Q and gain).
ModuleDefinition peqWith(const std::vector<PeqBand> &bands, double rate) {
    NodeSpec node; node.instanceId = "peq"; node.typeId = "eq.parametric"; node.channels = 1;
    auto m = makeBuiltinRegistry().create(node, {rate, 256, 2});
    for (std::size_t b = 0; b < peqBands; ++b) {
        const PeqBand off{false};
        const auto &band = b < bands.size() ? bands[b] : off;
        CHECK(m.processor->setParameter(key(b, "on"), band.on ? 1.f : 0.f));
        CHECK(m.processor->setParameter(key(b, "type"), static_cast<float>(band.type)));
        CHECK(m.processor->setParameter(key(b, "slope"), static_cast<float>(band.slope)));
        CHECK(m.processor->setParameter(key(b, "freq"), static_cast<float>(band.hz)));
        CHECK(m.processor->setParameter(key(b, "q"), static_cast<float>(band.q)));
        CHECK(m.processor->setParameter(key(b, "gain"), static_cast<float>(band.gainDb)));
    }
    m.processor->reset();
    return m;
}
// The module's gain (dB) for a steady sine at hz: settled, then fitted with a sine and a cosine.
double measuredDb(Processor &p, double hz, double rate) {
    p.reset();
    const std::size_t settle = static_cast<std::size_t>(rate * .6), measure = static_cast<std::size_t>(rate * .2);
    std::vector<float> x(settle + measure);
    const double w = 2 * std::numbers::pi * hz / rate;
    for (std::size_t n = 0; n < x.size(); ++n) x[n] = static_cast<float>(.25 * std::sin(w * static_cast<double>(n)));
    std::vector<float> y(x.size());
    for (std::size_t at = 0; at < x.size(); at += 256) {
        const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(256, x.size() - at));
        const float *in[] = {x.data() + at};
        float *out[] = {y.data() + at};
        const ConstAudioPort ip{std::span<const float *const>(in, 1)};
        const AudioPort op{std::span<float *const>(out, 1)};
        p.process({&ip, 1}, {&op, 1}, count);
    }
    double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0;
    for (std::size_t n = settle; n < y.size(); ++n) {
        const double s = std::sin(w * static_cast<double>(n)), c = std::cos(w * static_cast<double>(n));
        ss += s * s; cc += c * c; sc += s * c; ys += y[n] * s; yc += y[n] * c;
    }
    const double det = ss * cc - sc * sc, a = (ys * cc - yc * sc) / det, b = (yc * ss - ys * sc) / det;
    return 20 * std::log10(std::hypot(a, b) / .25);
}
std::vector<double> testFrequencies() {
    std::vector<double> f;
    for (int k = 0; k < 16; ++k) f.push_back(30 * std::pow(18000.0 / 30, k / 15.0));
    return f;
}
} // namespace

// Every type and slope, one band at a time and all five in series, at two rates: the curve is
// the measured sound within 0.05 dB (where the sound is above -60 dB).
BESSEL_TEST(peq_curve_is_the_measured_response, "effects") {
    const std::vector<std::vector<PeqBand>> cases{
        {{true, 0, 0, 1000, 2, 9}},     {{true, 0, 0, 150, .5, -12}},   {{true, 1, 0, 200, 1, 8}},
        {{true, 2, 0, 5000, 1, -10}},   {{true, 3, 0, 120, 1, 0}},      {{true, 3, 1, 120, 1, 0}},
        {{true, 4, 0, 4000, 1, 0}},     {{true, 4, 1, 4000, 1, 0}},
        {{true, 3, 1, 60, 1, 0}, {true, 1, 0, 180, 1, -4}, {true, 0, 0, 900, 4, 6}, {true, 2, 0, 3500, 1, 5}, {true, 4, 0, 12000, 1, 0}},
    };
    double worst = 0;
    for (const double rate : {48000.0, 44100.0})
        for (const auto &bands : cases) {
            auto m = peqWith(bands, rate);
            for (const double hz : testFrequencies()) {
                const double expected = peqResponseDb(bands, rate, hz);
                if (expected < -60) continue;
                const double got = measuredDb(*m.processor, hz, rate);
                worst = std::max(worst, std::abs(got - expected));
                if (std::abs(got - expected) >= .05)
                    std::printf("  rate %g type %d slope %d at %.0f Hz: curve %.3f, sound %.3f dB\n", rate, bands[0].type,
                                bands[0].slope, hz, expected, got);
                CHECK(std::abs(got - expected) < .05);
            }
        }
    std::printf("  largest difference %.4f dB\n", worst);
    // A band that is off, or a flat peak, is no response at all.
    CHECK(peqBandResponseDb({false, 3, 1, 1000, 1, 0}, 48000, 100) == 0);
    CHECK(std::abs(peqBandResponseDb({true, 0, 0, 1000, 1, 0}, 48000, 777)) < 1e-9);
}

// What each filter is designed to do, measured on the sound.
BESSEL_TEST(peq_bands_do_what_they_are_designed_to, "effects") {
    const double rate = 48000;
    const auto sound = [&](PeqBand band, double hz) { auto m = peqWith({band}, rate); return measuredDb(*m.processor, hz, rate); };
    CHECK(std::abs(sound({true, 0, 0, 1000, 2, 9}, 1000) - 9) < .02);   // A peak's gain at its centre.
    CHECK(std::abs(sound({true, 0, 0, 1000, 2, -12}, 1000) + 12) < .02);
    for (int slope = 0; slope < 2; ++slope) {
        CHECK(std::abs(sound({true, 3, slope, 1000, 1, 0}, 1000) + 3.0103) < .02); // Butterworth corners.
        CHECK(std::abs(sound({true, 4, slope, 1000, 1, 0}, 1000) + 3.0103) < .02);
        // Far below a high-pass, or far above a low-pass (and far below the top of the band, where
        // the bilinear transform makes it steeper): 12 or 24 dB per octave.
        const double perOctave = 12.0 * (slope + 1);
        const double hp = sound({true, 3, slope, 2000, 1, 0}, 250) - sound({true, 3, slope, 2000, 1, 0}, 125);
        const double lp = sound({true, 4, slope, 100, 1, 0}, 800) - sound({true, 4, slope, 100, 1, 0}, 1600);
        std::printf("  slope %d: high-pass %.2f, low-pass %.2f dB per octave\n", slope, hp, lp);
        CHECK(std::abs(hp - perOctave) < .3);
        CHECK(std::abs(lp - perOctave) < .3);
    }
    // Shelves: their gain far into the shelf, nothing far outside it, half the gain at the corner.
    CHECK(std::abs(sound({true, 1, 0, 300, 1, 8}, 30) - 8) < .1);
    CHECK(std::abs(sound({true, 1, 0, 300, 1, 8}, 8000)) < .05);
    CHECK(std::abs(sound({true, 1, 0, 300, 1, 8}, 300) - 4) < .02);
    CHECK(std::abs(sound({true, 2, 0, 3000, 1, -10}, 18000) + 10) < .2);
    CHECK(std::abs(sound({true, 2, 0, 3000, 1, -10}, 100)) < .05);
    CHECK(std::abs(sound({true, 2, 0, 3000, 1, -10}, 3000) + 5) < .02);
}

// The tapped Parametric EQ sounds as the registered one and writes what it passes on to its tap.
BESSEL_TEST(peq_tap_writes_its_output_and_changes_nothing, "effects") {
    NodeSpec node; node.instanceId = "peq"; node.typeId = "eq.parametric"; node.channels = 2;
    const ProcessSpec spec{48000, 128, 2};
    auto plain = makeBuiltinRegistry().create(node, spec);
    auto tap = std::make_shared<SignalTap>();
    auto tapped = makeParametricEqModule(node, spec, tap);
    CHECK(tapped.descriptor.parameters.size() == plain.descriptor.parameters.size());
    for (auto *m : {&plain, &tapped}) {
        CHECK(m->processor->setParameter("b3_gain", 9));
        CHECK(m->processor->setParameter("b1_type", 3));
    }
    std::vector<float> a(1024), b(1024), c(1024), d(1024);
    for (std::size_t n = 0; n < a.size(); ++n) a[n] = c[n] = static_cast<float>(std::sin(.05 * static_cast<double>(n))), b[n] = d[n] = .5f * a[n];
    for (auto [m, l, r] : {std::tuple{&plain, a.data(), b.data()}, std::tuple{&tapped, c.data(), d.data()}})
        for (std::size_t at = 0; at < 1024; at += 128) {
            float *ch[] = {l + at, r + at};
            const ConstAudioPort ip{std::span<const float *const>(const_cast<const float **>(ch), 2)};
            const AudioPort op{std::span<float *const>(ch, 2)};
            m->processor->process({&ip, 1}, {&op, 1}, 128);
        }
    CHECK(a == c && b == d);
    std::vector<float> left, right;
    CHECK(tap->read(left, right, 1024) == 1024);
    CHECK(left == c && right == d);
}
