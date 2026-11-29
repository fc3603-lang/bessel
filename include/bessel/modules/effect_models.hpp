#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace bessel {

// Effect models (07 catalogue): each is its own module type on the module's existing structure,
// voiced by a row here and chosen in the model browser under the grid. A title is the model's
// number (three digits: its row among the module's catalogue entries, the same as in its type ID)
// and its name. A voicing is a design target: none is an emulation of, or has been compared with,
// any particular unit.

// Reverb (30). base: the structure (0 room, 1 hall, 2 plate, 3 spring, as reverb.room's types).
// lineScale / earlyScale: the delay-network lines and the early reflections against Room's.
// diffusion: the input all-passes' gain. dampingScale: multiplies Damping. decay, predelay,
// damping, early, lowCut, mix: the model's defaults. highCutHz: a fixed one-pole low-pass on the
// wet sound (0: none). echoMs / echoDb: one discrete echo of the pre-delayed input in the wet
// sound and fed into the network (0 ms: none).
struct ReverbModel {
    std::string_view typeId, title;
    std::uint8_t group, base;
    float lineScale, earlyScale, diffusion, dampingScale, decay, predelay, damping, early, lowCut, mix, highCutHz, echoMs, echoDb;
};
inline constexpr std::array<std::string_view, 9> reverbModelGroups{"Room", "Chamber", "Hall", "Huge", "Plate",
                                                                   "Spring", "Cloud", "Echo", "Sfx"};
// The 79 catalogue reverbs ("reverb.m001"...); reverb.room (its four switchable spaces) is 080.
[[nodiscard]] std::span<const ReverbModel> reverbModels();
[[nodiscard]] const ReverbModel *findReverbModel(std::string_view typeId);
inline constexpr std::string_view reverbRoomTitle = "080 Reverb";

// Delay (07). On delay.digital's controls (mode, time, division, feedback, high cut, mix), with
// fixed voicing: rightRatio (the second channel's time against the first: a stereo offset, 1 for
// none), pingPong (the input enters the first channel, the repeats cross sides), tap2Ratio /
// tap2Gain (a second tap at that ratio of the time, 0: none), lowCutHz (a one-pole high-pass on
// the repeats, 0: none), drive (soft saturation of the repeats, 0: none), bits (repeats quantised
// to that depth, 0: none), modRateHz / modDepthMs (the delay swings: chorus-like or tape wow),
// diffusion (two all-passes on the wet sound, 0: none), sweepRateHz (a swept low-pass on the wet
// sound, 0: none), tremRateHz / tremDepth / tremPhase (the wet sound pulses; a phase of 180
// degrees between the sides pans it), duck (0-1: the wet sound backs off while playing). time,
// feedback, highCut, mix: the model's defaults. A time change crossfades.
struct DelayModel {
    std::string_view typeId, title;
    std::uint8_t group;
    float time, feedback, highCut, mix, rightRatio;
    bool pingPong;
    float tap2Ratio, tap2Gain, lowCutHz, drive, bits, modRateHz, modDepthMs, diffusion, sweepRateHz, tremRateHz, tremDepth,
        tremPhase, duck;
};
inline constexpr std::array<std::string_view, 7> delayModelGroups{"Digital", "Analog", "Tape", "Stereo", "Modulated",
                                                                  "Ambient", "Special"};
// The catalogue delays ("delay.m001"...; the catalogue's Reverse Delay, which needs its own
// algorithm, is not among them: its number is skipped). delay.digital is 030.
[[nodiscard]] std::span<const DelayModel> delayModels();
[[nodiscard]] const DelayModel *findDelayModel(std::string_view typeId);
inline constexpr std::string_view digitalDelayTitle = "030 Digital Delay";

