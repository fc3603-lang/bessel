#include "bessel/modules/effects.hpp"
#include "bessel/modules/retired_models.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "parameter_migration.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <system_error>
#include <tuple>
#include <type_traits>
namespace bessel {
namespace {
struct Invalid : std::runtime_error {
    using runtime_error::runtime_error;
};
void require(bool ok, const char *why) {
    if (!ok)
        throw Invalid(why);
}
Diagnostic diagnostic(std::string code, std::string msg, std::string node = {}) {
    return {std::move(code), std::move(node), {}, std::move(msg)};
}
bool utf8(std::string_view s) {
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = s[i++];
        if (c < 128)
            continue;
        unsigned n;
        std::uint32_t v, min;
        if (c >= 0xc2 && c <= 0xdf) {
            n = 1;
            v = c & 31;
            min = 128;
        } else if (c >= 0xe0 && c <= 0xef) {
            n = 2;
            v = c & 15;
            min = 2048;
        } else if (c >= 0xf0 && c <= 0xf4) {
            n = 3;
            v = c & 7;
            min = 65536;
        } else
            return false;
        if (n > s.size() - i)
            return false;
        while (n--) {
            auto b = static_cast<unsigned char>(s[i++]);
            if ((b & 192) != 128)
                return false;
            v = (v << 6) | (b & 63);
        }
        if (v < min || v > 0x10ffff || (v >= 0xd800 && v <= 0xdfff))
            return false;
    }
    return true;
}
// SHA-256 (FIPS 180-4), unsigned arithmetic and big-endian message words.
class Sha {
    std::array<std::uint32_t, 8> h{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<unsigned char, 64> buf{};
    std::size_t used{};
    std::uint64_t bytes{};
    void block() {
        static constexpr std::uint32_t k[] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
            0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
            0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
            0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
            0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
            0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
            0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
            0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
            0xc67178f2};
        std::array<std::uint32_t, 64> w{};
        for (unsigned i = 0; i < 16; ++i)
            for (unsigned j = 0; j < 4; ++j)
                w[i] = (w[i] << 8) | buf[i * 4 + j];
        for (unsigned i = 16; i < 64; ++i) {
            auto a = w[i - 15], b = w[i - 2];
            w[i] = w[i - 16] + (std::rotr(a, 7) ^ std::rotr(a, 18) ^ (a >> 3)) + w[i - 7] +
                   (std::rotr(b, 17) ^ std::rotr(b, 19) ^ (b >> 10));
        }
        auto a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], z = h[7];
        for (unsigned i = 0; i < 64; ++i) {
            auto t = z + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) +
                     ((e & f) ^ (~e & g)) + k[i] + w[i];
            auto u = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) +
                     ((a & b) ^ (a & c) ^ (b & c));
            z = g;
            g = f;
            f = e;
            e = d + t;
            d = c;
            c = b;
            b = a;
            a = t + u;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += z;
    }

  public:
    void add(std::string_view s) {
        bytes += s.size();
        for (unsigned char c : s) {
            buf[used++] = c;
            if (used == 64) {
                block();
                used = 0;
            }
        }
    }
    std::string finish() {
        auto bits = bytes * 8;
        buf[used++] = 128;
        if (used > 56) {
            while (used < 64)
                buf[used++] = 0;
            block();
            used = 0;
        }
        while (used < 56)
            buf[used++] = 0;
        for (int i = 7; i >= 0; --i)
            buf[used++] = static_cast<unsigned char>(bits >> (i * 8));
        block();
        std::string out;
        for (auto x : h)
            for (int j = 7; j >= 0; --j)
                out += "0123456789abcdef"[(x >> (j * 4)) & 15];
        return out;
    }
};
#define FIELDS(T, ...)                                                                             \
    template <class A, class V>                                                                    \
        requires std::is_same_v<std::remove_const_t<V>, T>                                         \
    void fields(A &a, V &x) {                                                                      \
        a(__VA_ARGS__);                                                                            \
    }
FIELDS(ParameterAddress, x.instanceId, x.parameterId)
FIELDS(ParameterValue, x.address, x.value)
FIELDS(BindingTarget, x.address, x.minimum, x.maximum, x.curveExponent,
       x.linear) // Reader / Writer: linear only from schema 5.
FIELDS(MacroDefinition, x.id, x.targets)
FIELDS(ControlBinding, x.id, x.sourceId, x.target, x.macroId, x.takeover)
FIELDS(ChannelChoice, x.instanceId, x.channel)
FIELDS(SceneMidiMessage, x.kind, x.channel, x.number, x.value)
FIELDS(SceneDefinition, x.id, x.values, x.bindings, x.channels, x.midi) // Reader / Writer: channels, midi from 7.
FIELDS(ChannelSet, x.instanceId, x.channel, x.values)
FIELDS(ModifierDefinition, x.id, x.kind, x.shape, x.rateHz, x.division, x.phaseDegrees, x.attackMs, x.releaseMs,
       x.sensitivityDb, x.steps, x.dampingMs, x.targets)
FIELDS(PerformanceControl, x.address, x.label, x.minimum, x.maximum)
FIELDS(HostSlot, x.slot, x.address, x.normalizedValue, x.occupied, x.targetValid)
FIELDS(StompDefinition, x.id, x.onValues, x.momentary)
FIELDS(ControlDocument, x.baseValues, x.scenes, x.defaultScene, x.macros, x.hostSlots, x.stomps,
       x.bindings, x.channels, x.sceneIgnore, x.sceneRevert,
       x.modifiers, x.sceneMidiResend, x.performance) // Reader: bindings only from schema 4, the rest from 7,
                                                   // performance from 8 (Reader::get below).
