#pragma once

#include "bessel/domain/rig_document.hpp"
#include "bessel/domain/parameter.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <array>
#include <span>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace bessel {

struct ProcessSpec {
    double sampleRate{48'000.0};
    std::uint32_t maxBlockFrames{128};
    std::uint32_t maxChannels{8};
};

// Caller owns planar buffers for the entire call. Exact in-place aliasing is
// supported (including channel permutations); partial/offset overlaps are not.
// Missing/null input channels are silence. Output pointers must be non-null.
struct AudioBlockView {
    std::span<const float *const> inputs;
    std::span<float *const> outputs;
    std::uint32_t frames{};
};

struct ProcessContext {
    std::uint64_t samplePosition{};
    double tempo{120.0};
    bool playing{true};
};

// M1: immediate physical gain events. M3 adds smoothing/ownership/versioning.
// Events must be sorted by offset and inside [0, frames). Zero-frame calls do
// not consume events. The referenced strings must outlive this call.
struct ParameterEvent {
    std::string_view instanceId;
    std::string_view parameterId;
    float value{};
    std::uint32_t sampleOffset{};
    std::uint32_t rampFrames{}; // Zero preserves the immediate M1 event contract.
};

// Updates an already mapped stable Host Slot at the current block boundary.
// No binding, string ownership or control transaction is performed.
struct HostValueEvent {
    std::uint32_t slot{};
    float normalizedValue{};
};
// A physical control source moving, from the audio thread: key is the
// source's midiCcKey (control_document.hpp), position 0..1 (a CC value / 127).
struct PhysicalEvent {
    std::uint32_t key{};
    float position{};
};

struct EngineStats {
    std::uint64_t processedFrames{};
    std::uint64_t sanitizedInputSamples{};
    std::uint64_t nonFiniteOutputSamples{};
    std::uint64_t invalidEvents{};
    std::uint64_t invalidBlocks{};
};

struct PortDescriptor {
    std::string id;
    std::uint32_t channels{1};
    PortKind kind{PortKind::audio};
};

struct ConstAudioPort {
    std::span<const float *const> channels;
};
struct AudioPort {
    std::span<float *const> channels;
};

struct ModuleDescriptor {
    std::vector<PortDescriptor> inputs;
    std::vector<PortDescriptor> outputs;
    std::uint32_t latencyFrames{};
    std::uint32_t tailFrames{};
    std::uint32_t warmupFrames{};
    bool interfaceInput{false};
    bool interfaceOutput{false};
    std::uint32_t algorithmVersion{1}, parameterSchemaVersion{1};
    std::vector<ParameterDefinition> parameters;
};

class Processor {
  public:
    virtual ~Processor() = default;
    virtual void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                         std::uint32_t frames) noexcept = 0;
    virtual void reset() noexcept = 0;
    virtual bool setParameter(std::string_view, float) noexcept { return false; }
    virtual bool setParameterSmooth(std::string_view id, float value, std::uint32_t) noexcept {
        return setParameter(id, value);
    }
    // Host tempo in beats per minute, on the audio thread before the first
    // block and whenever it changes. A module wrapping another forwards it.
    virtual void setTempo(double) noexcept {}
};

// Internal buses (Send / Return, 34): four, A-D, made for each plan that has a module using
// them and handed to those modules once, when the plan is compiled. A return hears what its
// send wrote internalBusDelayFrames earlier: such a plan renders in chunks of at most that
// many frames, so the delay is the same whatever blocks the host sends, and whichever of the
// two runs first.
inline constexpr std::uint32_t internalBusDelayFrames = 64;
struct InternalBuses {
    static constexpr std::uint32_t slots = 2 * internalBusDelayFrames;
    struct Bus {
        std::array<float, 2 * slots> value{};
        std::array<std::uint64_t, slots> stamp{}; // The frame a slot holds (+1; 0: none).
    };
    std::array<Bus, 4> buses{};
    // Adds a frame for time `at` (a send writes internalBusDelayFrames ahead of its own time).
    void add(std::size_t bus, std::uint64_t at, float left, float right) noexcept {
        auto &b = buses[bus];
        const auto slot = static_cast<std::size_t>(at % slots);
        if (b.stamp[slot] != at + 1) { b.stamp[slot] = at + 1; b.value[2 * slot] = 0; b.value[2 * slot + 1] = 0; }
        b.value[2 * slot] += left;
        b.value[2 * slot + 1] += right;
    }
    // The frame for time `at`, or silence when no send wrote one.
    std::pair<float, float> at(std::size_t bus, std::uint64_t at) const noexcept {
        const auto &b = buses[bus];
        const auto slot = static_cast<std::size_t>(at % slots);
        if (b.stamp[slot] != at + 1) return {0.f, 0.f};
        return {b.value[2 * slot], b.value[2 * slot + 1]};
    }
};
// A processor that uses the internal buses (besides Processor).
class InternalBusUser {
  public:
    virtual ~InternalBusUser() = default;
    virtual void attachBuses(InternalBuses &) noexcept = 0;
};

