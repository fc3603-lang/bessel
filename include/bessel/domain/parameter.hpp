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
