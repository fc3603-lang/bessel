// Amp head topologies (Phase 3A): ten circuit cores for the 57 catalogue heads, each model with
// its own front-panel controls. Circuit and voicing designs only: none is an emulation of, or has
// been compared with, any particular amplifier.
//
// Signal flow (per channel): Expert input trim -> low cut -> volume section (one volume with an
// optional Bright switch, or two jumped volumes whose bright one passes through a treble
// capacitor) -> fixed / switched pre shelves (Deep, Fat) -> preamp stages at 4x (coupling
// high-pass, asymmetric triode curve with a per-stage bias, grid-current bias shift, Miller
// low-pass) with the tone network after the first stage or after the last, as the core says ->
// optional overdrive stage (Ratio mixes it in), diode clipping (Clip / Sat), five-band graphic
// EQ, Aggression / Ultra shelves, Tone Cut -> power stage at 4x (push-pull, single-ended,
// solid-state or none; sag from the supply, cathode-bias drift, negative feedback lowering the
// drive and giving Presence / Depth their effect) -> speaker load -> DC block -> Level ->
// built-in chorus (solid-state model).
#include "bessel/modules/amp_topologies.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/modules/head_models.hpp"
#include "../effects/effect_core.hpp"

#include <cmath>
#include <complex>
#include <stdexcept>
#include <string>

