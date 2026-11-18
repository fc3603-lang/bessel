#include "HostState.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <bit>
#include <limits>

using namespace bessel;
using namespace bessel::desktop;
namespace {
constexpr std::size_t headerSize = 74;
constexpr std::size_t coreOffset = headerSize + hostSlotCount * 4 + 4;
RigPreset preset() {
    RigPreset p;
    p.graph.rigId = "host-state-测试";
    p.graph.nodes = {{"gain", "utility.gain"}};
    p.controls.baseValues = {{{"gain", "gain"}, .4f}};
    p.controls.hostSlots = {{0, {"gain", "gain"}, .25f, true, true},
                            {127, {"gone", "gain"}, .75f, true, false},
                            {7, {}, .1f, false, false}};
    return p;
}
DawState daw() {
    auto p = preset();
    ControlFrame f;
    f.generation = 42;
    f.controlRevision = 9;
    f.lastSequence = 17;
    f.document = p.controls;
    f.state.parameters = {{{"gain", "gain"}, .4f, .5f, {}, ControlSource::host}};
    return makeDawState(p, f, p);
}
HostState configured() {
    HostState s{preset()};
    s.hostValues.fill(.5f);
    s.hostValues[7] = .625f;
    s.hostValues[50] = 0;
    s.hostValues[51] = 1;
    return s;
}
std::string encode(const HostState &s) {
    auto result = encodeHostState(s);
    CHECK(result);
    return *result.value;
}
void u32(std::string &s, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        s[at + i] = static_cast<char>((value >> (i * 8)) & 255);
}
void resign(std::string &s) { s.replace(10, 64, sha256(std::string_view(s).substr(headerSize))); }
std::string envelope(const std::string &native, char kind = 'P') {
    std::string result = "BESSELHS";
    result += '\1';
    result += kind;
    result.append(64, '0');
    for (float value : defaultHostValues()) {
        auto at = result.size();
        result.resize(at + 4);
        u32(result, at, std::bit_cast<std::uint32_t>(value));
    }
    auto at = result.size();
    result.resize(at + 4);
    u32(result, at, static_cast<std::uint32_t>(native.size()));
    result += native;
    resign(result);
    return result;
}
void rejectsUnchanged(std::string bytes, std::string_view expectedMessage = {}) {
    auto original = bytes;
    auto result = decodeHostState(bytes);
    CHECK(!result);
    CHECK(!result.diagnostics.empty());
    if (!expectedMessage.empty())
        CHECK(result.diagnostics.front().message == expectedMessage);
    CHECK(bytes == original);
}
} // namespace