// Chorus (04) and Flanger (12): one modulated-delay structure (VoicedChorus). kind: 0 chorus
// (modulation.chorus's controls: voices 1-8, rate, depth, phase, mix; the delay swings around
// delayMs), 1 flanger (modulation.flanger's: delay, rate, depth, feedback, mix; the sweep scales
// the delay), 2 vibrato (chorus controls, the wet sound alone). waveform: 0 sine, 1 triangle,
// 2 stepped (eight steps a cycle), 3 smoothed random. toneHz: a one-pole low-pass on the wet sound
// (0: none); lowKeepHz: below it the wet sound is left dry (a bass chorus; 0: none); drive: soft
// saturation of the wet sound (0: none). thruZero: the dry signal is delayed by the manual delay,
// so the sweep passes through it. voices, rate, depth, phase, mix, delayMs, feedback: the model's
// defaults (phase in degrees between the sides).
struct ModulationModel {
    std::string_view typeId, title;
    std::uint8_t group, kind, waveform;
    float voices, rate, depth, phase, mix, delayMs, feedback, toneHz, lowKeepHz, drive;
    bool thruZero;
};
inline constexpr std::array<std::string_view, 6> chorusModelGroups{"Digital", "Analog", "Multi-voice", "Tape & vibrato",
                                                                   "Ensemble", "Pedal"};
inline constexpr std::array<std::string_view, 6> flangerModelGroups{"Classic", "Stereo", "Thru-zero", "Cancel",
                                                                    "Signature", "Special"};
// The catalogue choruses ("modulation.chorus.m001"...; modulation.chorus is 028) and flangers
// ("modulation.flanger.m001"...; modulation.flanger is 033).
[[nodiscard]] std::span<const ModulationModel> chorusModels();
[[nodiscard]] std::span<const ModulationModel> flangerModels();
[[nodiscard]] const ModulationModel *findModulationModel(std::string_view typeId);
inline constexpr std::string_view chorusTitle = "028 Chorus", flangerTitle = "033 Flanger";

// Phaser (25): modulation.phaser's controls (stages, rate, centre, depth, feedback, mix) with
// fixed voicing. waveform: 0 sine, 1 triangle, 2 photocell (a quick rise, a slow fall), 3 rising
// ramp (a barber pole). spread: the second side's LFO phase in degrees. staggered: the stages'
// corners spread over two octaves (a vibe) rather than shared. toneHz: a one-pole low-pass on the
// wet sound (0: none). stages (an index into phaserStageCounts), rate, centre, depth, feedback,
// mix: the model's defaults.
struct PhaserModel {
    std::string_view typeId, title;
    std::uint8_t group, waveform;
    float stages, rate, centre, depth, feedback, mix, spread, toneHz;
    bool staggered;
};
inline constexpr std::array<std::string_view, 4> phaserModelGroups{"Classic", "Vibe", "Stereo", "Special"};
// The catalogue phasers ("modulation.phaser.m001"...); modulation.phaser is 020.
[[nodiscard]] std::span<const PhaserModel> phaserModels();
[[nodiscard]] const PhaserModel *findPhaserModel(std::string_view typeId);
inline constexpr std::string_view phaserTitle = "020 Phaser";

// Preset models: a base module's own structure started from a catalogue entry's settings (the
// catalogue calls these types presets, or they differ mainly in their settings): wah, compressor,
// tremolo, gate, enhancer, multitap, matrix and dense delays, pitch (the entries its one voice can
// make; the others' numbers are skipped). values: the settings that differ
// from the base module's defaults (they become the model's defaults). A family: the base, its
// numbered title (the original type keeps its structure and comes after the catalogue's), the
// browser's heading, the add menu's entry and the groups.
struct PresetValue {
    std::string_view id;
    float value;
};
struct PresetModel {
    std::string_view typeId, title, base;
    std::uint8_t group;
    std::span<const PresetValue> values;
};
struct PresetFamily {
    std::string_view base, title, heading, menuName;
    std::span<const std::string_view> groups;
};
[[nodiscard]] std::span<const PresetModel> presetModels();
[[nodiscard]] std::span<const PresetFamily> presetFamilies();
[[nodiscard]] const PresetModel *findPresetModel(std::string_view typeId);
[[nodiscard]] const PresetFamily *findPresetFamily(std::string_view base);

} // namespace bessel
