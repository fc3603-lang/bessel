#pragma once

#include "bessel/domain/control_document.hpp"
#include "bessel/engine/engine.hpp"

namespace bessel {
struct ControlLimits {
    std::uint32_t maxParameters{64}, maxScenes{8}, maxHostSlots{128}, maxBindings{128};
    std::uint32_t maxSources{128}, maxMacros{128}, maxStomps{64};
    std::size_t maxMetadataBytes{4 * 1024 * 1024};
};

// Linear physical-unit mapping; discrete definitions accept integral values only.
[[nodiscard]] std::optional<float> normalizeParameter(const ParameterDefinition &, float) noexcept;
[[nodiscard]] std::optional<float> denormalizeParameter(const ParameterDefinition &,
                                                        float) noexcept;
[[nodiscard]] std::vector<ParameterSpec> makeBuiltinCatalog(const RigPreset &);

enum class HostValueOutcome { applied, unbound, rejected };

class PreparedControl {
  public:
    struct Impl;
    explicit PreparedControl(std::unique_ptr<Impl>);
    ~PreparedControl();
    PreparedControl(const PreparedControl &) = delete;
    PreparedControl &operator=(const PreparedControl &) = delete;
    // Non-RT. Caller keeps previous alive through activation. No mutable audio
    // state is read while preparing this immutable migration map.
    [[nodiscard]] std::vector<Diagnostic> prepareTransition(const PreparedControl &previous);
    void activate(std::uint64_t generation, const PreparedControl *previous) noexcept;
    void beginBlock() noexcept;
    // Audio-owned, bounded value update; preserves command sequence and receipts.
    // An unoccupied slot is a no-op; a stale occupied identity keeps its value.
    [[nodiscard]] HostValueOutcome applyHostValue(HostValueEvent) noexcept;
    // Audio-owned: a physical source's new position (0..1), for every source
    // with this MIDI CC key. False when no source has it or it is invalid.
    [[nodiscard]] bool applyPhysical(PhysicalEvent) noexcept;
    // Audio owner only. Occupied invalid slots retain their remembered value.
    [[nodiscard]] std::optional<float> audioHostValue(std::uint32_t slot) const noexcept;
    [[nodiscard]] bool validateCommand(const ControlCommand &) const noexcept;
    [[nodiscard]] ControlOutcome apply(const ControlCommand &) noexcept;
    [[nodiscard]] bool acceptsPreviousGeneration(const ControlCommand &,
                                                 std::uint64_t oldGeneration) const noexcept;
    [[nodiscard]] std::span<const ParameterEvent> takeEvents(std::uint32_t offset = 0) noexcept;
    [[nodiscard]] bool applyParameter(const ParameterEvent &, ParameterEvent &effective) noexcept;
    void publish() noexcept;
    [[nodiscard]] std::optional<ControlFrame> snapshot() const;
    [[nodiscard]] std::uint64_t generation() const noexcept;
    [[nodiscard]] std::uint64_t revision() const noexcept;
    [[nodiscard]] std::uint64_t lastSequence() const noexcept;
    [[nodiscard]] std::size_t parameterCount() const noexcept;
    [[nodiscard]] const RigPreset &preset() const noexcept;
    [[nodiscard]] std::span<const ParameterSpec> catalog() const noexcept;
    [[nodiscard]] RigLoadMode loadMode() const noexcept;

  private:
    std::unique_ptr<Impl> impl_;
};
struct ControlCompileResult {
    std::unique_ptr<PreparedControl> control;
    std::vector<Diagnostic> diagnostics;
    explicit operator bool() const noexcept { return control != nullptr && diagnostics.empty(); }
};
[[nodiscard]] ControlCompileResult
compileControl(const RigPreset &, const std::vector<ParameterSpec> &, ControlLimits = {},
               RigLoadMode = RigLoadMode::replaceRig,
               std::optional<ControlFrame> restore = std::nullopt, bool adoptHostBindings = false);
} // namespace bessel
