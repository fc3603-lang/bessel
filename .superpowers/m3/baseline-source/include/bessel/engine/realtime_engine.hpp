#pragma once

#include "bessel/engine/engine.hpp"

#include <cstddef>
#include <memory>
#include <optional>

namespace bessel {

struct RealtimeOptions {
    // Preallocated slot/event/mailbox storage plus worst-case owned mailbox
    // addresses must fit the engine's 64 MiB metadata budget. DSP plan memory
    // remains separately bounded by compileRig's DeviceProfile.
    std::size_t repositoryCapacity{8};
    std::size_t commitQueueCapacity{4};
    std::size_t parameterCapacity{64};
    std::size_t maxAudioEvents{256};
};
struct PlanTicket {
    std::uint32_t slot{UINT32_MAX};
    std::uint64_t serial{};
    std::uint64_t requestId{};
    friend bool operator==(const PlanTicket &, const PlanTicket &) = default;
    explicit operator bool() const noexcept { return serial != 0; }
};
struct RequestInfo {
    std::uint64_t editRevision{}; // Strictly increasing across accepted full-Rig requests.
    std::optional<std::uint64_t> expectedGeneration;
    std::string rigId;
};
enum class RequestState {
    unknown,
    preparing,
    ready,
    commitQueued,
    applied,
    retired,
    rejected,
    superseded,
    cancelled
};
enum class RequestOutcome {
    accepted,
    applied,
    rejected,
    superseded,
    cancelled,
    busy,
    tooLate,
    stopped,
    invalidTicket
};
struct BeginResult {
    RequestOutcome outcome{RequestOutcome::rejected};
    PlanTicket ticket;
};
struct RequestReceipt {
    PlanTicket ticket;
    RequestState state{RequestState::unknown};
    RequestOutcome outcome{RequestOutcome::invalidTicket};
    std::uint64_t editRevision{}, generation{};
    std::vector<Diagnostic> diagnostics;
};
struct AppliedSnapshot {
    PlanTicket ticket;
    std::uint64_t editRevision{}, generation{};
    std::string rigId;
    std::uint32_t latencyFrames{}, tailFrames{};
};

// One audio thread calls process, never concurrently with itself. All other
// methods are non-RT and share one control mutex. The constructor's spec and
// budgets are immutable. Full Rig replacement starts from document values;
// same-Rig control migration/Scene/ownership is deferred to M3.
//
// beginRequest reserves a repository slot BEFORE any compilation. A successful
// begin supersedes every older intention, including already queued plans.
// submitPrepared takes ownership on every outcome; accepted means queued only.
// Queue busy retains the plan in Ready. Retry with submitPrepared(ticket,nullptr)
// or call collectRetired, which also scans Ready slots once to retry publication.
// Audio atomically claims the latest request at a valid nonzero block boundary.
// A begin linearized before that claim prevents the older request from applying;
// a later begin may follow an already claimed request. cancel succeeds only
// before that claim; queued cancellation retains its plan until audio ack.
//
// Stop: requestStop may race process. The owner MUST stop/join external callbacks
// before finishShutdownAfterAudioStopped or destruction. No method can race the
// destruction of the same C++ object. finish drains without another callback.
class RealtimeEngine {
    struct Impl;

  public:
    // A non-RT control handle may outlive the engine: new work returns stopped;
    // existing receipts can still be read/collected and preparations completed.
    // This lets processor-scoped compiler jobs finish safely after service close.
    class ControlHandle {
      public:
        BeginResult beginRequest(RequestInfo) const;
        // Pin a reserved ticket immediately before concurrent compilation. Always
        // finish with submitPrepared or reject, including after cancellation.
        RequestOutcome startPreparation(PlanTicket) const;
        RequestOutcome submitPrepared(PlanTicket, std::unique_ptr<RuntimePlan>) const;
        RequestOutcome reject(PlanTicket, std::vector<Diagnostic>) const;
        RequestOutcome cancel(PlanTicket) const;
        RequestReceipt readRequest(PlanTicket) const;
        AppliedSnapshot readApplied() const;
        std::vector<RequestReceipt> collectRetired() const;
        RequestOutcome postParameter(std::uint64_t generation, std::string_view instanceId,
                                     std::string_view parameterId, float value,
                                     std::uint64_t sequence) const;
        ProcessSpec processSpec() const noexcept;
        std::size_t repositoryCapacity() const noexcept;

      private:
        explicit ControlHandle(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}
        std::shared_ptr<Impl> impl_;
        friend class RealtimeEngine;
    };
    explicit RealtimeEngine(ProcessSpec = {}, RealtimeOptions = {});
    ~RealtimeEngine();
    RealtimeEngine(const RealtimeEngine &) = delete;
    RealtimeEngine &operator=(const RealtimeEngine &) = delete;
    ControlHandle control() const { return ControlHandle{impl_}; }
    BeginResult beginRequest(RequestInfo);
    RequestOutcome submitPrepared(PlanTicket, std::unique_ptr<RuntimePlan>);
    RequestOutcome reject(PlanTicket, std::vector<Diagnostic>);
    RequestOutcome cancel(PlanTicket);
    RequestReceipt readRequest(PlanTicket) const;
    AppliedSnapshot readApplied() const;
    std::vector<RequestReceipt> collectRetired();
    // Owned mailbox addresses, per generation/target monotonic sequence. Same
    // target coalesces to latest; distinct targets beyond capacity return busy.
    // Values apply at block boundaries; strings need only outlive this call.
    // Existing audio-thread events remain sample-offset precise, bounded by
    // maxAudioEvents, and address the active plan of that process call.
    RequestOutcome postParameter(std::uint64_t generation, std::string_view instanceId,
                                 std::string_view parameterId, float value, std::uint64_t sequence);
    void process(AudioBlockView, std::span<const ParameterEvent> = {},
                 const ProcessContext & = {}) noexcept;
    EngineStats stats() const noexcept; // Independent atomic counters, no M1 refs.
    void requestStop() noexcept;
    void finishShutdownAfterAudioStopped();

  private:
    std::shared_ptr<Impl> impl_;
};
} // namespace bessel
