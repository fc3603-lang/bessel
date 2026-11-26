#include "bessel/modules/cab.hpp"
#include "support/test_harness.hpp"
#include "support/allocation_probe.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
using namespace bessel;
using namespace bessel::test;
namespace {
NodeSpec cabNode(unsigned channels = 1) { NodeSpec n; n.instanceId = "cab"; n.typeId = "cab.ir"; n.channels = channels; return n; }
using Signal = std::vector<std::vector<float>>;
Signal render(Processor &p, const Signal &in, const std::vector<unsigned> &blocks) {
    Signal out(in.size(), std::vector<float>(in[0].size()));
    std::size_t offset = 0, call = 0;
    do {
        auto frames = std::min<std::size_t>(blocks[call++ % blocks.size()], in[0].size() - offset);
        std::array<const float *, 2> ip{}; std::array<float *, 2> op{};
        for (std::size_t c = 0; c < in.size(); ++c) { ip[c] = in[c].data() + offset; op[c] = out[c].data() + offset; }
        ConstAudioPort i{std::span(ip.data(), in.size())}; AudioPort o{std::span(op.data(), in.size())};
        p.process({&i, 1}, {&o, 1}, static_cast<unsigned>(frames)); offset += frames;
    } while (offset < in[0].size());
    return out;
}
void reference(const Signal &actual, const Signal &input, const CabImpulse &ir) {
    for (std::size_t c = 0; c < input.size(); ++c) {
        const auto &h = ir.channels[ir.channels.size() == 1 ? 0 : c];
        for (std::size_t f = 0; f < input[c].size(); ++f) {
            double expected = 0;
            for (std::size_t k = 0; k < std::min(f + 1, h.size()); ++k) expected += double(h[k]) * input[c][f-k];
            CHECK_NEAR(actual[c][f], expected, 1e-6);
        }
    }
}
void rejected(const NodeSpec &n, const ProcessSpec &s, const CabImpulse &h) {
    bool threw = false;
    try { auto ignored = makeCabModule(n,s,h); } catch (const std::invalid_argument &) { threw = true; }
    CHECK(threw);
}
}
BESSEL_TEST(cab_direct_reference_variable_blocks_and_boundaries, "cab") {
    for (unsigned length : {1u, 63u, 64u, 65u, 127u, 128u, 129u, 257u, 4097u}) {
        CabImpulse h; h.channels.resize(2);
        for (unsigned c = 0; c < 2; ++c) {
            h.channels[c].resize(length);
            for (unsigned k=0;k<length;++k) h.channels[c][k] = float(int((k*37+c*17)%101)-50)/5000;
            h.channels[c].front() = .25f; h.channels[c].back() = -.125f;
        }
        Signal x(2, std::vector<float>(length+4600));
        for (unsigned c=0;c<2;++c) for(unsigned f=0;f<4400;++f) x[c][f]=float(int((f*29+c*31)%97)-48)/100;
        auto m=makeCabModule(cabNode(2),{},h);
        auto a=render(*m.processor,x,{0,1,31,127,257,4097}); reference(a,x,h);
        auto b=makeCabModule(cabNode(2),{},h);
        auto fixed=render(*b.processor,x,{64}); CHECK(a==fixed);
    }
}
BESSEL_TEST(cab_maximum_ir_impulse_last_sample_and_zero_ir, "cab") {
    CabImpulse h; h.channels={std::vector<float>(65536)};
    for (unsigned i : {0u,63u,64u,127u,128u,65535u}) h.channels[0][i]=.5f;
    auto m=makeCabModule(cabNode(),{},h);
    CHECK(m.descriptor.latencyFrames==0); CHECK(m.descriptor.tailFrames==65535);
    CHECK(m.descriptor.algorithmVersion==1); CHECK(m.descriptor.parameterSchemaVersion==1);
    CHECK(m.descriptor.inputs[0].channels==1); CHECK(m.descriptor.outputs[0].channels==1);
    CHECK(m.descriptor.parameters.empty()); CHECK(!m.processor->setParameter("gain", 1));
    Signal x(1,std::vector<float>(65664)); x[0][0]=1;
    auto a=render(*m.processor,x,{0,1,31,127,257,4097});
    for (unsigned f=0;f<a[0].size();++f) CHECK_NEAR(a[0][f],f<65536?h.channels[0][f]:0,1e-6);
    auto zero=makeCabModule(cabNode(),{},CabImpulse{48000,{{0,0,0}}});
    reference(render(*zero.processor,{{1,2,3,0,0}},{1}),{{1,2,3,0,0}},CabImpulse{48000,{{0,0,0}}});
}
BESSEL_TEST(cab_reset_mono_copy_stereo_and_instances_are_independent, "cab") {
    CabImpulse h{48000,{std::vector<float>(257,.01f)}};
    auto a=makeCabModule(cabNode(2),{},h), b=makeCabModule(cabNode(2),{},h);
    Signal x(2,std::vector<float>(600)); x[0][63]=1; x[0][64]=.5f;
    reference(render(*a.processor,x,{31}),x,h);
    Signal silence(2,std::vector<float>(600));
    reference(render(*b.processor,silence,{127}),silence,h);
    a.processor->reset(); reference(render(*a.processor,silence,{257}),silence,h);
    // Preparing a module consumes coefficients; later caller edits cannot change it.
    h.channels[0].assign(257,0);
    a.processor->reset();
    reference(render(*a.processor,x,{1}),x,CabImpulse{48000,{std::vector<float>(257,.01f)}});
}
BESSEL_TEST(cab_rejects_invalid_assets_and_specs, "cab") {
    auto n=cabNode(); CabImpulse h{48000,{{1}}};
    rejected(n,{},{}); rejected(n,{},CabImpulse{48000,{{}}});
    rejected(n,{},CabImpulse{44100,{{1}}}); rejected(n,{},CabImpulse{48000,{{1},{1}}});
    rejected(cabNode(2),{},CabImpulse{48000,{{1},{}}});
    rejected(cabNode(2),{},CabImpulse{48000,{{1},{1},{1}}});
    rejected(n,{},CabImpulse{48000,{std::vector<float>(65537)}});
    for (auto value : {std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}) rejected(n,{},CabImpulse{48000,{{value}}});
    for (auto rate : {0.,-1.,768001.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) rejected(n,{rate,128,8},CabImpulse{rate,{{1}}});
    rejected(cabNode(0),{},h); rejected(cabNode(3),{},h); rejected(cabNode(2),{48000,128,1},h);
    rejected(n,{48000,0,8},h); rejected(n,{48000,1048577,8},h); rejected(n,{48000,128,65},h);
}
BESSEL_TEST(cab_process_and_reset_do_not_allocate_or_deallocate, "cab") {
    auto m=makeCabModule(cabNode(2),{},CabImpulse{48000,{std::vector<float>(65536,.00001f)}});
    std::array<float,4097> left{},right{}; left[0]=1;
    std::array<const float*,2> ip{left.data(),right.data()}; std::array<float*,2> op{left.data(),right.data()};
    ConstAudioPort in{ip}; AudioPort out{op};
    std::size_t allocations,deallocations;
    { AllocationProbe probe; m.processor->process({&in,1},{&out,1},0); m.processor->process({&in,1},{&out,1},4097); m.processor->reset(); m.processor->process({&in,1},{&out,1},4097); allocations=allocationCount; deallocations=deallocationCount; }
    CHECK(allocations==0); CHECK(deallocations==0);
}

namespace {
// Magnitude in dB of a response at one frequency, straight from its definition.
double responseDb(const CabImpulse &ir, double hz) {
    double re = 0, im = 0;
    for (std::size_t n = 0; n < ir.channels[0].size(); ++n) {
        const double phase = -2 * 3.14159265358979323846 * hz * static_cast<double>(n) / ir.sampleRate;
        re += ir.channels[0][n] * std::cos(phase);
        im += ir.channels[0][n] * std::sin(phase);
    }
    return 20 * std::log10(std::hypot(re, im));
}
}
BESSEL_TEST(cab_resampling_keeps_response_delay_and_length_limit, "cab") {
    // A decaying, resonant response with a known delay, recorded at 48 kHz.
    CabImpulse source;
    source.sampleRate = 48000;
    source.channels.assign(1, std::vector<float>(2048));
    for (std::size_t n = 96; n < 2048; ++n) {
        const double t = static_cast<double>(n - 96) / 48000;
        source.channels[0][n] = static_cast<float>(
            std::exp(-t * 900) * (std::sin(2 * 3.14159265358979323846 * 1800 * t) + .5 * std::cos(2 * 3.14159265358979323846 * 6200 * t)));
    }
    CHECK(resampleCabImpulse(source, 48000).channels == source.channels);
    for (const double rate : {44100., 88200., 96000., 192000.}) {
        const auto converted = resampleCabImpulse(source, rate);
        CHECK(converted.sampleRate == rate && converted.channels.size() == 1);
        // Its duration is kept, plus under 1 ms of interpolation tail.
        const auto frames = static_cast<double>(converted.channels[0].size());
        CHECK(frames >= 2048 * rate / 48000 && frames < (2048 + 48) * rate / 48000);
        // Same frequency response across the guitar band.
        for (const double hz : {80., 400., 1800., 6200., 12000., 18000.})
            CHECK_NEAR(responseDb(converted, hz), responseDb(source, hz), .05);
        // The 2 ms onset stays at 2 ms: nothing precedes it beyond the
        // interpolation kernel (under 40 source samples, 0.8 ms).
        const auto onset = static_cast<std::size_t>(.002 * rate);
        double early = 0, total = 0;
        for (std::size_t n = 0; n < converted.channels[0].size(); ++n) {
            const double energy = double(converted.channels[0][n]) * converted.channels[0][n];
            total += energy;
            if (static_cast<double>(n) + 40 * rate / 48000 < static_cast<double>(onset)) early += energy;
        }
        CHECK(early == 0);
    }
    // Processing at the new rate works through the ordinary module.
    ProcessSpec spec{44100, 128, 2};
    auto module = makeCabModule(cabNode(), spec, resampleCabImpulse(source, 44100));
    CHECK(module.processor);
    bool mismatch = false;
    try { (void)makeCabModule(cabNode(), spec, source); } catch (const std::invalid_argument &) { mismatch = true; }
    CHECK(mismatch);
    // 40000 samples at 48 kHz would need 160000 at 192 kHz.
    CabImpulse lengthy{48000, {std::vector<float>(40000, .001f)}};
    bool rejected = false;
    try { (void)resampleCabImpulse(lengthy, 192000); } catch (const std::invalid_argument &) { rejected = true; }
    CHECK(rejected);
    const auto shorter = resampleCabImpulse(lengthy, 44100).channels[0].size();
    CHECK(shorter >= 36750 && shorter < 36800);
}

// Unit energy: a single-sample IR passes the signal unchanged whatever its
// size; a file's own loudness does not set the level; stereo keeps its
// balance; a near-silent file stays as it is; and because it is applied at
// the file's rate, the level is the same at every host rate.
BESSEL_TEST(cab_ir_is_played_at_unit_energy, "cab") {
    for (const float tap : {.5f, 1.f, 4.f}) {
        auto m = makeCabModule(cabNode(), {}, normalizeCabImpulse(CabImpulse{48000, {{tap}}}));
        const auto out = render(*m.processor, {{1, -.5f, .25f}}, {3});
        CHECK_NEAR(out[0][0], 1, 1e-6); CHECK_NEAR(out[0][1], -.5f, 1e-6); CHECK_NEAR(out[0][2], .25f, 1e-6);
    }
    const auto quiet = normalizeCabImpulse(CabImpulse{48000, {{.3f, .4f}}});
    const auto loud = normalizeCabImpulse(CabImpulse{48000, {{.6f, .8f}}});
    CHECK(quiet.channels == loud.channels);
    CHECK_NEAR(quiet.channels[0][1], .8f, 1e-6); // 0.4 / sqrt(0.25).
    const auto stereo = normalizeCabImpulse(CabImpulse{48000, {{1}, {.5f}}}); // Energies 1 and 0.25.
    CHECK_NEAR(stereo.channels[0][0], 1, 1e-6); CHECK_NEAR(stereo.channels[1][0], .5f, 1e-6);
    const auto faint = normalizeCabImpulse(CabImpulse{48000, {{1e-40f, 0}}});
    CHECK(faint.channels[0][0] == 1e-40f && std::isfinite(faint.channels[0][0]));
    CHECK(normalizeCabImpulse(CabImpulse{48000, {{0, 0}}}).channels[0][1] == 0);
    // A smooth 96-sample response at 48 kHz: a 200 Hz tone leaves at the same
    // level in 44.1, 48, 96 and 192 kHz sessions.
    CabImpulse smooth{48000, {std::vector<float>(96)}};
    for (std::size_t n = 0; n < 96; ++n)
        smooth.channels[0][n] = static_cast<float>(1 - std::cos(2 * 3.14159265358979323846 * (n + .5) / 96));
    const auto played = normalizeCabImpulse(smooth);
    std::vector<double> levels;
    for (const double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        ProcessSpec spec; spec.sampleRate = rate;
        auto m = makeCabModule(cabNode(), spec, resampleCabImpulse(played, rate));
        const auto frames = static_cast<std::size_t>(rate / 2);
        Signal tone(1, std::vector<float>(frames));
        for (std::size_t n = 0; n < frames; ++n) tone[0][n] = static_cast<float>(std::sin(2 * 3.14159265358979323846 * 200 * n / rate));
        const auto out = render(*m.processor, tone, {512});
        double sum = 0; std::size_t count = 0;
        for (std::size_t n = frames / 2; n < frames; ++n) { sum += double(out[0][n]) * out[0][n]; ++count; }
        levels.push_back(10 * std::log10(sum / count));
    }
    for (const auto level : levels) CHECK_NEAR(level, levels[1], .05);
    // The same response recorded at 96 kHz (twice the taps, each half as
    // large) plays at the same level in a 48 kHz session.
    CabImpulse fast{96000, {std::vector<float>(192)}};
    for (std::size_t n = 0; n < 192; ++n)
        fast.channels[0][n] = static_cast<float>(.5 * (1 - std::cos(2 * 3.14159265358979323846 * (n + .5) / 192)));
    auto m = makeCabModule(cabNode(), {}, resampleCabImpulse(normalizeCabImpulse(fast), 48000));
    Signal tone(1, std::vector<float>(24000));
    for (std::size_t n = 0; n < tone[0].size(); ++n) tone[0][n] = static_cast<float>(std::sin(2 * 3.14159265358979323846 * 200 * n / 48000.0));
    const auto out = render(*m.processor, tone, {512});
    double sum = 0; std::size_t count = 0;
    for (std::size_t n = 12000; n < 24000; ++n) { sum += double(out[0][n]) * out[0][n]; ++count; }
    CHECK_NEAR(10 * std::log10(sum / count), levels[1], .05);
}

// ---------------------------------------------------------------- IR Player (16)
namespace {
NodeSpec playerNode(unsigned channels) { NodeSpec n; n.instanceId = "ir"; n.typeId = "ir.player"; n.channels = channels; return n; }
// Two different responses, louder than unit energy (the player must not normalise them).
CabImpulse stereoFile() {
    CabImpulse h; h.sampleRate = 48000;
    h.channels = {std::vector<float>(300), std::vector<float>(300)};
    for (std::size_t k = 0; k < 300; ++k) {
        h.channels[0][k] = 2.f * std::exp(-float(k) / 40) * (k % 2 ? -1.f : 1.f);
        h.channels[1][k] = 1.5f * std::exp(-float(k) / 90);
    }
    return h;
}
// Spec 16 check: a low-level unit pulse into a wet-only player gives the chosen response
// scaled by the pulse, at 0 dB.
Signal pulseThrough(unsigned channels, const CabImpulse &file, float choice) {
    auto module = makeIrPlayerModule(playerNode(channels), {48000, 128, 2}, file);
    CHECK(module.processor->setParameter("channel", choice));
    Signal in(channels, std::vector<float>(512, 0.f));
    for (auto &c : in) c[3] = .01f;
    return render(*module.processor, in, {128, 7, 64});
}
void responseIs(const std::vector<float> &out, const std::vector<float> &h) {
    for (std::size_t n = 0; n < out.size(); ++n) {
        const double expected = n >= 3 && n - 3 < h.size() ? .01 * h[n - 3] : 0;
        CHECK_NEAR(out[n], expected, 1e-6);
    }
}
}
BESSEL_TEST(ir_player_plays_the_chosen_channel_as_recorded, "cab") {
    const auto file = stereoFile();
    auto y = pulseThrough(2, file, 2); // Match: left to left, right to right.
    responseIs(y[0], file.channels[0]); responseIs(y[1], file.channels[1]);
    y = pulseThrough(2, file, 0); // Left on both sides.
    responseIs(y[0], file.channels[0]); responseIs(y[1], file.channels[0]);
    y = pulseThrough(2, file, 1); // Right on both sides.
    responseIs(y[0], file.channels[1]); responseIs(y[1], file.channels[1]);
    y = pulseThrough(1, file, 2); // One channel: Match is the left.
    responseIs(y[0], file.channels[0]);
    y = pulseThrough(1, file, 1);
    responseIs(y[0], file.channels[1]);
    CabImpulse mono; mono.channels = {file.channels[1]};
    for (const float choice : {0.f, 1.f, 2.f}) { // One-channel file: the same response everywhere.
        y = pulseThrough(2, mono, choice);
        responseIs(y[0], mono.channels[0]); responseIs(y[1], mono.channels[0]);
    }
}
BESSEL_TEST(ir_player_level_channel_change_and_allocation, "cab") {
    const auto file = stereoFile();
    {
        auto module = makeIrPlayerModule(playerNode(1), {48000, 128, 2}, file);
        CHECK(module.processor->setParameter("level", -6.0206f));
        Signal in(1, std::vector<float>(512, 0.f)); in[0][3] = .01f;
        auto y = render(*module.processor, in, {128});
        for (std::size_t n = 0; n < 300; ++n) CHECK_NEAR(y[0][n + 3], .005 * file.channels[0][n], 1e-6);
        CHECK(!module.processor->setParameter("channel", 3) && !module.processor->setParameter("channel", .5f));
        CHECK(!module.processor->setParameter("level", 13) && !module.processor->setParameter("depth", 1));
        const auto &d = module.descriptor.parameters;
        CHECK(d.size() == 2 && d[0].id == "channel" && d[1].id == "level");
    }
    // Changing channel while a tone plays crossfades: no step larger than the settled ones.
    auto module = makeIrPlayerModule(playerNode(1), {48000, 128, 2}, file);
    Signal tone(1, std::vector<float>(9600));
    for (std::size_t n = 0; n < tone[0].size(); ++n) tone[0][n] = .1f * std::sin(2 * 3.14159265f * 300 * float(n) / 48000);
    const auto before = render(*module.processor, tone, {128});
    CHECK(module.processor->setParameterSmooth("channel", 1, 0)); // As the control runtime sends a switch.
    std::size_t allocations, deallocations;
    Signal after(1, std::vector<float>(tone[0].size()));
    {
        AllocationProbe probe;
        for (std::size_t at = 0; at < tone[0].size(); at += 128) {
            const float *ip[1]{tone[0].data() + at};
            float *op[1]{after[0].data() + at};
            const ConstAudioPort i{std::span<const float *const>(ip, 1)};
            const AudioPort o{std::span<float *const>(op, 1)};
            module.processor->process({&i, 1}, {&o, 1}, 128);
        }
        CHECK(module.processor->setParameterSmooth("level", -60, 64));
        CHECK(module.processor->setParameterSmooth("level", 12, 64));
        module.processor->reset();
        allocations = allocationCount; deallocations = deallocationCount;
    }
    CHECK(allocations == 0 && deallocations == 0);
    float baseline = 0, step = 0;
    // The two responses differ in level: the larger settled step of the two is the reference.
    for (std::size_t n = 4801; n < before[0].size(); ++n)
        baseline = std::max({baseline, std::abs(before[0][n] - before[0][n - 1]), std::abs(after[0][n] - after[0][n - 1])});
    for (std::size_t n = 1; n < after[0].size(); ++n) step = std::max(step, std::abs(after[0][n] - after[0][n - 1]));
    CHECK(step < baseline * 3);
}
BESSEL_TEST(ir_player_rejects_invalid_files_and_specs, "cab") {
    const auto bad = [](const NodeSpec &n, const ProcessSpec &s, const CabImpulse &h) {
        bool threw = false;
        try { auto ignored = makeIrPlayerModule(n, s, h); } catch (const std::invalid_argument &) { threw = true; }
        CHECK(threw);
    };
    auto file = stereoFile();
    bad(playerNode(3), {48000, 128, 4}, file);
    bad(playerNode(1), {44100, 128, 2}, file);
    CabImpulse empty; bad(playerNode(1), {48000, 128, 2}, empty);
    file.channels[1][4] = std::numeric_limits<float>::infinity();
    bad(playerNode(2), {48000, 128, 2}, file);
}

// Once the player has been heard, a channel change sent as the control runtime sends a switch
// (no smoothing) still crossfades: here between a response and its inverse, where an instant
// switch would jump by twice the signal.
BESSEL_TEST(ir_player_channel_switch_fades_once_heard, "cab") {
    CabImpulse file; file.channels = {{1.f}, {-1.f}};
    auto module = makeIrPlayerModule(playerNode(1), {48000, 128, 2}, file);
    Signal tone(1, std::vector<float>(9600));
    for (std::size_t n = 0; n < tone[0].size(); ++n) tone[0][n] = .1f * std::cos(2 * 3.14159265f * 300 * float(n) / 48000);
    const auto before = render(*module.processor, tone, {128});
    CHECK(module.processor->setParameterSmooth("channel", 1, 0));
    const auto after = render(*module.processor, tone, {128});
    float baseline = 0, step = std::abs(after[0][0] - before[0].back());
    for (std::size_t n = 1; n < tone[0].size(); ++n) {
        baseline = std::max(baseline, std::abs(before[0][n] - before[0][n - 1]));
        step = std::max(step, std::abs(after[0][n] - after[0][n - 1]));
    }
    CHECK(step < baseline * 1.5f);
    CHECK_NEAR(after[0].back(), -tone[0].back(), 1e-6); // Now the inverse.
}
