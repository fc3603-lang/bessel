#pragma once

#include "bessel/application/preset_bank.hpp"
#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bessel::desktop {
// Preset tags (12-08): a fixed list in three groups. A preset's tags are a mask, bit i the i-th tag
// in the order below. They live beside the library's presets (presetTagsFile, through the
// library's extras), by position, not in the preset itself, so the preset schema is unchanged.
// What keeps them when a position is written: Save keeps them; Save As, Rename and Import preset
// take the form's or the file's; a library backup carries them with each preset.
using TagMask = std::uint32_t;
struct PresetTagGroup {
    std::string_view name;
    std::vector<std::string_view> tags;
};
const std::array<PresetTagGroup, 3> &presetTagGroups();
int presetTagCount();
std::string_view presetTagName(int bit);
int presetTagGroup(int bit); // Which group the tag is in.
std::vector<std::string> tagNames(TagMask);
TagMask tagMaskOf(const std::vector<std::string> &names); // Names not on the list are dropped.

inline constexpr std::string_view presetTagsFile = "preset-tags.json";
struct PresetTagSet {
    std::array<TagMask, presetBankSlotCount> slots{};
    friend bool operator==(const PresetTagSet &, const PresetTagSet &) = default;
};
std::string encodePresetTags(const PresetTagSet &);
// Empty bytes (no file yet) read as no tags; a file that cannot be read gives none, with why.
std::optional<PresetTagSet> decodePresetTags(std::string_view bytes, std::string *why = nullptr);
// Sets one position's tags in the library at root: the bits in `affected` become mask's, the rest
// as they are in the file now (another window may have changed them); retried when the file
// changed meanwhile. A damaged file is not overwritten. Not on the audio thread.
std::optional<PresetTagSet> storePresetTags(const std::filesystem::path &root, std::uint32_t slot, TagMask mask,
                                            std::string *why = nullptr, TagMask affected = ~TagMask{});
std::optional<PresetTagSet> readPresetTags(const std::filesystem::path &root, std::string *why = nullptr);

// The preset browser's filter: Factory or User (neither: both), then Favorites, tags (any of
// those chosen within a group, every group that has one chosen) and the search (a number is a
// position, "5" or "005"; otherwise part of the name, any case) narrow it.
struct PresetFilter {
    enum class Side { all, factory, user };
    Side side{Side::all};
    bool favorites{};
    TagMask tags{};
    juce::String search;
};
struct PresetRow {
    bool factory{};
    std::uint32_t slot{};
    juce::String name; // Empty: an empty position.
    TagMask tags{};
    bool favorite{};
    bool empty() const { return name.isEmpty(); }
};
// Empty positions are listed in the User view only (to save or import into).
bool presetMatches(const PresetFilter &, const PresetRow &);

// One preset as a file (.besselpreset): its name, tags and the preset as the library stores it.
inline constexpr const char *presetFileExtension = ".besselpreset";
struct PresetFileContents {
    std::string name;
    TagMask tags{};
    RigPreset preset;
};
bool writePresetFile(const juce::File &, const PresetFileContents &, std::string *why = nullptr);
std::optional<PresetFileContents> readPresetFile(const juce::File &, std::string *why = nullptr);
} // namespace bessel::desktop
