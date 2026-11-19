#pragma once
#include "bessel/domain/control_document.hpp"
#include "bessel/engine/engine.hpp"
#include <filesystem>
#include <string_view>
namespace bessel {
template <class T> struct CodecResult {
    std::optional<T> value;
    std::vector<Diagnostic> diagnostics;
    bool migrated{}; // Decoded from an older preset schema and converted to the current one.
    explicit operator bool() const noexcept { return value.has_value(); }
};
// Bounded binary v1; empty manifests canonicalize to builtin sound/schema1
// standard. Presets and DAW states written with an older preset schema are converted to the
// current one when decoded (see parameter_migration.hpp); encoding writes only the current one.
inline constexpr std::size_t maxStateBytes = 4 * 1024 * 1024;
inline constexpr std::size_t maxStateItems = 16384;
inline constexpr std::size_t maxStateStringBytes = 16384;
CodecResult<std::string> encodePreset(const RigPreset &);
CodecResult<RigPreset> decodePreset(std::string_view);
CodecResult<std::string> encodeDawState(const DawState &);
CodecResult<DawState> decodeDawState(std::string_view);
// Tests only: the bytes a writer of an older preset schema (1 to current)
// would have laid out for these values, unconverted. Decoding them converts
// the values as for a real old file. Schemas before 4 have no Control Map.
CodecResult<std::string> encodePresetAsSchema(const RigPreset &, std::uint32_t schema);
CodecResult<std::string> encodeDawStateAsSchema(const DawState &, std::uint32_t schema);
CodecResult<RigPreset> validatePreset(const RigPreset &); // canonicalized copy, never mutates input
RigPreset makePresetForSave(const RigPreset &appliedPreset, const ControlFrame &);
RigPreset captureCurrentSound(const RigPreset &, const ControlFrame &);
DawState makeDawState(const RigPreset &committed, const ControlFrame &applied,
                      std::optional<RigPreset> recoveryDraft = std::nullopt);
std::string sha256(std::string_view);
std::vector<Diagnostic> validateAssets(const RigPreset &);
enum class AtomicSaveFailure { none, duringWrite, beforeRename, rename };
struct AtomicSaveOptions {
    AtomicSaveFailure failure{AtomicSaveFailure::none};
    std::optional<std::uint64_t> temporaryNonce{}; // deterministic collision testing; exclusive
                                                   // creation still applies
};
// temp+replace only: no crash durability, metadata preservation or writer
// serialization guarantee.
std::vector<Diagnostic> atomicSave(const std::filesystem::path &, std::string_view,
                                   AtomicSaveOptions = {});
CodecResult<RigPreset> moveNode(const RigPreset &, std::string_view instanceId, std::int32_t slot);
CodecResult<RigPreset> copyNode(const RigPreset &, std::string_view instanceId,
                                std::string newInstanceId = {});
CodecResult<RigPreset> deleteNode(const RigPreset &, std::string_view instanceId);
RigPreset importPreset(const RigPreset &incoming, const RigPreset &currentApplied,
                       bool adoptPresetHostMap = false);
} // namespace bessel
