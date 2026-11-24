#include "HostState.hpp"
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace bessel::desktop {
namespace {
constexpr std::string_view magic = "BESSELHS";
constexpr std::size_t headerBytes = 74;
constexpr std::size_t valuesBytes = hostSlotCount * sizeof(std::uint32_t);
constexpr std::size_t prefixBytes = valuesBytes + sizeof(std::uint32_t);
constexpr std::size_t maximumEnvelopeBytes = headerBytes + prefixBytes + maxStateBytes;
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);

void require(bool valid, const char *message) {
    if (!valid)
        throw std::invalid_argument(message);
}
template <class T> CodecResult<T> failure(const std::exception &error) {
    return {{}, {{"host_state.invalid", {}, {}, error.what()}}};
}
bool normalized(float value) noexcept { return std::isfinite(value) && value >= 0 && value <= 1; }
void validateValues(const HostValues &values) {
    for (float value : values)
        require(normalized(value), "host value must be finite and normalized");
}
const std::vector<HostSlot> &coreSlots(const HostState &state) {
    return std::visit(
        [](const auto &core) -> const std::vector<HostSlot> & {
            if constexpr (std::is_same_v<std::decay_t<decltype(core)>, RigPreset>)
                return core.controls.hostSlots;
            else
                return core.applied.document.hostSlots;
        },
        state.core);
}
void validateCapacity(const std::vector<HostSlot> &slots) {
    for (const auto &slot : slots)
        require(slot.slot < hostSlotCount, "core host slot exceeds adapter capacity");
}
void appendU32(std::string &bytes, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        bytes += static_cast<char>((value >> (i * 8)) & 255);
}
std::uint32_t readU32(std::string_view bytes, std::size_t offset) noexcept {
    std::uint32_t value{};
    for (unsigned i = 0; i < 4; ++i)
        value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + i]))
                 << (i * 8);
    return value;
}
} // namespace

HostValues defaultHostValues() noexcept {
    HostValues values;
    values.fill(.5f);
    return values;
}
std::optional<std::string> hostParameterId(std::uint32_t slot) {
    if (slot >= hostSlotCount)
        return std::nullopt;
    std::string id = "bessel.host.000";
    id[id.size() - 3] = static_cast<char>('0' + slot / 100);
    id[id.size() - 2] = static_cast<char>('0' + slot / 10 % 10);
    id[id.size() - 1] = static_cast<char>('0' + slot % 10);
    return id;
}
CodecResult<std::string> encodeHostState(const HostState &state) {
    try {
        // Validate every supplied value, including values that core ownership overrides.
        validateValues(state.hostValues);
        const auto &slots = coreSlots(state);
        validateCapacity(slots);
        auto native = std::visit(
            [](const auto &core) {
                if constexpr (std::is_same_v<std::decay_t<decltype(core)>, RigPreset>)
                    return encodePreset(core);
                else
                    return encodeDawState(core);
            },
            state.core);
        if (!native)
            return {{}, std::move(native.diagnostics)};
        require(native.value->size() <= maxStateBytes, "core state exceeds byte limit");
        auto values = state.hostValues;
        for (const auto &slot : slots)
            if (slot.occupied)
                values[slot.slot] = slot.normalizedValue;
        std::string payload;
        payload.reserve(prefixBytes + native.value->size());
        for (float value : values)
            appendU32(payload, std::bit_cast<std::uint32_t>(value));
        appendU32(payload, static_cast<std::uint32_t>(native.value->size()));
        payload += *native.value;
        std::string result{magic};
        result += '\1';
        result += std::holds_alternative<RigPreset>(state.core) ? 'P' : 'D';
        result += sha256(payload);
        result += payload;
        return {std::move(result), {}};
    } catch (const std::exception &error) {
        return failure<std::string>(error);
    }
}
CodecResult<HostState> decodeHostState(std::string_view bytes) {
    try {
        require(bytes.size() >= headerBytes + prefixBytes && bytes.size() <= maximumEnvelopeBytes,
                "invalid host state size");
        require(bytes.substr(0, magic.size()) == magic && bytes[8] == 1 &&
                    (bytes[9] == 'P' || bytes[9] == 'D'),
                "unsupported host codec version or kind");
        const auto payload = bytes.substr(headerBytes);
        // Hash the borrowed bounded payload before parsing counts or copying core data.
        require(bytes.substr(10, 64) == sha256(payload), "host state checksum mismatch");
        const auto coreBytes = readU32(payload, valuesBytes);
        require(coreBytes <= maxStateBytes && coreBytes == payload.size() - prefixBytes,
                "invalid core state length");
        HostValues values;
        for (std::size_t i = 0; i < values.size(); ++i)
            values[i] = std::bit_cast<float>(readU32(payload, i * 4));
        validateValues(values);
        HostState state;
        const auto nativeBytes = payload.substr(prefixBytes);
        bool migrated = false;
        if (bytes[9] == 'P') {
            auto decoded = decodePreset(nativeBytes);
            if (!decoded)
                return {{}, std::move(decoded.diagnostics)};
            migrated = decoded.migrated;
            state.core = std::move(*decoded.value);
        } else {
            auto decoded = decodeDawState(nativeBytes);
            if (!decoded)
                return {{}, std::move(decoded.diagnostics)};
            migrated = decoded.migrated;
            state.core = std::move(*decoded.value);
        }
        const auto &slots = coreSlots(state);
        validateCapacity(slots);
        for (const auto &slot : slots)
            if (slot.occupied) {
                // An older schema's slot positions were converted with the core state; the host
                // values written beside them follow, so the parameter keeps its value. The writer
                // always stores them equal, so for an older file this check is given up rather
                // than redone on the unconverted positions.
                if (migrated)
                    values[slot.slot] = slot.normalizedValue;
                require(values[slot.slot] == slot.normalizedValue,
                        "host value contradicts occupied core slot");
            }
        state.hostValues = values;
        CodecResult<HostState> result{std::move(state), {}};
        result.migrated = migrated;
        return result;
    } catch (const std::exception &error) {
        return failure<HostState>(error);
    }
}
} // namespace bessel::desktop
