#pragma once

#include "bessel/engine/engine.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bessel {

// Drive topologies (Phase 3B, schema 10): the 20 catalogue drives ("drive.m###") each run one of
// eight circuit cores (drive_topologies.cpp) and show the controls of their model's own panel
// (Main page) and an Expert page shared by all ("ex_" IDs). Every parameter ID means the same
// thing, with the same range and caption, on every catalogue drive. The cores are circuit and
// voicing designs; none is an emulation of, or has been compared with, any particular pedal. The
// four original drives ("drive.overdrive", "drive.mid_boost", "drive.hard_clip", "drive.fuzz")
// keep their own structures.
enum class DriveCore : std::uint8_t {
    cleanBoost,  // Clean / treble boost: a linear gain stage (active two-band EQ, or a treble boost).
    dualGang,    // Dual-gang gain: the clean signal fades out as the clipped one comes in.
    opAmpLoop,   // Clippers in an op-amp's feedback loop: the clean signal stays in the output.
    transparent, // Low-gain overdrives: open, little colouring; a tube-stage cascade.
    distortion,  // Hard clipping after an op-amp gain stage, each with its own tone control.
    fuzz,        // Transistor fuzzes: input-sensitive clipping, a cascaded clipper, an octave.
    bassPreamp,  // Bass preamps: the low band stays clean, the high band is driven, blended.
    special,     // Tape saturation and a bit crusher.
};
inline constexpr std::array<std::string_view, 8> driveCoreNames{
    "Clean boost", "Dual-gang gain", "Op-amp loop", "Transparent", "Distortion", "Fuzz", "Bass preamp", "Special"};

// Whether typeId is a catalogue drive run by a topology core.
[[nodiscard]] bool isTopologyDrive(std::string_view typeId);
[[nodiscard]] DriveCore topologyDriveCore(std::string_view typeId); // typeId must be one.
// Its parameters (Main, then Expert; bypass last), or empty when not one.
[[nodiscard]] std::vector<ParameterDefinition> topologyDriveParameters(std::string_view typeId);
// Choice names of a topology drive parameter (empty for a continuous one).
[[nodiscard]] std::span<const std::string_view> topologyDriveChoices(std::string_view parameterId);
[[nodiscard]] ModuleDefinition makeTopologyDrive(std::string_view typeId, const NodeSpec &, const ProcessSpec &);

// Schema 9 -> 10: the parameter a schema-9 drive parameter ("drive", "tone", "level",
// "low_cut", "input") becomes on a topology drive, or empty when that model has no such control
// (its value is dropped). Drive goes to the model's drive control (Gain, Drive, Distortion, Fuzz,
// Sustain, Boost), Level to its output control (Level, Volume, Output), Tone only where the model
// has a Tone knob; Low cut and Input go to the Expert page.
[[nodiscard]] std::string_view topologyDriveParameterFrom9(std::string_view typeId, std::string_view schema9Id);

} // namespace bessel
