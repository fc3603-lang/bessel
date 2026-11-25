#pragma once

#include "bessel/persistence/state_codec.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace bessel {
inline constexpr std::uint32_t presetBankSlotCount = 120;
inline constexpr std::size_t maxPresetBankIndexBytes = 128 * 1024;

// Empty slots use {0, ""}. Revision detects replacement even with identical bytes.
struct PresetSlotToken {
    std::uint64_t revision{};
    std::string contentHash;
    bool operator==(const PresetSlotToken &) const = default;
};
struct PresetBankEntry {
    std::string name;
    PresetSlotToken token;
};
struct PresetBankSnapshot {
    std::uint64_t revision{};
    std::array<std::optional<PresetBankEntry>, presetBankSlotCount> slots{};
};
struct LoadedBankPreset {
    std::uint32_t slot{};
    std::string name;
    RigPreset preset;
    PresetSlotToken token;
    std::uint64_t bankRevision{};
};
struct PresetBankSaveOptions {
    AtomicSaveFailure blobFailure{AtomicSaveFailure::none};
    AtomicSaveFailure indexFailure{AtomicSaveFailure::none};
};
struct SaveSlotRequest {
    std::uint32_t slot{}; // Zero based: 0..119 (display 001..120).
    std::string name;
    RigPreset preset;
    PresetSlotToken expected;
    bool replaceOccupied{};
    PresetBankSaveOptions options{};
};
struct SavedBankPreset {
    PresetBankSnapshot snapshot;
    std::uint32_t slot{};
    PresetSlotToken token;
};
// bank.readback reports a completed index commit whose required readback
// could not be verified; refresh the library before retrying such an operation.
using SaveSlotResult = CodecResult<SavedBankPreset>;

// All operations perform filesystem I/O and are non-real-time. A per-library
// cross-process lock uses a bounded wait and reports bank.busy on contention.
// First access initializes a new library with an empty index and blob directory.
// A missing index in an initialized library is an error. refresh reads metadata;
// readSlot additionally verifies and decodes the selected payload.
// No graph identities are rewritten and no asset files are moved.
class PresetBank {
  public:
    explicit PresetBank(std::filesystem::path root);
    CodecResult<PresetBankSnapshot> refresh() const;
    CodecResult<LoadedBankPreset> readSlot(
        std::uint32_t zeroBasedSlot,
        std::optional<PresetSlotToken> expected = std::nullopt) const;
    SaveSlotResult saveSlot(const SaveSlotRequest &) const;
    // A file of this library beside its presets (the Songs, Setlists and footswitch layouts),
    // read and replaced whole under the library's lock; name is a plain file name. A missing
    // file reads as empty. At most maxPresetBankIndexBytes.
    CodecResult<std::string> readExtra(std::string_view name) const;
    std::vector<Diagnostic> writeExtra(std::string_view name, std::string_view bytes) const;
    // As writeExtra, only when the file still holds `expected` (empty: missing or empty);
    // bank.conflict otherwise (another window wrote it meanwhile).
    std::vector<Diagnostic> replaceExtra(std::string_view name, std::string_view expected, std::string_view bytes) const;
    const std::filesystem::path &root() const noexcept { return root_; }

  private:
    std::filesystem::path root_;
};
} // namespace bessel
