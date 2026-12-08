#pragma once

#include "bessel/application/preset_bank.hpp"
#include "PresetTags.hpp"
#include <juce_core/juce_core.h>
#include <filesystem>
#include <string>
#include <vector>

namespace bessel::desktop {
// A backup of a preset library: a folder "<name>.besselbackup" holding backup.json (what is in
// it, with each preset's name and tags), the chosen presets (presets/NNN.preset), the library's Songs, Setlists and layouts,
// Global Setup, and the list of NAM / IR files the presets use (path and SHA-256; the files
// themselves are not copied). Message thread or a worker, never audio.
struct BackupChoice {
    std::uint32_t first{0}, last{presetBankSlotCount - 1}; // Preset positions, 0-based, inclusive.
    bool presets{true}, performance{true}, global{true};
};
struct BackupReport {
    std::vector<std::string> done, skipped, failed;
};
// destination must not exist yet.
BackupReport writeBackup(const std::filesystem::path &library, const juce::File &globalSetup,
                         const juce::File &destination, const BackupChoice &);

// What importing a backup would do, item by item; nothing is written by a preview.
struct ImportItem {
    enum class Kind { preset, performance, global };
    Kind kind{Kind::preset};
    std::uint32_t slot{};      // Preset: 0-based position.
    std::string name;          // Preset: its name; otherwise what it is.
    bool conflict{};           // The library / this machine has something else there.
    bool same{};               // Already there exactly: nothing to do.
    std::vector<std::string> missingAssets; // Files the preset needs that are not here as saved.
    std::string problem;       // Cannot be imported (damaged): why.
    bool take{};               // Import it: true at first unless it conflicts, is the same or has a problem.
    PresetSlotToken expected;  // Preset: the position as the preview saw it.
    std::string expectedBytes; // Songs and layouts / Global Setup: the file as the preview saw it.
    std::string file;          // Preset: its file in the backup, as the preview checked it.
    std::string sourceHash;    // SHA-256 of the backup's file as the preview read it.
    std::optional<TagMask> tags; // Preset: its tags in the backup (none in an older backup).
};
struct ImportPreview {
    std::vector<ImportItem> items;
    std::string error; // The backup cannot be read at all (nothing will change).
};
ImportPreview previewImport(const juce::File &backup, const std::filesystem::path &library,
                            const juce::File &globalSetup);
// Imports the items with take set. A preset position that changed since the preview is not
// replaced (failed: preview again).
BackupReport applyImport(const juce::File &backup, const std::filesystem::path &library, const juce::File &globalSetup,
                         const ImportPreview &);
} // namespace bessel::desktop