namespace bessel {
namespace {
using namespace fx;

// ---------------------------------------------------------------- controls
enum Ctl : std::uint8_t {
    cVolume, cGain, cPreGain, cNormal, cBrightVol, cOdDrive, cRatio, cBass, cLow, cMid, cMidFreq, cTreble, cHigh, cTone,
    cCut, cPresence, cDepth, cResonance, cMaster, cPostGain, cBright, cFat, cDeep, cRock, cPab, cClip, cSat, cAggr,
    cRectifier, cGeqOn, cUltraLo, cUltraHi, cChorus, cLowCut, cLevel, ctlCount
};
struct CtlDef {
    std::string_view id, unit;
    float minimum, maximum, defaultValue;
    bool discrete, logarithmic;
};
constexpr std::array<CtlDef, ctlCount> ctls{{
    {"volume", "ratio", 0, 10, 5, false, false},    {"gain", "ratio", 0, 10, 5, false, false},
    {"pre_gain", "ratio", 0, 10, 5, false, false},  {"normal", "ratio", 0, 10, 5, false, false},
    {"bright_vol", "ratio", 0, 10, 5, false, false}, {"od_drive", "ratio", 0, 10, 5, false, false},
    {"ratio", "ratio", 0, 10, 5, false, false},     {"bass", "ratio", 0, 10, 5, false, false},
    {"low", "ratio", 0, 10, 5, false, false},       {"mid", "ratio", 0, 10, 5, false, false},
    {"mid_freq", "choice", 0, 4, 2, true, false},   {"treble", "ratio", 0, 10, 5, false, false},
    {"high", "ratio", 0, 10, 5, false, false},      {"tone", "ratio", 0, 10, 6, false, false},
    {"cut", "ratio", 0, 10, 3, false, false},       {"presence", "ratio", 0, 10, 5, false, false},
    {"depth", "ratio", 0, 10, 3, false, false},     {"resonance", "ratio", 0, 10, 3, false, false},
    {"master", "ratio", 0, 10, 5, false, false},    {"post_gain", "ratio", 0, 10, 5, false, false},
    {"bright", "choice", 0, 1, 0, true, false},     {"fat", "choice", 0, 1, 0, true, false},
    {"deep", "choice", 0, 1, 0, true, false},       {"rock", "choice", 0, 1, 1, true, false},
    {"pab", "choice", 0, 1, 0, true, false},        {"clip", "choice", 0, 1, 0, true, false},
    {"sat", "choice", 0, 1, 0, true, false},        {"aggr", "choice", 0, 1, 0, true, false},
    {"rectifier", "choice", 0, 1, 0, true, false},  {"geq_on", "choice", 0, 1, 1, true, false},
    {"ultra_lo", "choice", 0, 1, 0, true, false},   {"ultra_hi", "choice", 0, 1, 0, true, false},
    {"chorus", "choice", 0, 1, 0, true, false},     {"low_cut", "Hz", 20, 400, 20, false, true},
    {"level", "dB", -60, 12, 0, false, false},
}};
constexpr std::array<std::string_view, 5> headGeqIds{"geq_80", "geq_240", "geq_750", "geq_2200", "geq_6600"};
constexpr std::array<double, 5> headGeqHz{80, 240, 750, 2200, 6600};
constexpr std::array<float, 5> headGeqDefaultDb{3, 1, -3, 1, 2}; // A gentle V to start from.
constexpr double headGeqQ = 1.1;
constexpr std::array<double, 5> midFreqHz{220, 450, 800, 1600, 3000};
// Expert page, every topology head.
enum Ex : std::uint8_t { eInput, eLowCut, eSag, eBias, eFeedback, eSpeaker, ePower, exCount };
constexpr std::array<std::string_view, exCount> exIds{"ex_input", "ex_low_cut", "ex_sag", "ex_bias",
                                                      "ex_feedback", "ex_speaker", "ex_power"};

// ---------------------------------------------------------------- models
// Variant flags (per row): single-ended power, diode-assisted clipping, an overdrive stage,
// the modern feedback mode, solid-state, preamp only, a bass head.
enum : std::uint8_t { vSingle = 1, vDiode = 2, vOverdrive = 4, vModern = 8, vSolid = 16, vPreamp = 32 };
using H = HeadCore;
struct Row {
    std::string_view typeId;
    HeadCore core;
    std::uint8_t stages, variant, count;
    std::array<Ctl, 10> panel;
};
constexpr std::array<Row, 57> rows{{
    {"head.m012", H::american, 2, 0, 6, {cVolume, cBright, cTreble, cMid, cBass, cLevel}},
    {"head.m109", H::american, 2, 0, 5, {cVolume, cBright, cTreble, cBass, cLevel}},
    {"head.m124", H::american, 2, 0, 6, {cVolume, cBright, cTreble, cMid, cBass, cLevel}},
    {"head.m226", H::american, 2, 0, 4, {cVolume, cTreble, cBass, cLevel}},
    {"head.m274", H::american, 2, 0, 6, {cVolume, cBright, cTreble, cMid, cBass, cLevel}},
    {"head.m105", H::american, 2, 0, 4, {cNormal, cBrightVol, cTone, cLevel}},
    {"head.m187", H::american, 3, 0, 7, {cVolume, cTreble, cBass, cMid, cMaster, cFat, cLevel}},
    {"head.m001", H::tweed, 2, vSingle, 2, {cVolume, cLevel}},
    {"head.m107", H::tweed, 2, 0, 3, {cVolume, cTone, cLevel}},
    {"head.m003", H::tweed, 2, 0, 6, {cBrightVol, cTreble, cMid, cBass, cPresence, cLevel}},
    {"head.m009", H::tweed, 2, 0, 7, {cNormal, cBrightVol, cTreble, cMid, cBass, cPresence, cLevel}},
    {"head.m277", H::tweed, 2, 0, 3, {cVolume, cTone, cLevel}},
    {"head.m117", H::classA, 1, 0, 6, {cVolume, cTreble, cBass, cCut, cMaster, cLevel}},
    {"head.m095", H::classA, 2, 0, 6, {cVolume, cTreble, cBass, cCut, cMaster, cLevel}},
    {"head.m100", H::classA, 2, 0, 6, {cVolume, cTreble, cBass, cCut, cMaster, cLevel}},
    {"head.m099", H::classA, 3, 0, 6, {cVolume, cTreble, cBass, cCut, cMaster, cLevel}},
    {"head.m198", H::classA, 2, 0, 6, {cVolume, cTreble, cBass, cCut, cMaster, cLevel}},
    {"head.m201", H::classA, 3, 0, 7, {cVolume, cTreble, cMid, cBass, cCut, cMaster, cLevel}},
    {"head.m176", H::british, 1, 0, 7, {cNormal, cBass, cTreble, cMid, cPresence, cMaster, cLevel}},
    {"head.m056", H::british, 2, 0, 7, {cNormal, cBrightVol, cPresence, cBass, cMid, cTreble, cLevel}},
    {"head.m014", H::british, 2, 0, 7, {cNormal, cBrightVol, cPresence, cBass, cMid, cTreble, cLevel}},
    {"head.m058", H::british, 3, 0, 8, {cGain, cBass, cMid, cTreble, cPresence, cResonance, cMaster, cLevel}},
    {"head.m093", H::british, 3, 0, 6, {cGain, cBass, cMid, cTreble, cMaster, cLevel}},
    {"head.m048", H::british, 3, 0, 7, {cGain, cBass, cMid, cTreble, cPresence, cMaster, cLevel}},
    {"head.m335", H::british, 3, vDiode, 7, {cGain, cBass, cMid, cTreble, cPresence, cMaster, cLevel}},
    {"head.m065", H::british, 3, 0, 8, {cGain, cBass, cMid, cTreble, cPresence, cMaster, cClip, cLevel}},
    {"head.m204", H::boutique, 2, 0, 10, {cVolume, cTreble, cMid, cBass, cBright, cDeep, cRock, cPab, cMaster, cLevel}},
    {"head.m205", H::boutique, 2, vOverdrive, 10,
     {cVolume, cOdDrive, cRatio, cTreble, cMid, cBass, cDeep, cPab, cMaster, cLevel}},
    {"head.m281", H::boutique, 2, 0, 6, {cGain, cTreble, cMid, cBass, cMaster, cLevel}},
    {"head.m289", H::boutique, 3, 0, 7, {cVolume, cTreble, cMid, cBass, cBright, cMaster, cLevel}},
    {"head.m067", H::boutique, 2, 0, 5, {cVolume, cTreble, cMid, cBass, cLevel}},
    {"head.m069", H::boutique, 3, vOverdrive, 6, {cGain, cTreble, cMid, cBass, cMaster, cLevel}},
    {"head.m112", H::hotRod, 3, 0, 7, {cGain, cBass, cMid, cTreble, cPresence, cMaster, cLevel}},
    {"head.m329", H::hotRod, 2, 0, 6, {cVolume, cTreble, cMid, cBass, cPresence, cLevel}},
    {"head.m130", H::hotRod, 3, 0, 7, {cGain, cBass, cMid, cTreble, cPresence, cMaster, cLevel}},
    {"head.m254", H::hotRod, 3, 0, 7, {cGain, cBass, cMid, cTreble, cPresence, cMaster, cLevel}},
    {"head.m156", H::hotRod, 4, 0, 10, {cGain, cBass, cMid, cTreble, cPresence, cDepth, cMaster, cSat, cFat, cLevel}},
    {"head.m162", H::hotRod, 4, 0, 10, {cGain, cBass, cMid, cTreble, cPresence, cDepth, cMaster, cSat, cFat, cLevel}},
    {"head.m262", H::hotRod, 4, 0, 8, {cGain, cBass, cMid, cTreble, cPresence, cDepth, cMaster, cLevel}},
    {"head.m177", H::hotRod, 4, 0, 6, {cGain, cBass, cMid, cTreble, cMaster, cLevel}},
    {"head.m239", H::dualMode, 4, 0, 8, {cGain, cBass, cMid, cTreble, cPresence, cMaster, cRectifier, cLevel}},
    {"head.m245", H::highGain, 5, 0, 9, {cGain, cBass, cMid, cTreble, cPresence, cDepth, cMaster, cAggr, cLevel}},
    {"head.m240", H::dualMode, 4, vModern, 8, {cGain, cBass, cMid, cTreble, cPresence, cMaster, cRectifier, cLevel}},
    {"head.m299", H::preStackGeq, 4, 0, 8, {cGain, cTreble, cBass, cMid, cPresence, cMaster, cGeqOn, cLevel}},
    {"head.m313", H::preStackGeq, 4, 0, 8, {cGain, cTreble, cBass, cMid, cPresence, cMaster, cGeqOn, cLevel}},
    {"head.m227", H::highGain, 5, 0, 8, {cPreGain, cLow, cMid, cHigh, cResonance, cPresence, cPostGain, cLevel}},
    {"head.m234", H::highGain, 5, 0, 8, {cPreGain, cLow, cMid, cHigh, cResonance, cPresence, cPostGain, cLevel}},
    {"head.m020", H::highGain, 5, 0, 8, {cGain, cLow, cMid, cHigh, cResonance, cPresence, cMaster, cLevel}},
    {"head.m133", H::highGain, 6, 0, 8, {cGain, cBass, cMid, cTreble, cPresence, cDepth, cMaster, cLevel}},
    {"head.m119", H::highGain, 5, 0, 8, {cGain, cBass, cMid, cTreble, cPresence, cDepth, cMaster, cLevel}},
    {"head.m128", H::highGain, 6, 0, 8, {cGain, cBass, cMid, cTreble, cPresence, cDepth, cMaster, cLevel}},
    {"head.m279", H::bassLinear, 2, 0, 9,
     {cGain, cBass, cMid, cMidFreq, cTreble, cUltraLo, cUltraHi, cMaster, cLevel}},
    {"head.m223", H::bassLinear, 1, 0, 4, {cVolume, cTreble, cBass, cLevel}},
    {"head.m092", H::bassLinear, 2, 0, 6, {cGain, cBass, cMid, cTreble, cMaster, cLevel}},
    {"head.m291", H::bassLinear, 1, 0, 5, {cVolume, cBass, cMid, cTreble, cLevel}},
    {"head.m178", H::bassLinear, 1, vSolid, 7, {cVolume, cTreble, cMid, cBass, cBright, cChorus, cLevel}},
    {"head.m288", H::bassLinear, 1, vPreamp, 6, {cGain, cLowCut, cBass, cMid, cTreble, cLevel}},
}};
const Row *findRow(std::string_view typeId) {
    for (const auto &r : rows)
        if (r.typeId == typeId) return &r;
    return nullptr;
}
bool has(const Row &r, Ctl c) {
    for (std::uint8_t i = 0; i < r.count; ++i)
        if (r.panel[i] == c) return true;
    return false;
}

// ---------------------------------------------------------------- the cores' designs
enum class Stack : std::uint8_t { network, tweedTone, shelves };
enum class Power : std::uint8_t { pushPull, singleEnded, solid, none };
struct Design {
    Stack stack;
    int parts;           // toneNetworkParts index (network stacks).
    bool stackFirst;     // After the first stage (else after the last).
    float driveBaseDb, driveDbPerStep;
    std::array<float, 6> bias; // Per stage (negative: a cold, cutoff-leaning stage).
    double couplingHz, interstageHz, millerHz;
    float blocking;      // Grid-current bias shift.
    Power power;
    float powerBias;     // Power stage asymmetry (single-ended, class A).
    float feedback;      // Default negative feedback, 0-1.
    float sag;           // Default sag, 0-1.
    float biasDrift;     // Cathode-bias compression with the output.
    float presenceRange, depthRange;
    float trimDb;        // Output calibration.
    float fixedMidKnob;  // Mid pot position (knob 0-10) for a network with no Mid control.
};
Design designOf(const Row &r) {
    Design d{Stack::network, 1, true, 4, 3.2f, {.05f, .1f, .1f, .1f, .1f, .1f}, 30, 40, 9000, .05f, Power::pushPull,
             0, .5f, .25f, 0, 1, 1, 0, 6.8f};
    switch (r.core) {
    case H::american:
        if (has(r, cTone)) d.stack = Stack::tweedTone;
        if (r.stages > 2) { d.driveBaseDb = 8; d.powerBias = .12f; d.feedback = .35f; } // EL84 combo.
        d.trimDb = .5f;
        break;
    case H::tweed:
        d.stack = has(r, cTone) ? Stack::tweedTone : Stack::network;
        d.parts = 0; d.stackFirst = false;
        d.driveBaseDb = 10; d.driveDbPerStep = 3.6f; d.bias = {.15f, .2f, .2f, .2f, .2f, .2f};
        d.couplingHz = 25; d.interstageHz = 25; d.millerHz = 6000; d.blocking = .25f;
        d.feedback = has(r, cPresence) ? .3f : 0; d.sag = .6f; d.biasDrift = .35f;
        d.trimDb = -2;
        if (r.variant & vSingle) { d.power = Power::singleEnded; d.powerBias = .35f; d.trimDb = -3.5f; }
        break;
    case H::classA:
        d.parts = 3; d.stackFirst = false; d.driveBaseDb = 8; d.driveDbPerStep = 3.6f;
        d.bias = {.12f, .18f, .18f, .2f, .2f, .2f}; d.interstageHz = 60; d.millerHz = 8000; d.blocking = .1f;
        d.powerBias = .2f; d.feedback = 0; d.sag = .4f; d.fixedMidKnob = 2; d.trimDb = -4.5f;
        break;
    case H::british:
        d.parts = 2; d.stackFirst = false; d.driveBaseDb = r.stages > 2 ? 14 : 8; d.driveDbPerStep = 4.2f;
        d.bias = {.1f, -.8f, -.6f, .1f, .1f, .1f}; d.interstageHz = 150; d.millerHz = 7000; d.blocking = .08f;
        d.feedback = .45f; d.sag = .3f;
        if (r.stages == 1) { d.driveBaseDb = 2; d.bias[0] = .05f; } // The very clean one.
        d.trimDb = -5;
        break;
    case H::boutique:
        d.driveBaseDb = 6; d.bias = {.08f, .12f, -.5f, .1f, .1f, .1f}; d.interstageHz = 50; d.millerHz = 8000;
        d.feedback = .4f; d.sag = .25f;
        if (r.stages > 2) d.driveBaseDb = 12;
        d.trimDb = -3;
        break;
    case H::hotRod:
        d.parts = 4; d.stackFirst = false; d.driveBaseDb = r.stages > 3 ? 18 : 12; d.driveDbPerStep = 4.4f;
        d.bias = {.1f, -.8f, -.7f, -.6f, .1f, .1f}; d.interstageHz = 120; d.millerHz = 6500; d.blocking = .06f;
        d.feedback = .4f; d.sag = .2f; d.trimDb = -5.5f;
        break;
    case H::dualMode:
        d.parts = 4; d.stackFirst = false; d.driveBaseDb = 18; d.driveDbPerStep = 4.6f;
        d.bias = {.1f, -.7f, -.7f, -.6f, .1f, .1f}; d.interstageHz = 90; d.millerHz = 6000;
        if (r.variant & vModern) { d.feedback = .15f; d.presenceRange = 1.8f; d.depthRange = 1.6f; }
        else { d.feedback = .5f; }
        d.sag = .3f; d.trimDb = -4;
        break;
    case H::preStackGeq:
        d.parts = 1; d.stackFirst = true; d.driveBaseDb = 20; d.driveDbPerStep = 4.4f;
        d.bias = {.1f, .1f, -.8f, -.7f, .1f, .1f}; d.interstageHz = 100; d.millerHz = 6500;
        d.feedback = .4f; d.sag = .2f; d.trimDb = -1.5f;
        break;
    case H::highGain:
        d.parts = 4; d.stackFirst = false; d.driveBaseDb = 22; d.driveDbPerStep = 4.8f;
        d.bias = {.1f, -.8f, -.8f, -.7f, -.6f, -.5f}; d.interstageHz = 180; d.millerHz = 5500; d.blocking = .04f;
        d.feedback = .45f; d.sag = .15f; d.trimDb = -4;
        break;
    case H::bassLinear:
        d.stack = Stack::shelves; d.driveBaseDb = 2; d.driveDbPerStep = 2.8f; d.bias = {.05f, .08f, .1f, .1f, .1f, .1f};
        d.couplingHz = 35; d.interstageHz = 25; d.millerHz = 12000; d.blocking = .02f; d.feedback = .5f; d.sag = .25f;
        d.trimDb = 4;
        if (r.variant & vSolid) { d.power = Power::solid; d.feedback = 0; d.sag = 0; d.driveDbPerStep = 2.2f; d.bias[0] = 0; d.blocking = 0; d.trimDb = -3.5f; }
        if (r.variant & vPreamp) { d.power = Power::none; d.sag = 0; d.couplingHz = 20; d.interstageHz = 20; d.trimDb = 7; }
        break;
    }
    return d;
}
// The model's own voicing (head_models.cpp) spreads the models of one core: its gain offset and
// bias, its coupling and top low-pass (relative to the core's), and its fixed shelves and mid peak.
Design voiced(const Row &r, const HeadModel &m) {
    auto d = designOf(r);
    d.driveBaseDb += m.gainOffsetDb;
    for (auto &b : d.bias) b += m.bias;
    if (!(r.variant & (vPreamp | vSolid))) {
        d.interstageHz *= m.interstageHz / 140.0;
        d.millerHz = std::min(16000.0, d.millerHz * m.topHz / 6500.0);
    }
    return d;
}

// ---------------------------------------------------------------- the tone network
// Polynomials in s of degree <= 5 (nodal determinants; the network's own order is 3).
struct Poly {
    std::array<double, 6> c{};
};
Poly operator*(const Poly &a, const Poly &b) noexcept {
    Poly r;
    for (std::size_t i = 0; i < 6; ++i)
        for (std::size_t j = 0; i + j < 6; ++j) r.c[i + j] += a.c[i] * b.c[j];
    return r;
}
using Matrix = std::array<std::array<Poly, 5>, 5>;
// Determinant by expansion along the rows (5! terms; no allocation, no division).
Poly determinant(const Matrix &a, std::size_t row = 0, unsigned used = 0) noexcept {
    if (row == 5) { Poly one; one.c[0] = 1; return one; }
    Poly sum;
    int sign = 1;
    for (std::size_t col = 0; col < 5; ++col) {
        if (used & (1u << col)) continue;
        const auto term = a[row][col] * determinant(a, row + 1, used | (1u << col));
        for (std::size_t k = 0; k < 6; ++k) sum.c[k] += sign * term.c[k];
        sign = -sign;
    }
    return sum;
}
// The analog transfer function: numerator and denominator coefficients b[k], a[k] of s^k.
struct Analog {
    std::array<double, 4> b{}, a{};
};
Analog analogNetwork(const ToneNetworkParts &p, double t, double m, double l) noexcept {
    // Nodes: 0 P (treble pot top), 1 W (wiper: the output), 2 T (treble pot bottom), 3 S (slope
    // node), 4 M (mid pot top). The input drives C1 into P and the slope resistor into S.
    // A pot section never goes below its end resistance (toneNetworkEnd of the pot).
    const auto section = [](double pot, double share) { return pot * std::max(share, toneNetworkEnd); };
    const double gA = 1 / section(p.treblePot, 1 - t), gB = 1 / section(p.treblePot, t);
    const double gSlope = 1 / p.slope, gBass = 1 / section(p.bassPot, l), gMid = 1 / section(p.midPot, m);
    const double gLoad = 1 / toneNetworkLoad;
    Matrix y{};
    const auto stamp = [&](int i, int j, double g, double cap) { // Between nodes i and j (-1: ground / input).
        if (i >= 0) { y[i][i].c[0] += g; y[i][i].c[1] += cap; }
        if (j >= 0) { y[j][j].c[0] += g; y[j][j].c[1] += cap; }
        if (i >= 0 && j >= 0) { y[i][j].c[0] -= g; y[i][j].c[1] -= cap; y[j][i].c[0] -= g; y[j][i].c[1] -= cap; }
    };
    stamp(0, -1, 0, p.trebleCap); // C1 to the input (a source: its current is on the right side).
    stamp(0, 1, gA, 0);
    stamp(1, 2, gB, 0);
    stamp(1, -1, gLoad, 0);
    stamp(3, -1, gSlope, 0); // Slope resistor to the input.
    stamp(3, 2, 0, p.bassCap);
    stamp(3, 4, 0, p.midCap);
    stamp(2, 4, gBass, 0);
    stamp(4, -1, gMid, 0);
    // Right side for a unit input: C1 into P, the slope resistor into S.
    std::array<Poly, 5> rhs{};
    rhs[0].c[1] = p.trebleCap;
    rhs[3].c[0] = gSlope;
    auto num = y;
    for (std::size_t r = 0; r < 5; ++r) num[r][1] = rhs[r];
    const auto n = determinant(num), d = determinant(y);
    Analog out;
    for (std::size_t k = 0; k < 4; ++k) { out.b[k] = n.c[k]; out.a[k] = d.c[k]; }
    return out;
}
std::complex<double> evaluate(const Analog &h, double hz) noexcept {
    const std::complex<double> s(0, 2 * std::numbers::pi * hz);
    std::complex<double> n = 0, d = 0, p = 1;
    for (std::size_t k = 0; k < 4; ++k) { n += h.b[k] * p; d += h.a[k] * p; p *= s; }
    return n / d;
}
// Third-order IIR from the analog network by the bilinear transform.
struct Network {
    std::array<double, 4> b{}, a{};
    std::array<std::array<double, 3>, maxChannels> z{};
    void design(const ToneNetworkParts &p, double t, double m, double l, double rate, double makeup) noexcept {
        const auto h = analogNetwork(p, t, m, l);
        const double k = 2 * rate, k2 = k * k, k3 = k2 * k;
        const auto map = [&](const std::array<double, 4> &x) {
            return std::array<double, 4>{x[0] + x[1] * k + x[2] * k2 + x[3] * k3,
                                         3 * x[0] + x[1] * k - x[2] * k2 - 3 * x[3] * k3,
                                         3 * x[0] - x[1] * k - x[2] * k2 + 3 * x[3] * k3,
                                         x[0] - x[1] * k + x[2] * k2 - x[3] * k3};
        };
        const auto nb = map(h.b), na = map(h.a);
        for (std::size_t i = 0; i < 4; ++i) { b[i] = nb[i] / na[0] * makeup; a[i] = na[i] / na[0]; }
    }
    float tick(float x, std::size_t c) noexcept {
        auto &s = z[c];
        const double y = b[0] * x + s[0];
        s[0] = b[1] * x - a[1] * y + s[1];
        s[1] = b[2] * x - a[2] * y + s[2];
        s[2] = b[3] * x - a[3] * y;
        for (auto &v : s) if (std::abs(v) < 1e-30) v = 0;
        return static_cast<float>(y);
    }
    void clear() noexcept { z = {}; }
};

// ---------------------------------------------------------------- oversampled sections
struct Oversampler {
    std::array<Biquad, 4> up, down;
    void design(double rate) noexcept {
        constexpr std::array<double, 4> q{0.50979558, 0.60134489, 0.89997622, 2.56291545};
        const double fast = rate * headOversampling, cutoff = std::min(20000.0, rate * 0.45);
        for (std::size_t k = 0; k < q.size(); ++k) { up[k].lowpass(fast, cutoff, q[k]); down[k] = up[k]; }
    }
    void clear() noexcept { for (auto &b : up) b.clear(); for (auto &b : down) b.clear(); }
};
float onePoleAt(double hz, double rate) noexcept { return static_cast<float>(1 - std::exp(-2 * std::numbers::pi * hz / rate)); }
// The triode curve: grid current limits the positive swing harder than cutoff the negative one.
float triode(float u) noexcept { return u > 0 ? std::tanh(u) : std::tanh(.7f * u) / .7f; }

class TopologyHead final : public Effect {
  public:
    TopologyHead(const NodeSpec &node, const ProcessSpec &spec, const Row &row, const HeadModel &model)
        : Effect(node, spec), rate_(spec.sampleRate), row_(row), model_(model), design_(voiced(row, model)),
          stackAfter_(design_.stackFirst ? 1u : static_cast<unsigned>(row.stages)),
          dual_(has(row, cNormal) || has(row, cBrightVol)) {
        const double fast = rate_ * headOversampling;
        pre1_.design(rate_); pre2_.design(rate_); od_.design(rate_); power_.design(rate_);
        coupling_ = onePoleAt(design_.couplingHz, fast);
        interstage_ = onePoleAt(design_.interstageHz, fast);
        miller_ = onePoleAt(design_.millerHz, fast);
        // Defaults: the panel's, the model's own drive / master / sag / speaker.
        for (std::size_t i = 0; i < ctlCount; ++i) value_[i] = ctls[i].defaultValue;
        for (const Ctl c : {cVolume, cGain, cPreGain, cNormal, cBrightVol}) value_[c] = model.gain;
        for (const Ctl c : {cMaster, cPostGain}) value_[c] = model.master;
        if (row.typeId == "head.m240") value_[cRectifier] = 1; // The modern mode on its diodes.
        if (has(row, cBrightVol) && !has(row, cNormal)) value_[cNormal] = 0;
        if (has(row, cNormal) && !has(row, cBrightVol)) value_[cBrightVol] = 0;
        ex_ = {0, 20, design_.sag * 100, 0, design_.feedback * 100, static_cast<float>(model.speaker), 1};
        if (design_.power == Power::none) ex_[ePower] = 0;
        for (std::size_t b = 0; b < headGeqIds.size(); ++b) geqValue_[b] = headGeqDefaultDb[b];
        // The network's insertion loss at its middle settings and 1 kHz, made up once.
        if (design_.stack == Stack::network) {
            const auto &p = toneNetworkParts[static_cast<std::size_t>(design_.parts)];
            makeup_ = 1 / std::abs(evaluate(analogNetwork(p, .5, taperPosition(5), taperPosition(5)), 1000));
        }
        const auto below = [&](double hz) { return std::min(hz, rate_ * 0.45); };
        brightCap_.shelf(rate_, below(2500), 6, true);
        voiceLow_.shelf(rate_, below(headVoiceLowHz), model_.lowDb, false);
        voiceBright_.shelf(rate_, below(headVoiceBrightHz), model_.brightDb, true);
        voiceMid_.peaking(rate_, below(model_.midHz), headVoiceMidQ, model_.midDb);
        for (std::size_t i = 0; i < chorusLine_.size(); ++i)
            chorusLine_[i].assign(static_cast<std::size_t>(rate_ * .03) + 4, 0.f);
        retargetAll(0);
        snapAll();
        designAll();
    }

