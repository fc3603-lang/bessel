#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bessel::desktop {
// What a preset library holds for playing live, beside its presets (file
// performanceSetFile in the library folder): Songs, Setlists and footswitch
// layouts. They refer to presets by position (001..120), so they move with
// the library. Read and written by the message thread, never by audio.
inline constexpr const char *performanceSetFile = "performance.bessel-set";
inline constexpr std::size_t maxSongs = 128, maxSongSections = 32, maxSetlists = 32, maxSetlistEntries = 128;
inline constexpr std::size_t maxLayouts = 16, maxLayoutPages = 8, switchesPerPage = 8;
inline constexpr std::size_t maxPerformanceName = 64;

// A part of a Song: the preset position and the Scene to play it with
// (-1: the preset's own default Scene). Repeated parts may name the same
// position and Scene.
struct SongSection {
    std::string name;
    std::uint32_t slot{}; // 0..119.
    std::int32_t scene{-1};
    friend bool operator==(const SongSection &, const SongSection &) = default;
};
struct Song {
    std::string id, name; // id: fixed, what Setlists refer to.
    std::vector<SongSection> sections;
    friend bool operator==(const Song &, const Song &) = default;
};
// Songs in the order they are played; moving entries never changes a Song.
struct Setlist {
    std::string name;
    std::vector<std::string> songs; // Song ids; one Song may appear more than once.
    friend bool operator==(const Setlist &, const Setlist &) = default;
};

enum class SwitchAction {
    none,
    preset,          // number: preset position 0..119 (its default Scene).
    scene,           // number: Scene 0..3.
    bypass,          // instanceId: toggles the module's bypass.
    channel,         // instanceId and number: the module's Channel 0..3.
    nextSection,
    previousSection,
    songStart,       // The current Song's first section.
    nextSong,
    previousSong,
    nextPage,
    previousPage,
    tuner,           // Shows or hides the tuner.
    alias,           // number: page * switchesPerPage + switch of the same layout; does what that
                     // switch does (its press for a press, its hold for a hold). Never another alias.
};
struct SwitchBinding {
    SwitchAction action{SwitchAction::none};
    std::uint32_t number{};
    std::string instanceId;
    friend bool operator==(const SwitchBinding &, const SwitchBinding &) = default;
};
// One switch: a press (released within holdMilliseconds) and a hold do different things.
inline constexpr int holdMilliseconds = 500;
struct Footswitch {
    std::string label;
    std::uint32_t colour{0xff5a6b7d}; // ARGB.
    SwitchBinding press, hold;
    friend bool operator==(const Footswitch &, const Footswitch &) = default;
};
struct FootswitchPage {
    std::array<Footswitch, switchesPerPage> switches{};
    friend bool operator==(const FootswitchPage &, const FootswitchPage &) = default;
};
struct FootswitchLayout {
    std::string name;
    std::vector<FootswitchPage> pages; // 1..maxLayoutPages.
    friend bool operator==(const FootswitchLayout &, const FootswitchLayout &) = default;
};

struct PerformanceSet {
    std::vector<Song> songs;
    std::vector<Setlist> setlists;
    std::vector<FootswitchLayout> layouts;
    std::uint32_t startupLayout{}; // The layout shown when a window opens.
    // The foot controller: switch k (0-based, on every page) sends CC
    // switchControllers[k] (1..119 but 32) on switchChannel (1..16); -1: not assigned.
    // Value 64 or more is down, less is up.
    std::uint32_t switchChannel{1};
    std::array<std::int32_t, switchesPerPage> switchControllers{-1, -1, -1, -1, -1, -1, -1, -1};
    // Latching switches (each press of the pedal sends the other value, no release): every change
    // is a press; they have no hold.
    std::array<bool, switchesPerPage> switchLatching{};
    // Per-preset layouts: loading position `slot` shows layout `layout`; other positions show the
    // startup layout.
    struct PresetLayout {
        std::uint32_t slot{}, layout{};
        friend bool operator==(const PresetLayout &, const PresetLayout &) = default;
    };
    std::vector<PresetLayout> presetLayouts;
    friend bool operator==(const PerformanceSet &, const PerformanceSet &) = default;
};

// Empty when valid; otherwise why not (for the user).
std::string validate(const PerformanceSet &);
std::string encodePerformanceSet(const PerformanceSet &);
// Empty bytes: an empty set. nullopt (with why) when it cannot be read.
std::optional<PerformanceSet> decodePerformanceSet(const std::string &bytes, std::string *why = nullptr);

// Where the player is: a Setlist, an entry of it and a section of that entry's Song.
struct SetlistPosition {
    std::size_t setlist{}, entry{}, section{};
    friend bool operator==(const SetlistPosition &, const SetlistPosition &) = default;
};
const Song *songAt(const PerformanceSet &, const SetlistPosition &);
const SongSection *sectionAt(const PerformanceSet &, const SetlistPosition &);
// The position after a navigation action (next / previous section, Song
// start, next / previous Song); nullopt when there is nowhere to go. Songs
// without sections are passed over. Past a Song's last section is the next
// Song's first; before its first is the previous Song's last.
std::optional<SetlistPosition> navigate(const PerformanceSet &, SetlistPosition, SwitchAction);
// "Song: section" for each section that plays preset position slot.
std::vector<std::string> sectionsUsing(const PerformanceSet &, std::uint32_t slot);
// The layout to show once preset position `slot` is loaded.
std::uint32_t layoutForSlot(const PerformanceSet &, std::uint32_t slot);
// What switch k of `page` does for a press or a hold, an alias followed to its switch.
SwitchBinding switchBinding(const FootswitchLayout &, std::size_t page, std::size_t k, bool hold);
// Switch k's index for a MIDI CC (channel 1..16), if the foot controller sends it.
std::optional<std::size_t> switchForController(const PerformanceSet &, std::uint32_t channel,
                                               std::uint32_t controller);
} // namespace bessel::desktop
