#pragma once

#include "bessel/modules/head_models.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace bessel {

// Drive models (08). Since schema 10 the catalogue models run circuit cores with their own panels
// (drive_topologies.hpp); this table keeps their titles, browser groups and the Drive / Tone
// defaults the cores start from. Earlier they shared one structure voiced per row; each model is its own module type, chosen in the model browser under the grid. The
// catalogue is the private selection (20 models, 2026-12-01). A model keeps its catalogue type ID
// ("drive.m074": the catalogue row; never changed, never reused); its title is a number with no
// gaps (01-20; the four original drives, which keep their own structures, 21-24) and its BESSEL
// name. A voicing is
// a design target set from the catalogue family and channel words: none is an emulation of, or
// has been compared with, any particular pedal.
//
// family: an index into driveModelFamilies; group: into driveModelGroups (the browser's filters).
// clip: 0 soft (tanh), 1 clean blend (the high-passed part soft-clipped), 2 hard, 3 uneven halves
// (fuzz; bias sets how uneven), 4 octave (the clipped wave plus its rectified copy, an octave up),
// 5 bit depth (Drive takes it from about 8 bits down to under one at a guitar's level). bias
// shifts the soft and hard curves (uneven clipping); blend adds the clean signal back after the
// clipper (any clip but octave and bit depth). Boosts (group 0) get louder with Drive: their
// output is scaled for Drive 0 only; the others stay about as loud as bypassed.
// preHighpassHz: a one-pole high-pass ahead of the clipper. preMidHz / preMidDb: a peak ahead of
// it. gainMinDb / gainMaxDb: the clipper's drive at Drive 0 and 10. toneLowHz / toneHighHz: the
// Tone low-pass at 0 and 100 %. postMidHz / postMidDb: a fixed peak after it. drive, tone, level:
// the model's defaults. Every fixed stage at 0 dB (or 0 Hz) is skipped.
struct DriveModel {
    std::string_view typeId, title;
    std::uint8_t family, group, clip;
    float preHighpassHz, preMidHz, preMidDb, gainMinDb, gainMaxDb, bias, blend, toneLowHz, toneHighHz, postMidHz,
        postMidDb, drive, tone, level;
};
inline constexpr std::array<std::string_view, 10> driveModelFamilies{
    "Clean boost", "Light overdrive", "Mid overdrive", "Tube overdrive", "Distortion",
    "Fuzz", "Muff fuzz", "Octave fuzz", "Bass preamp", "Special"};
inline constexpr std::array<std::string_view, 7> driveModelGroups{"Boost", "Overdrive", "Mid drive", "Distortion",
                                                                  "Fuzz", "Bass", "Special"};

// The selected catalogue models, in title order (01-20). Their type IDs keep the catalogue row.
[[nodiscard]] std::span<const DriveModel> driveModels();
// The four original drives ("drive.overdrive", "drive.mid_boost", "drive.hard_clip", "drive.fuzz"):
// only their titles, filters and defaults (Drive, Tone, Level) are used.
[[nodiscard]] std::span<const DriveModel> legacyDriveModels();
// Any drive type, or nullptr.
[[nodiscard]] const DriveModel *findDriveModel(std::string_view typeId);

} // namespace bessel
