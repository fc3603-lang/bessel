#pragma once

#include "bessel/engine/engine.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bessel {

// Amp head topologies (Phase 3A, schema 10): the 57 catalogue heads ("head.m###") each run one
// of ten circuit cores (amp_topologies.cpp) and show the controls of their model's own front
// panel (Main page), a five-band graphic EQ page on the cores that have one ("geq_" IDs) and an
// Expert page of deeper settings shared by all ("ex_" IDs). Every parameter ID means the same
// thing, with the same range and caption, on every head. The cores are circuit and voicing
// designs; none is an emulation of, or has been compared with, any particular amplifier. The
// three original heads ("head.clean", "head.edge", "head.high_gain") keep their own structure.
enum class HeadCore : std::uint8_t {
    american,    // A: coupled three-knob passive network after the first stage, clean push-pull.
    tweed,       // B: one-knob high cut (or none; the two big ones a three-knob network), early
                 // break-up, cathode-bias compression, big sag.
    classA,      // C: two-knob network, no feedback (no Presence), post Tone Cut.
    british,     // D: cold-clipper cascade, network after the preamp, feedback with Presence.
    boutique,    // E: network that PAB bypasses, optional overdrive stage with Ratio.
    hotRod,      // F: three-four cold stages, Presence and Depth, Sat / Fat switches.
    dualMode,    // G: two feedback modes (vintage / modern), rectifier switch.
    preStackGeq, // H: network before the drive stages, five-band graphic after them.
    highGain,    // I: five-six tight cold stages, Resonance / Depth and Presence.
    bassLinear,  // J: bass tube heads, a linear solid-state head, a studio tube preamp.
};
inline constexpr std::array<std::string_view, 10> headCoreNames{
    "American", "Tweed", "Class A", "British", "Boutique", "Hot-rodded", "Dual mode", "Pre-stack + GEQ", "High gain",
    "Bass / linear"};

// Whether typeId is a catalogue head run by a topology core.
[[nodiscard]] bool isTopologyHead(std::string_view typeId);
[[nodiscard]] HeadCore topologyHeadCore(std::string_view typeId); // typeId must be one.
// Its parameters (Main, then GEQ, then Expert; bypass last), or empty when not one.
[[nodiscard]] std::vector<ParameterDefinition> topologyHeadParameters(std::string_view typeId);
// Choice names of a topology head parameter (empty for a continuous one).
[[nodiscard]] std::span<const std::string_view> topologyHeadChoices(std::string_view parameterId);
[[nodiscard]] ModuleDefinition makeTopologyHead(std::string_view typeId, const NodeSpec &, const ProcessSpec &);

// Schema 9 -> 10: the parameter a schema-9 head parameter becomes on a topology head, or empty
// when that model has no such control (its value is dropped, its new controls take their
// defaults). The fixed tone controls ("bass", "treble"...) keep their name where the model has
// them; the drive, the power stage and the deeper settings follow the model's panel.
[[nodiscard]] std::string_view topologyHeadParameterFrom9(std::string_view typeId, std::string_view schema9Id);

// The coupled three-knob passive tone network (a treble pot fed through a small capacitor, a
// slope resistor feeding the bass and mid capacitors, bass and mid pots to ground; the output at
// the treble pot's wiper into a 1 MOhm grid), with the part values of one design. Exposed for
// the tests: its response is computed from the network's nodal equations, as the core does.
struct ToneNetworkParts {
    double treblePot, bassPot, midPot, slope, trebleCap, bassCap, midCap;
};
// Part sets the cores use: 0 tweed, 1 American, 2 British, 3 two-knob (fixed mid), 4 modern.
inline constexpr std::array<ToneNetworkParts, 5> toneNetworkParts{{
    {250e3, 1e6, 25e3, 56e3, 250e-12, 20e-9, 20e-9},
    {250e3, 250e3, 10e3, 100e3, 250e-12, 100e-9, 47e-9},
    {220e3, 1e6, 25e3, 33e3, 470e-12, 22e-9, 22e-9},
    {1e6, 1e6, 10e3, 100e3, 56e-12, 22e-9, 22e-9},
    {250e3, 1e6, 25e3, 47e3, 250e-12, 47e-9, 22e-9},
}};
inline constexpr double toneNetworkLoad = 1e6;
// A pot section's least resistance: its end resistance, this share of the pot.
inline constexpr double toneNetworkEnd = .005;
// Pot positions (0-1 of the wiper travel) from 0-10 knobs: treble linear, bass and mid audio taper.
[[nodiscard]] double treblePosition(float knob);
[[nodiscard]] double taperPosition(float knob);
// Its analog transfer function's magnitude (dB) at hz for pot positions t, m, l.
[[nodiscard]] double toneNetworkGainDb(const ToneNetworkParts &, double t, double m, double l, double hz);

} // namespace bessel
