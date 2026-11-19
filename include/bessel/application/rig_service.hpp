#pragma once

#include "bessel/assets/prepared_assets.hpp"
#include "bessel/engine/realtime_engine.hpp"

#include <functional>
#include <memory>

namespace bessel {

// Processor-scoped compiler lifetime, independent of any UI. Default owns one
// joining worker. An injected executor receives inert-after-close owned tasks;
// it must return promptly and eventually run or destroy each task. No task owns
// a raw engine/service pointer. Compiler factories must themselves capture safe
// values: ModuleRegistry is copied into each request's immutable payload.
// Task construction/dispatch failure cancels the reserved request without
// allocating a diagnostic. A task already running retains its slot until done.
class RigService {
  public:
    using Task = std::function<void()>;
    using Executor = std::function<void(Task)>;
    explicit RigService(RealtimeEngine &, Executor = {});
    // Applied to the registry of every preset this service compiles (set before requests).
    void setRegistryExtension(RegistryExtension extend) { extend_ = std::move(extend); }
    ~RigService();
    RigService(const RigService &) = delete;
    RigService &operator=(const RigService &) = delete;
    BeginResult beginRequest(RigDocument, DeviceProfile, std::uint64_t editRevision,
                             std::optional<std::uint64_t> expectedGeneration = {});
    BeginResult beginRequest(RigDocument, DeviceProfile, ModuleRegistry, std::uint64_t editRevision,
                             std::optional<std::uint64_t> expectedGeneration = {});
    RequestOutcome cancel(PlanTicket);
    BeginResult beginPreset(RigPreset, DeviceProfile, std::uint64_t editRevision,
                            RigLoadMode = RigLoadMode::replaceRig,
                            std::optional<ControlFrame> restore = std::nullopt,
                            bool adoptPresetHostBindings = false);
    BeginResult beginRestore(DawState, DeviceProfile, std::uint64_t editRevision);
    std::optional<RigPreset> readDraft(PlanTicket) const;
    RequestReceipt readRequest(PlanTicket) const;
    // Cancels this service's outstanding requests, keeps separately owned active
    // audio running. Serializes with completion, so no publication after return.
    // Calls/destruction must not race calls on the same C++ RigService object.
    void close();

  private:
    struct State;
    struct Worker;
    std::shared_ptr<State> state_;
    std::unique_ptr<Worker> worker_;
    Executor executor_;
    RegistryExtension extend_;
};
} // namespace bessel