struct ModuleDefinition {
    ModuleDescriptor descriptor;
    std::unique_ptr<Processor> processor;
};

using ModuleFactory = std::function<ModuleDefinition(const NodeSpec &, const ProcessSpec &)>;

using ModuleStateEstimator = std::function<std::uint64_t(const NodeSpec &, const ProcessSpec &)>;

class ModuleRegistry {
  public:
    void add(std::string typeId, ModuleFactory factory, ModuleStateEstimator estimator = {});
    [[nodiscard]] std::uint64_t stateSamples(const NodeSpec &, const ProcessSpec &) const;
    [[nodiscard]] ModuleDefinition create(const NodeSpec &, const ProcessSpec &) const;

  private:
    // Shared between copies (the built-in registry is made once and handed out as copies; with
    // the catalogue models it has over a thousand types); copied when a copy adds to it.
    struct Tables {
        std::map<std::string, ModuleFactory, std::less<>> factories;
        std::map<std::string, ModuleStateEstimator, std::less<>> estimators;
    };
    std::shared_ptr<Tables> tables_{std::make_shared<Tables>()};
};

// utility.input/output/gain/split/merge/mono_to_stereo/stereo_to_mono/delay/latency.
// Test nonlinear processors are injected from tests/support, not built-ins.
[[nodiscard]] ModuleRegistry makeBuiltinRegistry();
// Live parameters of utility.merge: the level of each of the two paths it sums
// (-2..2: 1 is unity, 0 mutes the path, a negative level inverts its polarity).
// Their starting values are the node's mixGains.
inline constexpr float mergeLevelMaximum = 2.f;
[[nodiscard]] std::vector<ParameterDefinition> mergeParameters();

struct Diagnostic {
    std::string code;
    std::string nodeId;
    std::string portId;
    std::string message;
};

class RuntimePlan {
  public:
    struct Impl;
    explicit RuntimePlan(std::unique_ptr<Impl>);
    ~RuntimePlan();
    RuntimePlan(RuntimePlan &&) noexcept;
    RuntimePlan &operator=(RuntimePlan &&) noexcept;
    RuntimePlan(const RuntimePlan &) = delete;
    RuntimePlan &operator=(const RuntimePlan &) = delete;
    [[nodiscard]] bool valid() const noexcept; // False after moving out its payload.
    [[nodiscard]] bool matchesDocument(const RigDocument &) const noexcept;
    [[nodiscard]] std::vector<ParameterSpec> parameterCatalog() const; // Non-RT owning copy.
    [[nodiscard]] bool matchesParameterCatalog(std::span<const ParameterSpec>) const noexcept;
    [[nodiscard]] ProcessSpec processSpec() const noexcept;
    [[nodiscard]] std::uint32_t latencyFrames() const noexcept;
    [[nodiscard]] std::uint32_t tailFrames() const noexcept;
    void setTempo(double beatsPerMinute) noexcept; // Audio thread; cheap when unchanged.
    void reset() noexcept;

  private:
    std::unique_ptr<Impl> impl_;
    friend class Engine;
    friend class RealtimeEngine;
    void process(AudioBlockView, std::span<const ParameterEvent>, EngineStats &) noexcept;
};

struct CompileResult {
    std::unique_ptr<RuntimePlan> plan;
    std::vector<Diagnostic> diagnostics;
    explicit operator bool() const noexcept { return plan != nullptr && diagnostics.empty(); }
};

[[nodiscard]] CompileResult compileRig(const RigDocument &, const DeviceProfile &,
                                       const ProcessSpec &, const ModuleRegistry &);
[[nodiscard]] CompileResult compileRig(const RigDocument &, const DeviceProfile &,
                                       const ProcessSpec &);

class Engine {
  public:
    // Non-realtime only. prepare resets the plan/history/stats; an invalid spec
    // throws std::invalid_argument before changing a valid engine.
    void prepare(const ProcessSpec &);
    // M0/M1 synchronous offline load; never call concurrently with process.
    // Failed compile preserves the existing plan and DSP state. M2 will add
    // asynchronous publication/retirement rather than pretending this is safe.
    [[nodiscard]] std::vector<Diagnostic> loadRig(const RigDocument &, const DeviceProfile &,
                                                  const ModuleRegistry &);
    [[nodiscard]] std::vector<Diagnostic> loadRig(const RigDocument &, const DeviceProfile &);
    void process(AudioBlockView, std::span<const ParameterEvent> = {},
                 const ProcessContext & = {}) noexcept;
    void reset() noexcept;
    [[nodiscard]] const EngineStats &stats() const noexcept { return stats_; }
    [[nodiscard]] std::uint32_t latencyFrames() const noexcept;
    [[nodiscard]] std::uint32_t tailFrames() const noexcept;

  private:
    ProcessSpec spec_{};
    bool prepared_{false};
    std::unique_ptr<RuntimePlan> plan_;
    EngineStats stats_{};
};

} // namespace bessel
