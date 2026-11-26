#pragma once

#include "bessel/persistence/state_codec.hpp"

namespace bessel {

enum class SerialAssetOrder { ampThenCab, cabThenAmp };

// Structural inspection only: no asset I/O or DSP/platform preparation.
CodecResult<SerialAssetOrder> inspectSerialAssetOrder(const RigDocument &);

// Exchanges the serial endpoints and presentation slots while retaining node
// identities and every other preset value. Invalid input is never modified.
CodecResult<RigPreset> swapSerialAssets(const RigPreset &);

} // namespace bessel