BESSEL_TEST(host_state_identity_defaults_and_capacity, "host_state") {
    CHECK(hostSlotCount == 128);
    for (float value : defaultHostValues())
        CHECK(value == .5f);
    CHECK(hostParameterId(0) == "bessel.host.000");
    CHECK(hostParameterId(9) == "bessel.host.009");
    CHECK(hostParameterId(10) == "bessel.host.010");
    CHECK(hostParameterId(127) == "bessel.host.127");
    CHECK(!hostParameterId(128));
    CHECK(!hostParameterId(std::numeric_limits<std::uint32_t>::max()));
}
BESSEL_TEST(host_state_configured_roundtrip_exact_native_and_canonical_values, "host_state") {
    auto s = configured();
    const auto nativeBefore = encodePreset(std::get<RigPreset>(s.core));
    CHECK(nativeBefore);
    auto originalValues = s.hostValues;
    auto bytes = encode(s);
    CHECK(bytes.substr(0, 8) == "BESSELHS");
    CHECK(bytes[8] == 1);
    CHECK(bytes[9] == 'P');
    CHECK(bytes.substr(10, 64) == sha256(std::string_view(bytes).substr(headerSize)));
    CHECK(bytes.substr(coreOffset) == *nativeBefore.value);
    CHECK(bytes.size() == coreOffset + nativeBefore.value->size());
    CHECK(static_cast<unsigned char>(bytes[headerSize + 2]) == 0x80);
    CHECK(static_cast<unsigned char>(bytes[headerSize + 3]) == 0x3e); // float .25 LE
    auto decoded = decodeHostState(bytes);
    CHECK(decoded);
    CHECK(std::holds_alternative<RigPreset>(decoded.value->core));
    CHECK(decoded.value->hostValues[0] == .25f);
    CHECK(decoded.value->hostValues[127] == .75f);
    CHECK(decoded.value->hostValues[7] == .625f);
    CHECK(decoded.value->hostValues[50] == 0);
    CHECK(decoded.value->hostValues[51] == 1);
    CHECK(encode(*decoded.value) == bytes);
    CHECK(s.hostValues == originalValues);
    CHECK(encodePreset(std::get<RigPreset>(s.core)).value == nativeBefore.value);
}
BESSEL_TEST(host_state_applied_roundtrip_preserves_generation_and_recovery, "host_state") {
    HostState s{daw()};
    auto nativeBefore = encodeDawState(std::get<DawState>(s.core));
    CHECK(nativeBefore);
    auto originalValues = s.hostValues;
    auto bytes = encode(s);
    CHECK(bytes[9] == 'D');
    CHECK(bytes.substr(coreOffset) == *nativeBefore.value);
    auto decoded = decodeHostState(bytes);
    CHECK(decoded);
    CHECK(std::holds_alternative<DawState>(decoded.value->core));
    const auto &d = std::get<DawState>(decoded.value->core);
    CHECK(d.applied.generation == 42);
    CHECK(d.applied.controlRevision == 9);
    CHECK(d.applied.lastSequence == 17);
    CHECK(d.recoveryDraft);
    CHECK(decoded.value->hostValues[127] == .75f);
    CHECK(encode(*decoded.value) == bytes);
    CHECK(s.hostValues == originalValues);
    CHECK(encodeDawState(std::get<DawState>(s.core)).value == nativeBefore.value);
}
BESSEL_TEST(host_state_sticky_invalid_aliases_remain_independent, "host_state") {
    auto s = configured();
    auto &p = std::get<RigPreset>(s.core);
    p.controls.hostSlots.push_back({126, {"gone", "gain"}, .125f, true, false});
    auto bytes = encode(s);
    auto decoded = decodeHostState(bytes);
    CHECK(decoded);
    CHECK(decoded.value->hostValues[126] == .125f);
    CHECK(decoded.value->hostValues[127] == .75f);
    CHECK(std::get<RigPreset>(decoded.value->core).controls.hostSlots.size() == 4);
}
BESSEL_TEST(host_state_invalid_host_floats_reject_even_bound_and_preserve_input, "host_state") {
    for (float invalid :
         {-0.001f, 1.001f, std::numeric_limits<float>::infinity(),
          -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        for (std::size_t slot : {0u, 7u, 127u}) {
            auto s = configured();
            s.hostValues[slot] = invalid;
            auto bits = std::bit_cast<std::uint32_t>(s.hostValues[slot]);
            auto nativeBefore = encodePreset(std::get<RigPreset>(s.core));
            auto result = encodeHostState(s);
            CHECK(!result);
            CHECK(!result.diagnostics.empty());
            CHECK(std::bit_cast<std::uint32_t>(s.hostValues[slot]) == bits);
            CHECK(encodePreset(std::get<RigPreset>(s.core)).value == nativeBefore.value);
            auto bytes = encode(configured());
            u32(bytes, headerSize + slot * 4, bits);
            resign(bytes);
            rejectsUnchanged(bytes);
        }
    }
}
BESSEL_TEST(host_state_adapter_capacity_rejects_occupied_and_unoccupied_core_slots, "host_state") {
    for (bool occupied : {false, true}) {
        auto p = preset();
        p.controls.hostSlots = {{128, {"gain", "gain"}, .5f, occupied, false}};
        CHECK(encodePreset(p)); // Native codec has a different capacity contract.
        auto nativeBefore = encodePreset(p).value;
        CHECK(!encodeHostState(HostState{p}));
        CHECK(encodePreset(p).value == nativeBefore);
        rejectsUnchanged(envelope(*nativeBefore), "core host slot exceeds adapter capacity");
        auto d = daw();
        d.committed.controls = p.controls;
        d.applied.document = p.controls;
        auto nativeDaw = encodeDawState(d);
        CHECK(nativeDaw);
        CHECK(!encodeHostState(HostState{d}));
        rejectsUnchanged(envelope(*nativeDaw.value, 'D'),
                         "core host slot exceeds adapter capacity");
    }
}
BESSEL_TEST(host_state_rechecksummed_bound_value_contradictions_reject, "host_state") {
    for (const auto &state : {configured(), HostState{daw()}}) {
        for (std::size_t slot : {0u, 127u}) {
            auto bytes = encode(state);
            u32(bytes, headerSize + slot * 4, std::bit_cast<std::uint32_t>(.5f));
            resign(bytes);
            rejectsUnchanged(bytes, "host value contradicts occupied core slot");
        }
    }
}
BESSEL_TEST(host_state_envelope_header_integrity_truncation_and_trailing_reject, "host_state") {
    auto bytes = encode(configured());
    for (std::size_t at : {0u, 7u, 8u, 9u, 10u, 73u, 75u, 590u}) {
        auto bad = bytes;
        bad[at] ^= 0x40;
        rejectsUnchanged(bad);
    }
    auto uppercaseHash = bytes;
    uppercaseHash.replace(10, 64, std::string(64, 'A'));
    rejectsUnchanged(uppercaseHash);
    for (std::size_t count : {0u, 8u, 74u, 589u})
        rejectsUnchanged(bytes.substr(0, count));
    rejectsUnchanged(bytes.substr(0, bytes.size() - 1));
    auto trailing = bytes + 'x';
    resign(trailing);
    rejectsUnchanged(trailing);
    rejectsUnchanged(*encodePreset(preset()).value);
}
BESSEL_TEST(host_state_core_length_and_envelope_size_bounds_reject, "host_state") {
    auto bytes = encode(configured());
    for (auto count :
         {0u, 1u, static_cast<unsigned>(maxStateBytes + 1), std::numeric_limits<unsigned>::max()}) {
        auto bad = bytes;
        u32(bad, coreOffset - 4, count);
        resign(bad);
        rejectsUnchanged(bad);
    }
    auto tooLarge = std::string(coreOffset + maxStateBytes + 1, 'x');
    rejectsUnchanged(tooLarge);
}
BESSEL_TEST(host_state_native_schema_utf8_duplicates_and_daw_coherence_reject, "host_state") {
    for (unsigned badKind = 0; badKind < 4; ++badKind) {
        auto p = preset();
        if (badKind == 0)
            p.schemaVersion = currentPresetSchema + 1;
        if (badKind == 1)
            p.graph.rigId = "\xff";
        if (badKind == 2)
            p.graph.nodes.push_back(p.graph.nodes.front());
        if (badKind == 3)
            p.controls.hostSlots.push_back(p.controls.hostSlots.front());
        CHECK(!encodeHostState(HostState{p}));
    }
    auto d = daw();
    d.applied.document.hostSlots[0].normalizedValue = .1f;
    CHECK(!encodeHostState(HostState{d}));
    CHECK(d.applied.document.hostSlots[0].normalizedValue == .1f);
    auto s = configured();
    std::get<RigPreset>(s.core).controls.macros.resize(maxStateItems + 1);
    CHECK(!encodeHostState(s));
}
BESSEL_TEST(host_state_rechecksummed_native_version_schema_and_count_reject, "host_state") {
    auto native = *encodePreset(preset()).value;
    for (auto at : {9u, 74u}) {
        auto bad = native;
        bad[at] = at == 9 ? 2 : static_cast<char>(currentPresetSchema + 1); // a future schema
        if (at == 74)
            resign(bad);
        rejectsUnchanged(envelope(bad),
                         at == 9 ? "unsupported codec version or kind"
                                 : "unsupported preset schema (older ones are converted on decode only)");
    }
    auto badCount = native;
    u32(badCount, 82 + preset().graph.rigId.size(), 0xffffffff);
    resign(badCount);
    rejectsUnchanged(envelope(badCount), "item budget exceeded");
    auto wrongKind = encode(configured());
    wrongKind[9] = 'D';
    rejectsUnchanged(wrongKind);
}
BESSEL_TEST(host_state_invalid_checksum_and_length_do_not_allocate_core_payload, "host_state") {
    auto bytes = encode(configured());
    bytes.append(100000, 'x');
    struct AllocationLimit {
        AllocationLimit() { bessel::test::rejectAllocationsAtOrAbove = 4096; }
        ~AllocationLimit() { bessel::test::rejectAllocationsAtOrAbove = 0; }
    } limit;
    auto checksumFailure = decodeHostState(bytes);
    CHECK(!checksumFailure);
    CHECK(checksumFailure.diagnostics.front().message == "host state checksum mismatch");
    resign(bytes);
    auto lengthFailure = decodeHostState(bytes);
    CHECK(!lengthFailure);
    CHECK(lengthFailure.diagnostics.front().message == "invalid core state length");
}