  private:
    // ---- values to targets
    float drive() const noexcept {
        if (dual_) {
            const float n = has(row_, cNormal) ? value_[cNormal] : 0, b = has(row_, cBrightVol) ? value_[cBrightVol] : 0;
            return std::max(n, b) + .15f * std::min(n, b); // Jumped channels add a little.
        }
        for (const Ctl c : {cVolume, cGain, cPreGain})
            if (has(row_, c)) return value_[c];
        return value_[cGain];
    }
    float stageGain() const noexcept {
        const float extra = (has(row_, cAggr) && value_[cAggr] != 0) ? 5.f : 0.f;
        return dbToGain((design_.driveBaseDb + extra + drive() * design_.driveDbPerStep) / static_cast<float>(row_.stages));
    }
    float masterKnob() const noexcept {
        if (has(row_, cMaster)) return value_[cMaster];
        if (has(row_, cPostGain)) return value_[cPostGain];
        return value_[cMaster]; // The model's own fixed setting.
    }
    float feedback() const noexcept { return ex_[eFeedback] / 100; }
    float powerDrive() const noexcept {
        return dbToGain(headPowerBaseDb + masterKnob() * headPowerDbPerStep) / (1 + headFeedbackDepth * feedback());
    }
    float knob(Ctl a, Ctl b) const noexcept { return has(row_, b) ? value_[b] : value_[a]; }
    float sagAmount() const noexcept {
        float s = ex_[eSag] / 100;
        if (has(row_, cRectifier)) s *= value_[cRectifier] != 0 ? .35f : 1.5f; // Diodes hold, a tube rectifier droops.
        return std::min(s, 1.f);
    }
    void retargetAll(std::uint32_t frames) noexcept {
        const auto tone = fadeFor(frames, headToneGlideMs), fade = fadeFor(frames, headPowerFadeMs);
        trim_.set(dbToGain(ex_[eInput]), frames);
        gain_.set(stageGain(), fadeFor(frames, headPowerFadeMs)); // Aggression is a switch: never a jump.
        master_.set(powerDrive(), frames);
        bias_.set(ex_[eBias] / 100 * headBiasRange, frames);
        sag_.set(sagAmount(), frames);
        power_on_.set(ex_[ePower], fade);
        level_.set(dbToGain(value_[cLevel] + headLevelTrimDb + design_.trimDb), frames);
        lowCut_.set(has(row_, cLowCut) ? value_[cLowCut] : ex_[eLowCut], tone); // A panel Low Cut replaces the Expert one.
        // Tone controls.
        bassK_.set(knob(cBass, cLow), tone); midK_.set(value_[cMid], tone); trebleK_.set(knob(cTreble, cHigh), tone);
        toneK_.set(value_[cTone], tone);
        // Bright switch (fades as the volume comes up) or the jumped bright channel's share.
        const float brightDb = has(row_, cBright) && value_[cBright] != 0 ? 6 * (1 - .07f * drive()) : 0.f;
        brightDb_.set(brightDb, tone);
        if (dual_) {
            const float n = has(row_, cNormal) ? value_[cNormal] : 0, b = has(row_, cBrightVol) ? value_[cBrightVol] : 0;
            mixBright_.set(n + b > 0 ? b / (n + b) : 1, tone);
        }
        deepDb_.set((has(row_, cDeep) && value_[cDeep] != 0 ? 6.f : 0.f), tone);
        fatDb_.set((has(row_, cFat) && value_[cFat] != 0 ? 4.f : 0.f), tone);
        rockDb_.set(has(row_, cRock) ? (value_[cRock] != 0 ? 3.f : -1.f) : 0.f, tone);
        pab_.set(has(row_, cPab) ? value_[cPab] : 0, fade);
        od_on_.set(row_.variant & vOverdrive ? 1.f : 0.f, 0);
        odGain_.set(dbToGain(6 + value_[cOdDrive] * 2.4f), frames);
        ratio_.set(has(row_, cRatio) ? value_[cRatio] / 10 : .6f, frames);
        const bool diode = (row_.variant & vDiode) || (has(row_, cClip) && value_[cClip] != 0) ||
                           (has(row_, cSat) && value_[cSat] != 0);
        diode_.set(diode ? 1.f : 0.f, fade);
        aggrDb_.set(has(row_, cAggr) && value_[cAggr] != 0 ? 3.f : 0.f, tone);
        const bool geq = row_.core == H::preStackGeq && value_[cGeqOn] != 0;
        for (std::size_t b = 0; b < headGeqIds.size(); ++b) geq_[b].set(geq ? geqValue_[b] : 0.f, tone);
        ultraLo_.set(has(row_, cUltraLo) && value_[cUltraLo] != 0 ? 1.f : 0.f, tone);
        ultraHi_.set(has(row_, cUltraHi) && value_[cUltraHi] != 0 ? 6.f : 0.f, tone);
        // Tone Cut: clockwise darker (a low-pass from open to about 1.2 kHz).
        cutHz_.set(has(row_, cCut) ? static_cast<float>(16000 * std::pow(1200.0 / 16000, value_[cCut] / 10)) : 20000.f, tone);
        const float fb = feedback();
        presenceDb_.set((knob(cPresence, cPresence) - 5) * 1.2f * 2 * fb * design_.presenceRange *
                            (has(row_, cPresence) ? 1.f : 0.f), tone);
        const float d = has(row_, cResonance) ? value_[cResonance] : has(row_, cDepth) ? value_[cDepth] : 0.f;
        depthDb_.set(d * 2 * fb * design_.depthRange, tone);
        const int speaker = static_cast<int>(ex_[eSpeaker]);
        // Less feedback, a higher source impedance: the speaker's resonances come through more.
        speakerPeak_.set(headSpeakerPeakDb[speaker] * (1.5f - fb), tone);
        speakerShelf_.set(headSpeakerShelfDb[speaker] * (1.5f - fb), tone);
        chorus_.set(has(row_, cChorus) ? value_[cChorus] : 0, fade);
        midHz_.set(static_cast<float>(midFreqHz[static_cast<std::size_t>(value_[cMidFreq])]), tone);
    }
    std::array<Ramp *, 34> ramps() noexcept {
        return {&trim_, &gain_, &master_, &bias_, &sag_, &power_on_, &level_, &lowCut_, &bassK_, &midK_, &trebleK_,
                &toneK_, &brightDb_, &mixBright_, &deepDb_, &fatDb_, &rockDb_, &pab_, &od_on_, &odGain_, &ratio_,
                &diode_, &aggrDb_, &geq_[0], &geq_[1], &geq_[2], &geq_[3], &geq_[4], &ultraLo_, &ultraHi_, &cutHz_,
                &presenceDb_, &depthDb_, &chorus_};
    }
    void snapAll() noexcept {
        for (auto *r : ramps()) r->snap(r->target);
        speakerPeak_.snap(speakerPeak_.target); speakerShelf_.snap(speakerShelf_.target); midHz_.snap(midHz_.target);
    }
    // The filters that follow knobs: redesigned while any of them glides (every 4 frames while the
    // three-knob network's pots move, else every 16).
    std::array<Ramp *, 22> filterRamps() noexcept {
        return {&midHz_, &lowCut_, &bassK_, &midK_, &trebleK_, &toneK_, &brightDb_, &deepDb_, &fatDb_, &rockDb_, &aggrDb_,
                &geq_[0], &geq_[1], &geq_[2], &geq_[3], &geq_[4], &ultraLo_, &ultraHi_, &cutHz_, &presenceDb_,
                &depthDb_, &speakerPeak_};
    }
    bool gliding() noexcept {
        for (auto *r : filterRamps()) if (r->moving()) return true;
        return speakerShelf_.moving();
    }
    void designAll() noexcept {
        const auto below = [&](double hz) { return std::min(hz, rate_ * 0.45); };
        // Once in, the low cut stays in (at 20 Hz too): taking it out would jump its phase.
        lowCutOn_ = lowCutOn_ || lowCut_.current > 20.5f || lowCut_.moving();
        lowCutFilter_.highpass(rate_, below(lowCut_.current), .707);
        brightFilter_.shelf(rate_, below(2500), brightDb_.current, true);
        deepFilter_.shelf(rate_, below(110), deepDb_.current, false);
        fatFilter_.peaking(rate_, below(280), .8, fatDb_.current);
        rockFilter_.peaking(rate_, below(800), .7, rockDb_.current);
        switch (design_.stack) {
        case Stack::network: {
            const double t = treblePosition(trebleK_.current), l = taperPosition(bassK_.current);
            const double m = taperPosition(has(row_, cMid) ? midK_.current : design_.fixedMidKnob);
            if (networkAt_ != std::array<double, 3>{t, m, l}) {
                network_.design(toneNetworkParts[static_cast<std::size_t>(design_.parts)], t, m, l, rate_, makeup_);
                networkAt_ = {t, m, l};
            }
            break;
        }
        case Stack::tweedTone: { // Clockwise brighter: a low-pass opening up, a touch of lift at the top.
            const double hz = 700 * std::pow(16000.0 / 700, toneK_.current / 10);
            toneLow_.lowpass(rate_, below(hz), .6);
            toneLift_.shelf(rate_, below(3000), std::max(0.f, toneK_.current - 7) * 1.2f, true);
            break;
        }
        case Stack::shelves: {
            shelfLow_.shelf(rate_, below(100), (bassK_.current - 5) * 2.4f, false);
            shelfMid_.peaking(rate_, below(has(row_, cMidFreq) ? midHz_.current : 500), .9, has(row_, cMid) ? (midK_.current - 5) * 2 : 0.f);
            shelfHigh_.shelf(rate_, below(3000), (trebleK_.current - 5) * 2.4f, true);
            break;
        }
        }
        for (std::size_t b = 0; b < headGeqIds.size(); ++b) geqFilter_[b].peaking(rate_, below(headGeqHz[b]), headGeqQ, geq_[b].current);
        aggrFilter_.peaking(rate_, below(1200), .9, aggrDb_.current);
        ultraLoBoost_.shelf(rate_, below(45), 6 * ultraLo_.current, false);
        ultraLoCut_.peaking(rate_, below(500), .8, -4 * ultraLo_.current);
        ultraHiFilter_.shelf(rate_, below(8000), ultraHi_.current, true);
        cutFilter_.lowpass(rate_, below(cutHz_.current), .6);
        presenceFilter_.shelf(rate_, below(headPresenceHz), presenceDb_.current, true);
        depthFilter_.shelf(rate_, below(headDepthHz), depthDb_.current, false);
        speakerPeakFilter_.peaking(rate_, below(headSpeakerPeakHz), headSpeakerPeakQ, speakerPeak_.current);
        speakerShelfFilter_.shelf(rate_, below(headSpeakerShelfHz), speakerShelf_.current, true);
    }
    std::uint32_t fadeFor(std::uint32_t frames, double ms) const noexcept {
        return heard_ ? std::max(frames, static_cast<std::uint32_t>(ms * 0.001 * rate_)) : frames;
    }
    struct Stage { float low{}, top{}, block{}; };
    // Stages first..last-1 at 4x through one oversampler.
    float stages(float x, std::size_t c, unsigned first, unsigned last, float gain, Oversampler &os) noexcept {
        if (first >= last) return x;
        float out = 0;
        for (std::uint32_t phase = 0; phase < headOversampling; ++phase) {
            float v = phase == 0 ? x * static_cast<float>(headOversampling) : 0.f;
            for (auto &s : os.up) v = s.tick(v, c);
            for (unsigned n = first; n < last; ++n) {
                auto &st = stage_[c][n];
                st.low += (n == 0 ? coupling_ : interstage_) * (v - st.low);
                v -= st.low;
                const float b = design_.bias[n] - design_.blocking * st.block;
                const float u = gain * v + b;
                v = triode(u) - triode(b);
                // Grid current charges the coupling: the bias shifts on loud peaks, then recovers.
                const float over = std::max(0.f, u - 1);
                st.block += (over > st.block ? blockAttack_ : blockRelease_) * (over - st.block);
                st.top += miller_ * (v - st.top);
                v = st.top;
                if (std::abs(st.low) < 1e-30f) st.low = 0;
                if (std::abs(st.top) < 1e-30f) st.top = 0;
                if (st.block < 1e-30f) st.block = 0;
            }
            for (auto &s : os.down) v = s.tick(v, c);
            out = v;
        }
        return out;
    }
    float stack(float x, std::size_t c, float pab) noexcept {
        float y = x;
        switch (design_.stack) {
        case Stack::network: y = network_.tick(x, c); break;
        case Stack::tweedTone: y = toneLift_.tick(toneLow_.tick(x, c), c); break;
        case Stack::shelves: y = shelfHigh_.tick(shelfMid_.tick(shelfLow_.tick(x, c), c), c); break;
        }
        // PAB: the network bypassed, its loss not taken (fuller mids, more drive after it).
        return pab == 0 ? y : y + (x * 1.4f - y) * pab;
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        const float sagAttack = onePoleAt(1000.0 / (2 * std::numbers::pi * headSagAttackMs), rate_);
        const float sagRelease = onePoleAt(1000.0 / (2 * std::numbers::pi * (has(row_, cRectifier) && value_[cRectifier] == 0 ? 320 : headSagReleaseMs)), rate_);
        for (std::uint32_t f = 0; f < frames; ++f) {
            // Every 4 frames while the tone network glides (its response moves fast near the
            // pots' ends), else every 16.
            const std::uint32_t every = bassK_.moving() || midK_.moving() || trebleK_.moving() ? 4 : 16;
            if (glideClock_++ % every == 0 && gliding()) {
                for (auto *r : filterRamps()) r->advance(every);
                speakerShelf_.advance(every);
                designAll();
            }
            const float trim = trim_.next(), gain = gain_.next(), drive = master_.next(), offset = bias_.next();
            const float sag = sag_.next(), powerOn = power_on_.next(), level = level_.next();
            const float mix = mixBright_.next(), pab = pab_.next(), odOn = od_on_.next(), odGain = odGain_.next();
            const float ratio = ratio_.next(), diode = diode_.next(), chorus = chorus_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                heard_ = heard_ || in[c][f] != 0;
                float x = in[c][f] * trim;
                if (lowCutOn_) x = lowCutFilter_.tick(x, c);
                if (model_.lowDb != 0) x = voiceLow_.tick(x, c);
                if (model_.brightDb != 0) x = voiceBright_.tick(x, c);
                if (dual_) x = x + (brightCap_.tick(x, c) - x) * mix;
                else if (brightDb_.current != 0 || brightDb_.moving()) x = brightFilter_.tick(x, c);
                if (deepDb_.current != 0 || deepDb_.moving()) x = deepFilter_.tick(x, c);
                if (fatDb_.current != 0 || fatDb_.moving()) x = fatFilter_.tick(x, c);
                if (rockDb_.current != 0 || rockDb_.moving()) x = rockFilter_.tick(x, c);
                float pre = stages(x, c, 0, stackAfter_, gain, pre1_);
                if (stackAfter_ < row_.stages) {
                    pre = stack(pre, c, pab);
                    pre = stages(pre, c, stackAfter_, row_.stages, gain, pre2_);
                } else {
                    pre = stack(pre, c, pab);
                }
                if (model_.midDb != 0) pre = voiceMid_.tick(pre, c);
                if (odOn != 0) { // The overdrive stage, mixed in by Ratio.
                    float od = 0;
                    for (std::uint32_t phase = 0; phase < headOversampling; ++phase) {
                        float v = phase == 0 ? pre * static_cast<float>(headOversampling) : 0.f;
                        for (auto &s : od_.up) v = s.tick(v, c);
                        v = triode(odGain * v - .6f) - triode(-.6f);
                        for (auto &s : od_.down) v = s.tick(v, c);
                        od = v;
                    }
                    pre = pre + (od - pre) * ratio * odOn;
                }
                if (diode != 0) { // Diode pair after the preamp: harder, more even clipping.
                    const float d = 2.5f * pre;
                    pre = pre + (d / (1 + std::abs(d)) * .8f - pre) * diode;
                }
                for (std::size_t b = 0; b < headGeqIds.size(); ++b)
                    if (geq_[b].current != 0 || geq_[b].moving()) pre = geqFilter_[b].tick(pre, c);
                if (aggrDb_.current != 0 || aggrDb_.moving()) pre = aggrFilter_.tick(pre, c);
                if (ultraLo_.current != 0 || ultraLo_.moving()) pre = ultraLoCut_.tick(ultraLoBoost_.tick(pre, c), c);
                if (ultraHi_.current != 0 || ultraHi_.moving()) pre = ultraHiFilter_.tick(pre, c);
                if (cutHz_.current < 19999 || cutHz_.moving()) pre = cutFilter_.tick(pre, c);
                // Power stage at 4x.
                const float supply = 1 - sag * headSagDepth * std::min(1.f, envelope_[c]);
                const float drift = design_.biasDrift * std::min(1.f, envelope_[c]);
                const float bias = offset + design_.powerBias + drift;
                const float push = std::tanh(bias);
                float amp = 0;
                for (std::uint32_t phase = 0; phase < headOversampling; ++phase) {
                    float v = phase == 0 ? pre * static_cast<float>(headOversampling) : 0.f;
                    for (auto &s : power_.up) v = s.tick(v, c);
                    const float u = drive * supply * v / (1 + drift);
                    switch (design_.power) {
                    case Power::solid: v = u / std::pow(1 + std::pow(std::abs(u), 8.f), .125f); break;
                    case Power::none: v = u; break;
                    default: v = std::tanh(u + bias) - push; break;
                    }
                    for (auto &s : power_.down) v = s.tick(v, c);
                    amp = v;
                }
                if (design_.power != Power::solid) amp *= .6f + .4f * supply;
                const float heard = std::abs(amp);
                envelope_[c] += (heard > envelope_[c] ? sagAttack : sagRelease) * (heard - envelope_[c]);
                if (envelope_[c] < 1e-30f) envelope_[c] = 0;
                amp = depthFilter_.tick(presenceFilter_.tick(amp, c), c);
                amp = speakerShelfFilter_.tick(speakerPeakFilter_.tick(amp, c), c);
                const float mixed = pre + (amp - pre) * powerOn;
                const float blocked = mixed - dcIn_[c] + dcPole_ * dcOut_[c];
                dcIn_[c] = mixed;
                dcOut_[c] = std::abs(blocked) < 1e-30f ? 0.f : blocked;
                float y = dcOut_[c] * level;
                if (chorus != 0 || chorusWritten_) y = chorusTick(y, c, chorus);
                out[c][f] = y;
            }
            if (chorus != 0 || chorusWritten_) chorusPhase_ += chorusRate_ / rate_;
            if (chorusPhase_ >= 1) chorusPhase_ -= 1;
        }
    }
    // The built-in chorus: on two channels the second carries it (the first stays dry); on one,
    // half and half.
    float chorusTick(float y, std::size_t c, float amount) noexcept {
        auto &line = chorusLine_[c];
        const std::size_t size = line.size();
        line[chorusAt_[c]] = y;
        const double ms = 6 + 2.5 * std::sin(2 * std::numbers::pi * (chorusPhase_ + (c ? .25 : 0)));
        const double back = ms * 0.001 * rate_;
        double read = static_cast<double>(chorusAt_[c]) - back;
        while (read < 0) read += static_cast<double>(size);
        const auto i = static_cast<std::size_t>(read);
        const float frac = static_cast<float>(read - static_cast<double>(i));
        const float wet = line[i % size] + (line[(i + 1) % size] - line[i % size]) * frac;
        chorusAt_[c] = (chorusAt_[c] + 1) % size;
        chorusWritten_ = true;
        const float share = channels_ == 2 ? (c == 1 ? amount : 0.f) : .5f * amount;
        return y + (wet - y) * share;
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        const auto inRange = [&](float lo, float hi) { return value >= lo && value <= hi; };
        bool known = false;
        for (std::uint8_t i = 0; i < row_.count && !known; ++i) {
            const auto &d = ctls[row_.panel[i]];
            if (d.id != id) continue;
            if (!inRange(d.minimum, d.maximum) || (d.discrete && std::trunc(value) != value)) return false;
            value_[row_.panel[i]] = value;
            known = true;
        }
        if (!known && row_.core == H::preStackGeq)
            for (std::size_t b = 0; b < headGeqIds.size() && !known; ++b)
                if (id == headGeqIds[b]) { if (!inRange(-12, 12)) return false; geqValue_[b] = value; known = true; }
        if (!known)
            for (std::size_t e = 0; e < exCount && !known; ++e) {
                if (id != exIds[e] || (e == eLowCut && has(row_, cLowCut))) continue;
                const bool ok = e == eInput ? inRange(-24, 24) : e == eLowCut ? inRange(20, 400) : e == eBias ? inRange(-100, 100)
                              : e == eSpeaker ? inRange(0, 2) && std::trunc(value) == value
                              : e == ePower ? (value == 0 || value == 1) : inRange(0, 100);
                if (!ok) return false;
                ex_[e] = value;
                known = true;
            }
        if (!known) return false;
        retargetAll(frames);
        if (!gliding()) designAll();
        return true;
    }
    void clear() noexcept override {
        snapAll();
        lowCutOn_ = false;
        designAll();
        for (auto *b : {&lowCutFilter_, &brightFilter_, &brightCap_, &deepFilter_, &fatFilter_, &rockFilter_, &toneLow_,
                        &toneLift_, &shelfLow_, &shelfMid_, &shelfHigh_, &aggrFilter_, &ultraLoBoost_, &ultraLoCut_,
                        &ultraHiFilter_, &cutFilter_, &presenceFilter_, &depthFilter_, &speakerPeakFilter_,
                        &speakerShelfFilter_, &voiceLow_, &voiceBright_, &voiceMid_})
            b->clear();
        for (auto &b : geqFilter_) b.clear();
        network_.clear();
        for (auto *o : {&pre1_, &pre2_, &od_, &power_}) o->clear();
        stage_ = {}; envelope_ = {}; dcIn_ = {}; dcOut_ = {};
        for (auto &line : chorusLine_) std::fill(line.begin(), line.end(), 0.f);
        chorusAt_ = {}; chorusPhase_ = 0; chorusWritten_ = false;
        heard_ = false;
    }