FIELDS(ModuleIdentity, x.instanceId, x.typeId, x.algorithmVersion, x.parameterSchemaVersion,
       x.qualityProfile)
FIELDS(AssetReference, x.nodeId, x.path, x.sha256, x.role) // Reader / Writer: role only from schema 6.
FIELDS(NodeSpec, x.instanceId, x.typeId, x.channels, x.interfaceChannel, x.gain, x.mixGains,
       x.delayFrames, x.algorithmLatencyFrames, x.layoutSlot)
FIELDS(Connection, x.sourceId, x.sourcePort, x.destinationId, x.destinationPort, x.kind)
FIELDS(RigDocument, x.rigId, x.nodes, x.connections)
FIELDS(RigPreset, x.schemaVersion, x.graph, x.modules, x.controls, x.assets)
FIELDS(ParameterReadback, x.address, x.baseValue, x.effectiveValue, x.sceneValue, x.source)
FIELDS(BindingReadback, x.bindingId, x.address, x.state, x.anchor, x.lastPosition)
FIELDS(SourceReadback, x.id, x.position, x.connected)
FIELDS(StompReadback, x.id, x.active)
FIELDS(MacroReadback, x.id, x.position, x.hasValue)
FIELDS(ControlState, x.sceneId, x.parameters, x.bindings, x.sources, x.stomps, x.macros)
FIELDS(ControlFrame, x.generation, x.controlRevision, x.lastSequence, x.document, x.state)
FIELDS(DawState, x.schemaVersion, x.committed, x.applied, x.recoveryDraft)
#undef FIELDS
template <class T> constexpr unsigned enumMax() {
    if constexpr (std::is_same_v<T, PortKind>)
        return 1;
    if constexpr (std::is_same_v<T, TakeoverPolicy>)
        return 2;
    if constexpr (std::is_same_v<T, ControlSource>)
        return 4;
    if constexpr (std::is_same_v<T, ModifierKind>)
        return 2;
    if constexpr (std::is_same_v<T, SceneMidiKind>)
        return 1;
    return 4;
}
struct Writer {
    std::string bytes;
    std::size_t items{}, strings{};
    template <class... T> void operator()(const T &...v) { (put(v), ...); }
    void reserve(std::size_t n) {
        require(n <= maxStateBytes - bytes.size(), "byte budget exceeded");
    }
    template <class T>
        requires std::is_integral_v<T>
    void put(T v) {
        reserve(sizeof(T));
        using U = std::make_unsigned_t<T>;
        auto x = static_cast<std::uint64_t>(static_cast<U>(v));
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            bytes += static_cast<char>(x & 255);
            x >>= 8;
        }
    }
    void put(bool v) { put<std::uint8_t>(v ? 1 : 0); }
    void put(float v) {
        require(std::isfinite(v), "nonfinite number");
        put(std::bit_cast<std::uint32_t>(v));
    }
    void put(const std::string &s) {
        require(s.size() <= maxStateStringBytes && utf8(s), "invalid or oversized UTF8 string");
        require(s.size() <= maxStateBytes - strings, "string budget exceeded");
        strings += s.size();
        put(static_cast<std::uint32_t>(s.size()));
        reserve(s.size());
        bytes += s;
    }
    template <class T>
        requires std::is_enum_v<T>
    void put(T v) {
        require(static_cast<unsigned>(v) <= enumMax<T>(), "invalid enum");
        put(static_cast<std::uint32_t>(v));
    }
    template <class T> void put(const std::vector<T> &v) {
        require(v.size() <= maxStateItems - items, "item budget exceeded");
        items += v.size();
        put(static_cast<std::uint32_t>(v.size()));
        for (const auto &x : v)
            put(x);
    }
    template <class T, std::size_t N> void put(const std::array<T, N> &v) {
        for (const auto &x : v)
            put(x);
    }
    template <class T> void put(const std::optional<T> &v) {
        put(v.has_value());
        if (v)
            put(*v);
    }
    template <class T>
        requires(!std::is_arithmetic_v<T> && !std::is_enum_v<T>)
    void put(const T &v) {
        fields(*this, v);
    }
    // Laid out as the preset schema being written has it (see Reader::get).
    std::uint32_t schema{currentPresetSchema};
    void put(const RigPreset &v) {
        put(v.schemaVersion);
        schema = v.schemaVersion;
        (*this)(v.graph, v.modules, v.controls, v.assets);
    }
    void put(const RigDocument &v) {
        (*this)(v.rigId, v.nodes, v.connections);
        if (schema >= 9) (*this)(v.inputRows, v.outputRows);
    }
    void put(const ControlDocument &v) {
        (*this)(v.baseValues, v.scenes, v.defaultScene, v.macros, v.hostSlots, v.stomps);
        if (schema >= 4) put(v.bindings);
        if (schema >= 7) (*this)(v.channels, v.sceneIgnore, v.sceneRevert, v.modifiers, v.sceneMidiResend);
        if (schema >= 8) put(v.performance);
    }
    void put(const SceneDefinition &v) {
        (*this)(v.id, v.values, v.bindings);
        if (schema >= 7) (*this)(v.channels, v.midi);
    }
    void put(const BindingTarget &v) {
        (*this)(v.address, v.minimum, v.maximum, v.curveExponent);
        if (schema >= 5) put(v.linear);
    }
    void put(const AssetReference &v) {
        (*this)(v.nodeId, v.path, v.sha256);
        if (schema >= 6) put(v.role);
    }
};
struct Reader {
    std::string_view bytes;
    std::size_t pos{}, items{}, strings{};
    void need(std::size_t n) { require(n <= bytes.size() - pos, "truncated data"); }
    template <class... T> void operator()(T &...v) { (get(v), ...); }
    template <class T>
        requires std::is_integral_v<T>
    void get(T &v) {
        need(sizeof(T));
        using U = std::make_unsigned_t<T>;
        U x = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i)
            x |= U(static_cast<unsigned char>(bytes[pos++])) << (i * 8);
        v = static_cast<T>(x);
    }
    void get(bool &v) {
        std::uint8_t x;
        get(x);
        require(x <= 1, "invalid bool");
        v = x;
    }
    void get(float &v) {
        std::uint32_t x;
        get(x);
        v = std::bit_cast<float>(x);
        require(std::isfinite(v), "nonfinite number");
    }
    void get(std::string &v) {
        std::uint32_t n;
        get(n);
        require(n <= maxStateStringBytes && n <= maxStateBytes - strings, "string budget exceeded");
        need(n);
        auto s = bytes.substr(pos, n);
        require(utf8(s), "invalid UTF8");
        v.assign(s);
        pos += n;
        strings += n;
    }
    template <class T>
        requires std::is_enum_v<T>
    void get(T &v) {
        std::uint32_t x;
        get(x);
        require(x <= enumMax<T>(), "invalid enum");
        v = static_cast<T>(x);
    }
    template <class T> void get(std::vector<T> &v) {
        std::uint32_t n;
        get(n);
        require(n <= maxStateItems - items, "item budget exceeded");
        need(n);
        items += n;
        v.resize(n);
        for (auto &x : v)
            get(x);
    }
    template <class T, std::size_t N> void get(std::array<T, N> &v) {
        for (auto &x : v)
            get(x);
    }
    template <class T> void get(std::optional<T> &v) {
        bool b;
        get(b);
        if (b) {
            v.emplace();
            get(*v);
        } else
            v.reset();
    }
    template <class T>
        requires(!std::is_arithmetic_v<T> && !std::is_enum_v<T>)
    void get(T &v) {
        fields(*this, v);
    }
    // The schema of the preset being read: a ControlDocument after it (its
    // own, or a DAW state's applied document) has the fields of that schema.
    std::uint32_t schema{currentPresetSchema};
    void get(RigPreset &v) {
        get(v.schemaVersion);
        schema = v.schemaVersion;
        (*this)(v.graph, v.modules, v.controls, v.assets);
    }
    void get(RigDocument &v) {
        (*this)(v.rigId, v.nodes, v.connections);
        if (schema >= 9) (*this)(v.inputRows, v.outputRows);
    }
    void get(ControlDocument &v) {
        (*this)(v.baseValues, v.scenes, v.defaultScene, v.macros, v.hostSlots, v.stomps);
        if (schema >= 4) get(v.bindings);
        if (schema >= 7) (*this)(v.channels, v.sceneIgnore, v.sceneRevert, v.modifiers, v.sceneMidiResend);
        if (schema >= 8) get(v.performance);
    }
    void get(SceneDefinition &v) {
        (*this)(v.id, v.values, v.bindings);
        if (schema >= 7) (*this)(v.channels, v.midi);
    }
    void get(BindingTarget &v) {
        (*this)(v.address, v.minimum, v.maximum, v.curveExponent);
        if (schema >= 5) get(v.linear);
    }
    void get(AssetReference &v) {
        (*this)(v.nodeId, v.path, v.sha256);
        if (schema >= 6) get(v.role);
    }
};
const std::set<std::string> builtin = {
    "utility.input",          "utility.output", "utility.gain",
    "utility.split",          "utility.merge",  "utility.mono_to_stereo",
    "utility.stereo_to_mono", "utility.delay",  "utility.latency", "utility.shunt", "cab.ir", "ir.player", "amp.nam.lstm",
    "amp.nam.wavenet"};
