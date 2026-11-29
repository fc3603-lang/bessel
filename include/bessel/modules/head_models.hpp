#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace bessel {

// Amp heads (02). One structure (effects.cpp, Head) voiced per model; each model is its own
// module type, chosen in the amp browser under the grid. A title is the model's number (three
// digits: the catalogue's index, the same as in its type ID; the original three heads are 336-338)
// and its name. A voicing is a design target set
// from a gain class, a tone-stack position and channel words (Bright, Jumped, Normal, Boost...):
// none is an emulation of, or has been compared with, any particular amplifier.
//
// style: the family the voicing follows, an index into headModelStyles (for the browser's
// filter). voice: the preamp, an index into headStyles (stages, gain law, stage asymmetry).
// tone: where the Bass / Mid / Treble stack sits: 0 after the preamp, 1 after its first stage
// (heads with one stage: after the preamp), 2 before it.
// gainOffsetDb: added to the voice's preamp gain. lowDb / brightDb: fixed shelves before the
// preamp (headVoiceLowHz, headVoiceBrightHz). midHz / midDb: a fixed peak after the tone stack.
// interstageHz / topHz: the coupling high-pass between stages and the stages' top low-pass.
// bias: added to the voice's stage asymmetry. gain, master, sag, speaker: the model's defaults
// for those controls (spec 02: a model's own initial values come before the style template).
// Every fixed stage at 0 dB is skipped, so the three original heads sound as they always have.
struct HeadModel {
    std::string_view typeId, title;
    std::uint8_t style, voice, tone;
    float gainOffsetDb, lowDb, brightDb, midHz, midDb, interstageHz, topHz, bias, gain, master, sag;
    int speaker;
};
inline constexpr std::array<std::string_view, 10> headModelStyles{
    "American", "Tweed", "British", "Class A", "Boutique", "Hot-rodded", "Modern", "Bass", "Solid state", "Generic"};
// Gain classes for the browser's filter, from quietest; headVoiceGainClass maps a voice to one.
inline constexpr std::array<std::string_view, 5> headGainClasses{"Clean", "Edge", "Crunch", "Mid gain", "High gain"};
inline constexpr std::array<std::uint8_t, 5> headVoiceGainClass{0, 1, 4, 2, 3};
inline constexpr double headVoiceLowHz = 120, headVoiceBrightHz = 2500, headVoiceMidQ = .8;

// The 335 catalogue models ("head.m001"...), in catalogue order. IDs are never renumbered.
[[nodiscard]] std::span<const HeadModel> headModels();
// The three original heads ("head.clean", "head.edge", "head.high_gain").
[[nodiscard]] std::span<const HeadModel> legacyHeadModels();
// Any head type, or nullptr.
[[nodiscard]] const HeadModel *findHeadModel(std::string_view typeId);
// The number in front of a model's title ("093 Rkrvb 50 MKII": 93) and the name after it.
[[nodiscard]] constexpr int modelNumber(std::string_view title) {
    int n = 0;
    for (const char c : title) {
        if (c < '0' || c > '9') break;
        n = n * 10 + (c - '0');
    }
    return n;
}
[[nodiscard]] constexpr std::string_view modelName(std::string_view title) {
    const auto space = title.find(' ');
    return space == std::string_view::npos || modelNumber(title) == 0 ? title : title.substr(space + 1);
}
[[nodiscard]] constexpr int headModelNumber(const HeadModel &m) { return modelNumber(m.title); }
[[nodiscard]] constexpr std::string_view headModelName(const HeadModel &m) { return modelName(m.title); }

} // namespace bessel
