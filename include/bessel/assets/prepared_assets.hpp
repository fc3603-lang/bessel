#pragma once
#include "bessel/modules/cab.hpp"
#include "bessel/persistence/state_codec.hpp"

namespace bessel {
// Non-realtime: decode exact in-memory WAV bytes without resampling or normalization.
[[nodiscard]] CabImpulse decodeCabWav(std::string_view bytes);
// Factories own immutable decoded payloads; future processing never reopens paths.
[[nodiscard]] CodecResult<ModuleRegistry> preparePresetRegistry(const RigPreset &);
[[nodiscard]] CompileResult compilePreset(const RigPreset &, const DeviceProfile &, const ProcessSpec &);
} // namespace bessel
