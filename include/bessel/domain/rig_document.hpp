#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bessel {

enum class PortKind { audio, sidechain };

struct NodeSpec {
    std::string instanceId;
    std::string typeId;
    std::uint32_t channels{1};
    std::uint32_t interfaceChannel{0};
    float gain{1.0f};
    std::array<float, 2> mixGains{1.0f, 1.0f};
    std::uint32_t delayFrames{0};
    std::uint32_t algorithmLatencyFrames{0};
    std::int32_t layoutSlot{0}; // Presentation only; never determines signal order.
    friend bool operator==(const NodeSpec &, const NodeSpec &) = default;
};

struct Connection {
    std::string sourceId;
    std::string sourcePort;
    std::string destinationId;
    std::string destinationPort;
    PortKind kind{PortKind::audio};
    friend bool operator==(const Connection &, const Connection &) = default;
};

struct RigDocument {
    std::string rigId;
    std::vector<NodeSpec> nodes;
    std::vector<Connection> connections;
    // The grid row beside which interface pair n's IN / OUT is drawn (presentation and the
    // cable rules only; the pair, its channels and its endpoint stay). Always a permutation
    // of 0-3; from preset schema 9, older presets read as each pair on its own row.
    std::array<std::uint8_t, 4> inputRows{0, 1, 2, 3}, outputRows{0, 1, 2, 3};
    friend bool operator==(const RigDocument &, const RigDocument &) = default;
};

struct DeviceProfile {
    std::uint32_t inputChannels{4};
    std::uint32_t outputChannels{4};
    std::uint32_t maxNodes{128};
    std::uint32_t maxConnections{256};
    std::uint32_t maxDelayFrames{1'048'576};
    std::uint64_t maxBufferSamples{16'777'216};
};

} // namespace bessel
