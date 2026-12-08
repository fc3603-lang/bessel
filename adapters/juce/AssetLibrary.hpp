#pragma once

#include <juce_core/juce_core.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bessel::desktop {
// Numbered places for the NAM captures and Cab IRs a user has picked once, so
// they are chosen from a list afterwards instead of the file system. An entry
// only refers to a file where it is; a rig still records its own file path
// and hash, so renumbering or removing entries never changes a saved sound.
// Read and written on the message thread, never by audio processing.
class AssetLibrary {
  public:
    enum class Kind { nam, ir };
    struct Entry {
        int number{};      // 1..capacity.
        juce::String name; // The file name without its extension, at first.
        juce::String path;
        bool exists() const { return juce::File(path).existsAsFile(); }
    };
    static constexpr int capacity = 1024;
    // The library of this user account; the BESSEL_ASSET_LIBRARY environment
    // variable names another index file (tests use it).
    static juce::File defaultIndex();
    explicit AssetLibrary(juce::File index = defaultIndex());
    // In number order, as stored now (re-read every call).
    std::vector<Entry> entries(Kind) const;
    // The entry holding this file, if there is one.
    std::optional<Entry> find(Kind, const juce::String &path) const;
    // Puts the file in the first free place, or returns the place that
    // already holds it. Empty when the library is full or cannot be written,
    // and when its index exists but cannot be read (it is left as it is).
    std::optional<Entry> store(Kind, const juce::File &file);
    bool remove(Kind, int number);
    // The preset library folder chosen last, reopened by a new plug-in window
    // that has none (a project does not record it). Empty when none.
    juce::String presetLibrary() const;
    bool setPresetLibrary(const juce::String &folder);
    // Favourite presets of this user (12-08), by library folder and position; never in a preset
    // or the library. "factory" stands for the factory library.
    std::vector<std::uint32_t> favorites(const juce::String &library) const;
    bool setFavorite(const juce::String &library, std::uint32_t slot, bool favorite);

  private:
    juce::var read() const;
    bool write(const juce::var &) const;
    bool writeList(Kind, const std::vector<Entry> &) const;
    bool writeKey(const char *key, const juce::var &) const;
    juce::File index_;
};
} // namespace bessel::desktop