    double rate_;
    const Row &row_;
    const HeadModel &model_;
    Design design_;
    unsigned stackAfter_;
    bool dual_;
    std::array<float, ctlCount> value_{};
    std::array<float, exCount> ex_{};
    std::array<float, 5> geqValue_{};
    double makeup_{1};
    std::array<double, 3> networkAt_{-1, -1, -1}; // The pot positions the network was last designed for.
    float coupling_{}, interstage_{}, miller_{};
    float blockAttack_{onePoleAt(30, rate_ * headOversampling)}, blockRelease_{onePoleAt(3, rate_ * headOversampling)};
    Ramp trim_, gain_, master_, bias_, sag_, power_on_, level_, lowCut_, bassK_, midK_, trebleK_, toneK_, brightDb_,
        mixBright_, deepDb_, fatDb_, rockDb_, pab_, od_on_, odGain_, ratio_, diode_, aggrDb_, ultraLo_, ultraHi_, cutHz_,
        presenceDb_, depthDb_, speakerPeak_, speakerShelf_, chorus_, midHz_;
    std::array<Ramp, 5> geq_;
    bool lowCutOn_{};
    Biquad lowCutFilter_, brightFilter_, brightCap_, deepFilter_, fatFilter_, rockFilter_, toneLow_, toneLift_, shelfLow_,
        shelfMid_, shelfHigh_, aggrFilter_, ultraLoBoost_, ultraLoCut_, ultraHiFilter_, cutFilter_, presenceFilter_,
        depthFilter_, speakerPeakFilter_, speakerShelfFilter_, voiceLow_, voiceBright_, voiceMid_;
    std::array<Biquad, 5> geqFilter_;
    Network network_;
    Oversampler pre1_, pre2_, od_, power_;
    std::array<std::array<Stage, 6>, maxChannels> stage_{};
    std::array<float, maxChannels> envelope_{}, dcIn_{}, dcOut_{};
    float dcPole_{static_cast<float>(std::exp(-2 * std::numbers::pi * headDcBlockHz / rate_))};
    std::array<std::vector<float>, maxChannels> chorusLine_;
    std::array<std::size_t, maxChannels> chorusAt_{};
    double chorusPhase_{}, chorusRate_{.7};
    bool chorusWritten_{};
    std::uint32_t glideClock_{};
    bool heard_{};
};
} // namespace

