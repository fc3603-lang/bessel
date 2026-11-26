#pragma once

#include "bessel/engine/engine.hpp"
#include <cstdint>
#include <string_view>
#include <vector>

namespace bessel {
// Restricted, mono NAM LSTM capture data. Decode and prepare are non-realtime.
// Model/recording rights are established by the caller independently of NAM's license.
struct NamLstmModel {
    double sampleRate{};
    std::uint32_t numLayers{}, hiddenSize{};
    std::vector<float> weights;
};

[[nodiscard]] NamLstmModel decodeNamLstm(std::string_view bytes);
// Prepares independent mono model state for each channel, then warms exactly
// sampleRate/2 frames. reset() restores that prepared state without allocation.
[[nodiscard]] ModuleDefinition makeNamLstmModule(const NodeSpec &, const ProcessSpec &,
                                                  const NamLstmModel &);
} // namespace bessel