void id(std::set<std::string> &ids, const std::string &s) {
    require(!s.empty() && s.find('\0') == std::string::npos && ids.insert(s).second,
            "empty, null or duplicate ID");
}
void values(const std::vector<ParameterValue> &v) {
    std::set<std::pair<std::string, std::string>> ids;
    for (auto &x : v)
        require(!x.address.instanceId.empty() && !x.address.parameterId.empty() &&
                    ids.emplace(x.address.instanceId, x.address.parameterId).second,
                "invalid or duplicate parameter address");
}
void control(const ControlDocument &c) {
    values(c.baseValues);
    std::set<std::string> scenes, macros, stomps, bindingIds;
    auto binding = [&](const ControlBinding &b) {
        id(bindingIds, b.id);
        require(!b.sourceId.empty(), "empty control source");
    };
    for (auto &s : c.scenes) {
        id(scenes, s.id);
        values(s.values);
        require(s.midi.size() <= maxSceneMidiMessages, "too many Scene MIDI messages");
        for (const auto &m : s.midi)
            require(m.channel >= 1 && m.channel <= 16 && m.number <= 127 && m.value <= 127, "invalid Scene MIDI message");
        for (auto &b : s.bindings)
            binding(b);
        bindingIds.clear();
    }
    require(c.defaultScene.empty() || scenes.contains(c.defaultScene), "missing default scene");
    for (auto &m : c.macros)
        id(macros, m.id);
    for (auto &s : c.stomps) {
        id(stomps, s.id);
        values(s.onValues);
    }
    std::set<std::uint32_t> slots;
    for (auto &s : c.hostSlots) {
        require(slots.insert(s.slot).second && s.normalizedValue >= 0 && s.normalizedValue <= 1,
                "invalid or duplicate host slot");
        if (s.occupied)
            require(!s.address.instanceId.empty() && !s.address.parameterId.empty(),
                    "empty occupied slot address");
    }
    auto target = [](const BindingTarget &t) {
        // Endpoints are directional: reverse pedal/macro mappings are valid.
        // Native parameter limits remain the control compiler's responsibility.
        require(!t.address.instanceId.empty() && !t.address.parameterId.empty() &&
                    std::isfinite(t.minimum) && std::isfinite(t.maximum) &&
                    std::isfinite(t.curveExponent) && t.curveExponent > 0,
                "invalid binding target");
    };
    for (auto &m : c.macros)
        for (auto &t : m.targets)
            target(t);
    std::map<std::string, std::size_t> fanout;
    for (const auto &m : c.macros)
        fanout.emplace(m.id, m.targets.size());
    std::size_t expanded = 0;
    for (auto &s : c.scenes)
        for (auto &b : s.bindings) {
            auto count = b.macroId.empty() ? 1 : fanout[b.macroId];
            require(count <= maxStateItems - expanded, "expanded binding budget exceeded");
            expanded += count;
            if (b.macroId.empty())
                target(b.target);
            else
                require(macros.contains(b.macroId), "missing macro");
        }
    // The Control Map: one parameter, or a macro (schema 7).
    for (auto &b : c.bindings) {
        binding(b);
        if (b.macroId.empty()) {
            require(1 <= maxStateItems - expanded, "expanded binding budget exceeded");
            ++expanded;
            target(b.target);
        } else {
            require(macros.contains(b.macroId), "missing macro");
            const auto count = fanout[b.macroId];
            require(count <= maxStateItems - expanded, "expanded binding budget exceeded");
            expanded += count;
        }
    }
    // Channels: one set per module, 2 to 4 Channels of values of that module; a Scene selects
    // one of them for a module that has them.
    std::map<std::string, std::size_t> channelCounts;
    for (auto &set : c.channels) {
        require(!set.instanceId.empty() && channelCounts.emplace(set.instanceId, set.values.size()).second,
                "invalid or duplicate module Channels");
        require(set.values.size() >= 2 && set.values.size() <= maxModuleChannels && set.channel < set.values.size(),
                "invalid Channel count or selection");
        for (auto &values_ : set.values) {
            values(values_);
            for (auto &v : values_) require(v.address.instanceId == set.instanceId, "a Channel holds its own module's values");
        }
    }
    for (auto &scene : c.scenes) {
        std::set<std::string> chosen;
        for (auto &choice : scene.channels) {
            const auto count = channelCounts.find(choice.instanceId);
            require(count != channelCounts.end() && choice.channel < count->second && chosen.insert(choice.instanceId).second,
                    "invalid Scene Channel choice");
        }
    }
    std::set<std::string> ignored;
    for (auto &instance : c.sceneIgnore)
        require(!instance.empty() && ignored.insert(instance).second, "invalid or duplicate Scene Ignore");
    std::set<std::string> modifiers;
    for (auto &m : c.modifiers) {
        id(modifiers, m.id);
        const bool timed = std::isfinite(m.rateHz) && m.rateHz > 0 && m.rateHz <= 100 && m.division <= 64;
        require(m.shape <= 4 && timed && std::isfinite(m.phaseDegrees) && m.phaseDegrees >= 0 && m.phaseDegrees < 360 &&
                    std::isfinite(m.attackMs) && m.attackMs >= 0 && m.attackMs <= 5000 && std::isfinite(m.releaseMs) &&
                    m.releaseMs >= 0 && m.releaseMs <= 5000 && std::isfinite(m.sensitivityDb) &&
                    std::abs(m.sensitivityDb) <= 48 && std::isfinite(m.dampingMs) && m.dampingMs >= 0 && m.dampingMs <= 5000,
                "invalid Modifier setting");
        require(m.kind != ModifierKind::sequencer || (!m.steps.empty() && m.steps.size() <= 16), "invalid sequencer steps");
        for (const float step : m.steps) require(std::isfinite(step) && step >= 0 && step <= 1, "invalid sequencer step");
        for (auto &t : m.targets) target(t);
    }
    require(c.performance.size() <= maxPerformanceControls, "too many Performance page controls");
    std::set<std::pair<std::string, std::string>> shown;
    for (auto &control : c.performance) {
        require(!control.address.instanceId.empty() && !control.address.parameterId.empty() &&
                    shown.insert({control.address.instanceId, control.address.parameterId}).second,
                "invalid or duplicate Performance page control");
        require(control.label.size() <= maxPerformanceLabel &&
                    std::none_of(control.label.begin(), control.label.end(),
                                 [](char ch) { return static_cast<unsigned char>(ch) < 0x20; }),
                "invalid Performance page label");
        require(std::isfinite(control.minimum) && std::isfinite(control.maximum) && control.minimum <= control.maximum,
                "invalid Performance page range");
    }
}
void semantic(RigPreset &p) {
    require(p.schemaVersion == currentPresetSchema,
            "unsupported preset schema (older ones are converted on decode only)");
    std::set<std::string> nodes;
    std::map<std::string, std::string_view> nodeTypes;
    for (auto &n : p.graph.nodes) {
        id(nodes, n.instanceId);
        nodeTypes.emplace(n.instanceId, n.typeId);
        // Effects are identified by their own catalog, not a second list here.
        require(builtin.contains(n.typeId) || !effectParameters(n.typeId).empty(),
                "unsupported module type");
        require(n.channels == 1 || n.channels == 2, "invalid channels");
    }
    if (p.modules.empty())
        for (auto &n : p.graph.nodes)
            p.modules.push_back({n.instanceId, n.typeId, 1, 1, "standard"});
    require(p.modules.size() == p.graph.nodes.size(), "incomplete version manifest");
    std::set<std::string> mods;
    for (auto &m : p.modules) {
        id(mods, m.instanceId);
        auto n = nodeTypes.find(m.instanceId);
        require(n != nodeTypes.end() && m.typeId == n->second, "manifest identity mismatch");
        require(m.algorithmVersion == 1 && m.parameterSchemaVersion == 1 &&
                    m.qualityProfile == "standard",
                "unsupported sound/parameter/quality version");
    }
    for (const auto *rows : {&p.graph.inputRows, &p.graph.outputRows}) {
        auto sorted = *rows;
        std::sort(sorted.begin(), sorted.end());
        require(sorted == std::array<std::uint8_t, 4>{0, 1, 2, 3}, "interface rows are not one per row");
    }
    for (auto &e : p.graph.connections)
        require(nodes.contains(e.sourceId) && nodes.contains(e.destinationId) &&
                    !e.sourcePort.empty() && !e.destinationPort.empty(),
                "invalid connection address");
    control(p.controls);
    // One file per node and role: the same file may serve both microphones.
    std::set<std::pair<std::string, std::string>> assets;
    for (auto &a : p.assets) {
        require(nodes.contains(a.nodeId) && !a.path.empty() && (a.role.empty() || a.role == assetRoleMicB) &&
                    a.path.find('\0') == std::string::npos && a.sha256.size() == 64 &&
                    std::all_of(
                        a.sha256.begin(), a.sha256.end(),
                        [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }) &&
                    assets.emplace(a.nodeId, a.role).second,
                "invalid asset manifest");
    }
}
void semantic(DawState &d) {
    require(d.schemaVersion == 1, "unsupported DAW schema");
    semantic(d.committed);
    control(d.applied.document);
    if (d.recoveryDraft)
        semantic(*d.recoveryDraft);
    Writer a, b;
    a(d.committed.controls);
    b(d.applied.document);
    require(a.bytes == b.bytes, "DAW committed/applied controls mismatch");
    std::set<std::pair<std::string, std::string>> ids;
    for (auto &p : d.applied.state.parameters)
        require(!p.address.instanceId.empty() && !p.address.parameterId.empty() &&
                    ids.emplace(p.address.instanceId, p.address.parameterId).second,
                "invalid or duplicate applied parameter");
    std::set<std::string> sources, stomps, macros;
    std::set<std::tuple<std::string, std::string, std::string>> bindings;
    for (auto &s : d.applied.state.sources)
        id(sources, s.id);
    for (auto &s : d.applied.state.stomps)
        id(stomps, s.id);
    for (const auto &m : d.applied.state.macros) {
        id(macros, m.id);
        require(std::isfinite(m.position) && m.position >= 0 && m.position <= 1,
                "invalid applied macro position");
    }
    for (auto &b : d.applied.state.bindings) {
        for (const auto *component : {&b.bindingId, &b.address.instanceId, &b.address.parameterId})
            require(!component->empty() && component->find('\0') == std::string::npos,
                    "invalid applied binding identity");
        require(bindings.emplace(b.bindingId, b.address.instanceId, b.address.parameterId).second,
                "duplicate applied binding identity");
    }
}
template <class T> CodecResult<T> failure(const std::exception &e) {
    return {{}, {diagnostic("state.invalid", e.what())}};
}
template <class T> CodecResult<std::string> encode(const T &input, char kind) {
    try {
        Writer pre;
        pre(input);
        T p = input;
        semantic(p);
        Writer w;
        w(p);
        std::string out = "BESSELST";
        out += kind;
        out += '\1';
        out += sha256(w.bytes);
        out += w.bytes;
        require(out.size() <= maxStateBytes, "byte budget exceeded");
        return {std::move(out), {}};
    } catch (const std::exception &e) {
        return failure<std::string>(e);
    }
}
// Bytes as a writer of an older schema laid them out (tests only).
template <class T> CodecResult<std::string> encodeAs(T input, char kind, std::uint32_t schema) {
    try {
        require(schema >= 1 && schema <= currentPresetSchema, "unknown preset schema");
        if (schema < 4) {
            const auto clear = [](ControlDocument &c) {
                require(c.bindings.empty(), "a Control Map needs schema 4");
            };
            if constexpr (std::is_same_v<T, RigPreset>) clear(input.controls);
            else {
                clear(input.committed.controls);
                clear(input.applied.document);
                if (input.recoveryDraft) clear(input.recoveryDraft->controls);
            }
        }
        if (schema < 9) { // IN / OUT rows other than each pair's own need schema 9.
            const auto ownRows = [](const RigPreset &r) {
                constexpr std::array<std::uint8_t, 4> own{0, 1, 2, 3};
                require(r.graph.inputRows == own && r.graph.outputRows == own, "IN / OUT rows need schema 9");
            };
            if constexpr (std::is_same_v<T, RigPreset>) ownRows(input);
            else {
                ownRows(input.committed);
                if (input.recoveryDraft) ownRows(*input.recoveryDraft);
            }
        }
        if (schema < 6) { // A microphone B file cannot be told from the main one before schema 6.
            const auto mainOnly = [](const RigPreset &r) {
                for (const auto &a : r.assets) require(a.role.empty(), "a microphone B file needs schema 6");
            };
            if constexpr (std::is_same_v<T, RigPreset>) mainOnly(input);
            else {
                mainOnly(input.committed);
                if (input.recoveryDraft) mainOnly(*input.recoveryDraft);
            }
        }
        if (schema < 7) { // Channels, Scene Ignore / Revert and Modifiers need schema 7.
            const auto none = [](const ControlDocument &c) {
                bool chosen = false;
                for (const auto &scene : c.scenes) chosen |= !scene.channels.empty();
                bool macroMap = c.sceneMidiResend;
                for (const auto &b : c.bindings) macroMap |= !b.macroId.empty();
                for (const auto &scene : c.scenes) macroMap |= !scene.midi.empty();
                require(c.channels.empty() && !chosen && c.sceneIgnore.empty() && !c.sceneRevert && c.modifiers.empty() &&
                            !macroMap,
                        "Channels, Scene Ignore / Revert, Modifiers, macro Control Map entries and Scene MIDI need schema 7");
            };
            if constexpr (std::is_same_v<T, RigPreset>) none(input.controls);
            else {
                none(input.committed.controls);
                none(input.applied.document);
                if (input.recoveryDraft) none(input.recoveryDraft->controls);
            }
        }
        if (schema < 8) { // The Performance page needs schema 8.
            const auto none = [](const ControlDocument &c) {
                require(c.performance.empty(), "the Performance page needs schema 8");
            };
            if constexpr (std::is_same_v<T, RigPreset>) none(input.controls);
            else {
                none(input.committed.controls);
                none(input.applied.document);
                if (input.recoveryDraft) none(input.recoveryDraft->controls);
            }
        }
        T p = input;
        semantic(p);
        if constexpr (std::is_same_v<T, RigPreset>) p.schemaVersion = schema;
        else {
            p.committed.schemaVersion = schema;
            if (p.recoveryDraft) p.recoveryDraft->schemaVersion = schema;
        }
        Writer w;
        w(p);
        std::string out = "BESSELST";
        out += kind;
        out += '\1';
        out += sha256(w.bytes);
        out += w.bytes;
        return {std::move(out), {}};
    } catch (const std::exception &e) {
        return failure<std::string>(e);
    }
}
// Catalogue models taken out of the catalogue open as the kept model listed for them
// (retired_models.hpp): the node and its manifest entry take that type, every stored value stays.
bool replaceRetiredModels(RigPreset &p) {
    bool replaced = false;
    for (auto &n : p.graph.nodes)
        if (const auto kept = retiredModelReplacement(n.typeId); !kept.empty()) { n.typeId = std::string{kept}; replaced = true; }
    for (auto &m : p.modules)
        if (const auto kept = retiredModelReplacement(m.typeId); !kept.empty()) { m.typeId = std::string{kept}; replaced = true; }
    return replaced;
}
template <class T> CodecResult<T> decode(std::string_view bytes, char kind) {
    try {
        require(bytes.size() <= maxStateBytes && bytes.size() >= 74, "invalid state size");
        require(bytes.substr(0, 8) == "BESSELST" && bytes[8] == kind && bytes[9] == 1,
                "unsupported codec version or kind");
        auto payload = bytes.substr(74);
        require(bytes.substr(10, 64) == sha256(payload), "checksum mismatch");
        Reader r{payload};
        T out;
        r(out);
        require(r.pos == payload.size(), "trailing payload");
        bool migrated;
        if constexpr (std::is_same_v<T, RigPreset>) {
            migrated = migratePreset(out);
            migrated = replaceRetiredModels(out) || migrated;
        } else {
            migrated = migrateDawState(out);
            migrated = replaceRetiredModels(out.committed) || migrated;
            if (out.recoveryDraft) migrated = replaceRetiredModels(*out.recoveryDraft) || migrated;
        }
        semantic(out);
        Writer bounded;
        bounded(out);
        require(bounded.bytes.size() <= maxStateBytes - 74, "byte budget exceeded");
        CodecResult<T> result{std::move(out), {}};
        result.migrated = migrated;
        return result;
    } catch (const std::exception &e) {
        return failure<T>(e);
    }
}
void applyGraph(RigPreset &p, const std::vector<ParameterValue> &values) {
    for (auto &v : values)
        for (auto &n : p.graph.nodes)
            if (n.instanceId == v.address.instanceId && n.typeId == "utility.gain" && v.address.parameterId == "gain")
                n.gain = v.value;
}
} // namespace
std::string sha256(std::string_view v) {
    Sha h;
    h.add(v);
    return h.finish();
}
CodecResult<std::string> encodePreset(const RigPreset &p) { return encode(p, 'P'); }
CodecResult<RigPreset> decodePreset(std::string_view s) { return decode<RigPreset>(s, 'P'); }
CodecResult<std::string> encodeDawState(const DawState &d) { return encode(d, 'D'); }
CodecResult<std::string> encodePresetAsSchema(const RigPreset &p, std::uint32_t schema) {
    return encodeAs(p, 'P', schema);
}
CodecResult<std::string> encodeDawStateAsSchema(const DawState &d, std::uint32_t schema) {
    return encodeAs(d, 'D', schema);
}
CodecResult<DawState> decodeDawState(std::string_view s) { return decode<DawState>(s, 'D'); }
CodecResult<RigPreset> validatePreset(const RigPreset &p) {
    try {
        Writer w;
        w(p);
        auto copy = p;
        semantic(copy);
        Writer bounded;
        bounded(copy);
        require(bounded.bytes.size() <= maxStateBytes - 74, "byte budget exceeded");
        return {std::move(copy), {}};
    } catch (const std::exception &e) {
        return failure<RigPreset>(e);
    }
}
RigPreset makePresetForSave(const RigPreset &p, const ControlFrame &f) {
    auto out = p;
    out.controls = f.document;
    applyGraph(out, out.controls.baseValues);
    return out;
}
RigPreset captureCurrentSound(const RigPreset &p, const ControlFrame &f) {
    auto out = makePresetForSave(p, f);
    for (auto &r : f.state.parameters) {
        auto it = std::find_if(out.controls.baseValues.begin(), out.controls.baseValues.end(),
                               [&](auto &v) { return v.address == r.address; });
        if (it == out.controls.baseValues.end())
            out.controls.baseValues.push_back({r.address, r.effectiveValue});
        else
            it->value = r.effectiveValue;
        for (auto &scene : out.controls.scenes)
            if (scene.id == f.state.sceneId) {
                auto sv = std::find_if(scene.values.begin(), scene.values.end(),
                                       [&](auto &v) { return v.address == r.address; });
                if (sv == scene.values.end())
                    scene.values.push_back({r.address, r.effectiveValue});
                else
                    sv->value = r.effectiveValue;
            }
    }
    applyGraph(out, out.controls.baseValues);
    return out;
}
DawState makeDawState(const RigPreset &p, const ControlFrame &f, std::optional<RigPreset> d) {
    return {1, makePresetForSave(p, f), f, std::move(d)};
}
std::vector<Diagnostic> validateAssets(const RigPreset &p) {
    std::vector<Diagnostic> out;
    for (auto &a : p.assets) {
        std::ifstream f(a.path, std::ios::binary);
        if (!f) {
            out.push_back(diagnostic("asset.missing", "asset is not readable", a.nodeId));
            continue;
        }
        Sha h;
        std::array<char, 16384> buf{};
        while (f) {
            f.read(buf.data(), buf.size());
            h.add({buf.data(), static_cast<std::size_t>(f.gcount())});
        }
        if (!f.eof() || h.finish() != a.sha256)
            out.push_back(
                diagnostic("asset.hash", "asset hash mismatch or read failure", a.nodeId));
    }
    return out;
}
std::vector<Diagnostic> atomicSave(const std::filesystem::path &path, std::string_view bytes,
                                   AtomicSaveOptions options) {
    std::filesystem::path temp;
    std::FILE *file = nullptr;
    try {
        require(bytes.size() <= maxStateBytes, "save byte budget exceeded");
        require(!path.empty() && path.native().find('\0') == std::string::npos,
                "invalid save path");
        // C11 exclusive creation owns exactly this temporary file. Failed
        // collisions are never removed.
        static std::atomic<std::uint64_t> serial{0};
        for (unsigned n = 0; n < 128; ++n) {
            auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
            auto candidate = path;
            if (options.temporaryNonce)
                candidate += ".bessel-tmp-" + std::to_string(*options.temporaryNonce) + "-" +
                             std::to_string(n);
            else
                candidate += ".bessel-tmp-" + std::to_string(tick) + "-" +
                             std::to_string(serial.fetch_add(1));
            file = std::fopen(candidate.c_str(), "wbx");
            if (file) {
                temp = std::move(candidate);
                break;
            }
            if (errno != EEXIST)
                throw Invalid("temporary create failed");
        }
        require(file != nullptr, "temporary name collision budget exhausted");
        auto count =
            options.failure == AtomicSaveFailure::duringWrite ? bytes.size() / 2 : bytes.size();
        require(std::fwrite(bytes.data(), 1, count, file) == count, "temporary write failed");
        require(options.failure != AtomicSaveFailure::duringWrite, "injected write failure");
        auto flush = std::fflush(file);
        auto close = std::fclose(file);
        file = nullptr;
        require(flush == 0 && close == 0, "temporary flush/close failed");
        require(options.failure != AtomicSaveFailure::beforeRename, "injected pre-rename failure");
        if (options.failure == AtomicSaveFailure::rename) {
            std::error_code ec;
            std::filesystem::rename(temp, temp / "invalid-child", ec);
            require(!ec, "injected actual rename failure");
        } else
            std::filesystem::rename(temp, path);
        return {};
    } catch (const std::exception &e) {
        if (file)
            std::fclose(file);
        if (!temp.empty()) {
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
        }
        return {diagnostic("save.failed", e.what())};
    }
}
CodecResult<RigPreset> moveNode(const RigPreset &p, std::string_view id, std::int32_t slot) {
    try {
        auto out = p;
        auto n = std::find_if(out.graph.nodes.begin(), out.graph.nodes.end(),
                              [&](auto &x) { return x.instanceId == id; });
        require(n != out.graph.nodes.end(), "missing node");
        n->layoutSlot = slot;
        return validatePreset(out);
    } catch (const std::exception &e) {
        return failure<RigPreset>(e);
    }
}
CodecResult<RigPreset> copyNode(const RigPreset &p, std::string_view id, std::string newId) {
    try {
        std::set<std::string> reserved;
        for (const auto &n : p.graph.nodes)
            reserved.insert(n.instanceId);
        for (const auto &m : p.modules)
            reserved.insert(m.instanceId);
        for (const auto &a : p.assets)
            reserved.insert(a.nodeId);
        auto addresses = [&](const auto &values) {
            for (const auto &v : values)
                reserved.insert(v.address.instanceId);
        };
        addresses(p.controls.baseValues);
        addresses(p.controls.hostSlots);
        for (const auto &m : p.controls.macros)
            addresses(m.targets);
        for (const auto &s : p.controls.stomps)
            addresses(s.onValues);
        for (const auto &s : p.controls.scenes) {
            addresses(s.values);
            for (const auto &b : s.bindings)
                reserved.insert(b.target.address.instanceId);
        }
        if (newId.empty()) {
            static std::atomic<std::uint64_t> identitySerial{0};
            std::random_device entropy;
            do {
                newId = "node-";
                for (unsigned i = 0; i < 4; ++i)
                    newId += std::to_string(entropy()) + "-";
                newId += std::to_string(identitySerial.fetch_add(1));
            } while (reserved.contains(newId));
        }
        require(!reserved.contains(newId),
                "copy ID collision (including retained orphan references)");
        auto out = p;
        auto n = std::find_if(p.graph.nodes.begin(), p.graph.nodes.end(),
                              [&](auto &x) { return x.instanceId == id; });
        require(n != p.graph.nodes.end(), "missing node");
        auto copy = *n;
        copy.instanceId = newId;
        out.graph.nodes.push_back(copy);
        if (!p.modules.empty()) {
            auto m = std::find_if(p.modules.begin(), p.modules.end(),
                                  [&](auto &x) { return x.instanceId == id; });
            require(m != p.modules.end(), "missing module identity");
            auto mc = *m;
            mc.instanceId = newId;
            out.modules.push_back(mc);
        }
        auto duplicate = [&](auto &dest, const auto &source) {
            for (auto &v : source)
                if (v.address.instanceId == id) {
                    auto v2 = v;
                    v2.address.instanceId = newId;
                    dest.push_back(v2);
                }
        };
        duplicate(out.controls.baseValues, p.controls.baseValues);
        for (std::size_t i = 0; i < p.controls.scenes.size(); ++i)
            duplicate(out.controls.scenes[i].values, p.controls.scenes[i].values);
        for (std::size_t i = 0; i < p.controls.stomps.size(); ++i)
            duplicate(out.controls.stomps[i].onValues, p.controls.stomps[i].onValues);
        for (auto &a : p.assets)
            if (a.nodeId == id) {
                auto a2 = a;
                a2.nodeId = newId;
                out.assets.push_back(a2);
            }
        return validatePreset(out);
    } catch (const std::exception &e) {
        return failure<RigPreset>(e);
    }
}
CodecResult<RigPreset> deleteNode(const RigPreset &p, std::string_view id) {
    try {
        auto out = p;
        auto old = out.graph.nodes.size();
        std::erase_if(out.graph.nodes, [&](auto &x) { return x.instanceId == id; });
        require(old != out.graph.nodes.size(), "missing node");
        std::erase_if(out.modules, [&](auto &x) { return x.instanceId == id; });
        std::erase_if(out.graph.connections,
                      [&](auto &x) { return x.sourceId == id || x.destinationId == id; });
        std::erase_if(out.assets, [&](auto &x) { return x.nodeId == id; });
        auto erase = [&](auto &v) {
            std::erase_if(v, [&](auto &x) { return x.address.instanceId == id; });
        };
        erase(out.controls.baseValues);
        for (auto &s : out.controls.scenes) {
            erase(s.values);
            std::erase_if(s.bindings, [&](auto &b) {
                return b.macroId.empty() && b.target.address.instanceId == id;
            });
        }
        for (auto &m : out.controls.macros)
            erase(m.targets);
        for (auto &s : out.controls.stomps)
            erase(s.onValues);
        return validatePreset(out);
    } catch (const std::exception &e) {
        return failure<RigPreset>(e);
    }
}
RigPreset importPreset(const RigPreset &incoming, const RigPreset &current, bool adopt) {
    auto out = incoming;
    if (!adopt)
        out.controls.hostSlots = current.controls.hostSlots;
    return out;
}
} // namespace bessel
