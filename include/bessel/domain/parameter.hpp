#pragma once
#include <cstdint>
#include <string>

namespace bessel {
struct ParameterAddress {
    std::string instanceId, parameterId;
    friend bool operator==(const ParameterAddress &, const ParameterAddress &) = default;
};
struct ParameterDefinition {
    std::string id, unit;
    float minimum{}, maximum{1}, defaultValue{};
    std::uint32_t schemaVersion{1}, smoothingFrames{};
    bool discrete{};
    // A frequency-like range (minimum > 0) whose 0-1 position is on a log
    // scale: the middle of a knob, host slot or MIDI control is the geometric
    // mean of the ends. Linear otherwise.
    bool logarithmic{};
    friend bool operator==(const ParameterDefinition &, const ParameterDefinition &) = default;
};
struct ParameterSpec {
    ParameterAddress address;
    std::string typeId;
    std::uint32_t algorithmVersion{1};
    ParameterDefinition definition;
    float initialValue{};
    friend bool operator==(const ParameterSpec &, const ParameterSpec &) = default;
};
} // namespace bessel
