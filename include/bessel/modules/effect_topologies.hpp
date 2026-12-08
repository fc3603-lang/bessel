#pragma once

#include "bessel/engine/engine.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bessel {

// Effect topologies (Phase 3C, schema 10). The ten catalogue compressors and seven catalogue
// tremolos ("dynamics.compressor.m###", "modulation.tremolo.m###", until now settings of the base
// modules) each run a core of their own (effect_topologies.cpp) and show their model's own panel.
// The base modules keep their structures. The cores are circuit and voicing designs; none is an
// emulation of, or has been compared with, any particular unit. (The catalogue phasers, delays
// and reverbs that gained their own controls in 3C keep their structures in effects.cpp.)
enum class EffectCore : std::uint8_t {
    vca,       // Feed-forward VCA compressor: RMS detector, soft knee, clean.
    fet,       // FET limiter: very fast attack, program-dependent release, slight odd harmonics.
    opto,      // Optical: a photocell's two-stage release (quick, then a slow tail that grows with use).
    variMu,    // Variable-gain tube: the ratio rises with the level (a wide soft knee).
    pedal,     // Pedal (OTA / JFET) compressor: fixed fast detector, squash with a snap on attacks.
    amplitude, // Tremolo: the level swings (classic, bias, optical cell, chopper).
    harmonic,  // Harmonic tremolo: the lows and highs swing in opposite phase.
    panner,    // Auto-panner.
};

// Whether typeId is a catalogue compressor or tremolo run by its own core.
[[nodiscard]] bool isTopologyEffect(std::string_view typeId);
[[nodiscard]] EffectCore topologyEffectCore(std::string_view typeId); // typeId must be one.
// Its parameters (its panel, bypass last), or empty when not one.
[[nodiscard]] std::vector<ParameterDefinition> topologyEffectParameters(std::string_view typeId);
// Choice names of a topology effect parameter (empty for a continuous one).
[[nodiscard]] std::span<const std::string_view> topologyEffectChoices(std::string_view parameterId);
[[nodiscard]] ModuleDefinition makeTopologyEffect(std::string_view typeId, const NodeSpec &, const ProcessSpec &);

// Schema 9 -> 10, for every catalogue compressor, tremolo, phaser and reverb whose controls
// changed in 3C: the parameter a schema-9 parameter becomes, or empty when the model has no such
// control (dropped). Never onto a control that works the other way or in other units.
[[nodiscard]] std::string_view catalogueEffectParameterFrom9(std::string_view typeId, std::string_view schema9Id);
// The catalogue phasers and reverbs whose controls changed in 3C (their panels in effects.cpp).
[[nodiscard]] bool hasOwnPanelSince3C(std::string_view typeId);

} // namespace bessel