double treblePosition(float knob) { return std::clamp(knob / 10.0, 0.0, 1.0); }
double taperPosition(float knob) {
    const double k = std::clamp(knob / 10.0, 0.0, 1.0);
    return (std::exp(3.4 * k) - 1) / (std::exp(3.4) - 1); // Audio taper: about 15 % at half travel.
}
double toneNetworkGainDb(const ToneNetworkParts &p, double t, double m, double l, double hz) {
    return 20 * std::log10(std::abs(evaluate(analogNetwork(p, t, m, l), hz)));
}

bool isTopologyHead(std::string_view typeId) { return findRow(typeId) != nullptr; }
HeadCore topologyHeadCore(std::string_view typeId) { return findRow(typeId)->core; }

std::vector<ParameterDefinition> topologyHeadParameters(std::string_view typeId) {
    const auto *r = findRow(typeId);
    if (!r) return {};
    const auto *model = findHeadModel(typeId);
    const auto design = voiced(*r, *model);
    std::vector<ParameterDefinition> out;
    for (std::uint8_t i = 0; i < r->count; ++i) {
        const auto c = r->panel[i];
        const auto &d = ctls[c];
        float def = d.defaultValue;
        if (c == cVolume || c == cGain || c == cPreGain || c == cNormal || c == cBrightVol) def = model->gain;
        if (c == cMaster || c == cPostGain) def = model->master;
        if (c == cRectifier && typeId == "head.m240") def = 1;
        out.push_back({std::string(d.id), std::string(d.unit), d.minimum, d.maximum, def, 1,
                       d.discrete ? 0u : 64u, d.discrete, d.logarithmic});
    }
    if (r->core == H::preStackGeq)
        for (std::size_t b = 0; b < headGeqIds.size(); ++b)
            out.push_back({std::string(headGeqIds[b]), "dB", -12, 12, headGeqDefaultDb[b], 1, 64, false});
    out.push_back({"ex_input", "dB", -24, 24, 0, 1, 64, false});
    if (!has(*r, cLowCut)) // A panel Low Cut replaces the Expert one.
        out.push_back({"ex_low_cut", "Hz", 20, 400, 20, 1, 64, false, true});
    out.push_back({"ex_sag", "%", 0, 100, design.sag * 100, 1, 64, false});
    out.push_back({"ex_bias", "%", -100, 100, 0, 1, 64, false});
    out.push_back({"ex_feedback", "%", 0, 100, design.feedback * 100, 1, 64, false});
    out.push_back({"ex_speaker", "choice", 0, 2, static_cast<float>(model->speaker), 1, 0, true});
    out.push_back({"ex_power", "choice", 0, 1, design.power == Power::none ? 0.f : 1.f, 1, 0, true});
    out.push_back({"bypass", "boolean", 0, 1, 0, 1, 0, true});
    return out;
}

std::span<const std::string_view> topologyHeadChoices(std::string_view id) {
    static constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
    static constexpr std::array<std::string_view, 2> jazzRock{"Jazz", "Rock"};
    static constexpr std::array<std::string_view, 2> rectifier{"Tube", "Diode"};
    static constexpr std::array<std::string_view, 5> midFreq{"220 Hz", "450 Hz", "800 Hz", "1.6 kHz", "3 kHz"};
    static constexpr std::array<std::string_view, 3> speakerLoad{"Flat", "Open back", "Closed back"};
    if (id == "rock") return jazzRock;
    if (id == "rectifier") return rectifier;
    if (id == "mid_freq") return midFreq;
    if (id == "ex_speaker") return speakerLoad;
    for (const auto s : {"bright", "fat", "deep", "pab", "clip", "sat", "aggr", "geq_on", "ultra_lo", "ultra_hi", "chorus",
                         "ex_power"})
        if (id == s) return offOn;
    return {};
}

ModuleDefinition makeTopologyHead(std::string_view typeId, const NodeSpec &node, const ProcessSpec &spec) {
    const auto *r = findRow(typeId);
    const auto *model = findHeadModel(typeId);
    if (!r || !model) throw std::invalid_argument("not a topology head");
    if (node.channels != 1 && node.channels != 2) throw std::invalid_argument("effects require one or two channels");
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.parameters = topologyHeadParameters(typeId);
    return ModuleDefinition{std::move(descriptor), std::make_unique<TopologyHead>(node, spec, *r, *model)};
}

std::string_view topologyHeadParameterFrom9(std::string_view typeId, std::string_view id) {
    const auto *r = findRow(typeId);
    if (!r) return {};
    const auto first = [&](std::initializer_list<Ctl> options) -> std::string_view {
        for (const auto c : options)
            if (has(*r, c)) return ctls[c].id;
        return {};
    };
    if (id == "gain") return first({cVolume, cGain, cPreGain, cNormal, cBrightVol});
    if (id == "bass") return first({cBass, cLow});
    if (id == "mid") return first({cMid});
    if (id == "treble") return first({cTreble, cHigh, cTone});
    if (id == "master") return first({cMaster, cPostGain});
    if (id == "presence") return first({cPresence});
    if (id == "depth") return first({cDepth, cResonance});
    if (id == "bright") return first({cBright});
    if (id == "level" || id == "bypass") return id;
    if (id == "input") return "ex_input";
    if (id == "power") return "ex_power";
    if (id == "feedback") return "ex_feedback";
    if (id == "bias") return "ex_bias";
    if (id == "sag") return "ex_sag";
    if (id == "speaker") return "ex_speaker";
    return {};
}

} // namespace bessel
