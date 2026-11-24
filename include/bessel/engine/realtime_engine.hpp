#pragma once

#include "bessel/engine/engine.hpp"
#include "bessel/domain/control_document.hpp"

#include <cstddef>
#include <memory>
#include <optional>

namespace bessel {
class PreparedControl;

struct RealtimeOptions {
    // Preallocated slot/event/mailbox storage plus worst-case owned mailbox
    // addresses must fit the engine's 64 MiB metadata budget. DSP plan memory
    // remains separately bounded by compileRig's DeviceProfile.
    std::size_t repositoryCapacity{8};
    std::size_t commitQueueCapacity{4};
    std::size_t parameterCapacity{64};
    std::size_t maxAudioEvents{256};
    std::size_t controlCapacity{64};
    std::size_t maxHostEvents{256}; // At most 4096; zero disables Host Slot values.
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
    // Resolve expectedGeneration to the generation applied at the moment of
    // acceptance, inside beginRequest's own critical section. A caller that reads
    // readApplied first and passes the value races the audio commit in between.
    bool expectAppliedGeneration{};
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

struct AudioAppliedSnapshot {
    std::uint64_t requestId{}, generation{}, controlRevision{};
    std::uint32_t latencyFrames{}, tailFrames{};
};

// One audio thread calls process and audioApplied, never concurrently with itself.
// Other control methods are non-RT and share one control mutex. The constructor's spec and
// budgets are immutable. Controlled full-Rig requests choose explicit replacement,
// same-Rig migration or DAW restoration policies; graph-only M1/M2 paths remain.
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
        RequestOutcome submitControlled(PlanTicket, std::unique_ptr<RuntimePlan>,
                                        std::unique_ptr<PreparedControl>) const;
        RequestOutcome reject(PlanTicket, std::vector<Diagnostic>) const;
        RequestOutcome cancel(PlanTicket) const;
        RequestReceipt readRequest(PlanTicket) const;
        AppliedSnapshot readApplied() const;
        std::vector<RequestReceipt> collectRetired() const;
        RequestOutcome postParameter(std::uint64_t generation, std::string_view instanceId,
                                     std::string_view parameterId, float value,
                                     std::uint64_t sequence) const;
        ProcessSpec processSpec() const noexcept;
        ControlPostResult postControl(ControlCommand) const;
        std::vector<ControlReceipt> collectControlReceipts() const;
        std::optional<DawState> readDawState() const;
        std::size_t repositoryCapacity() const noexcept;
        std::size_t parameterCapacity() const noexcept;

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
    RequestOutcome submitControlled(PlanTicket, std::unique_ptr<RuntimePlan>,
                                    std::unique_ptr<PreparedControl>);
    RequestOutcome reject(PlanTicket, std::vector<Diagnostic>);
    RequestOutcome cancel(PlanTicket);
    RequestReceipt readRequest(PlanTicket) const;
    AppliedSnapshot readApplied() const;
    std::vector<RequestReceipt> collectRetired();
    // Owns command strings. Sequence must increase across accepted controls on
    // this engine, including graph changes. Accepted work occupies capacity until
    // its terminal receipt is collected; only process decides applied/rejected.
    ControlPostResult postControl(ControlCommand);
    std::vector<ControlReceipt> collectControlReceipts();
    std::optional<DawState> readDawState() const;
    // Graph-only path: owned mailbox addresses, per generation/target monotonic sequence. Same
    // target coalesces to latest; distinct targets beyond capacity return busy.
    // Values apply at block boundaries; strings need only outlive this call.
    // Existing audio-thread events remain sample-offset precise, bounded by
    // maxAudioEvents, and address the active plan of that process call.
    // Controlled plans route postParameter through the bounded manual-control
    // transaction path above, including its global sequence and receipt rules.
    RequestOutcome postParameter(std::uint64_t generation, std::string_view instanceId,
                                 std::string_view parameterId, float value, std::uint64_t sequence);
    // Host values apply after graph commit/migration, before effective events.
    // Zero, invalid and stopped blocks consume no values; rejected/excess values
    // count as invalidEvents, while an unbound slot is a non-error no-op.
    // Physical (MIDI CC) positions apply next, in order, at the block start:
    // at most maxHostEvents of them; one no source has is a no-op, and an
    // invalid or excess one counts as an invalid event.
    void process(AudioBlockView, std::span<const ParameterEvent> = {}, const ProcessContext & = {},
                 std::span<const HostValueEvent> = {},
                 std::span<const PhysicalEvent> physical = {}) noexcept;
    // ONLY the same audio thread as process may read this POD snapshot. Never
    // call from non-RT control code: use readApplied/readDawState there instead.
    // Metadata remains readable after requestStop until finishShutdown, which
    // requires joined callbacks; no audio-thread access is allowed after finish.
    [[nodiscard]] AudioAppliedSnapshot audioApplied() const noexcept;
    [[nodiscard]] std::optional<float> audioHostValue(std::uint32_t slot) const noexcept;
    // Audio owner, after process: the MIDI messages of the Scene entered in it (Scene MIDI),
    // once; valid until the next process.
    [[nodiscard]] std::span<const SceneMidiMessage> takeSceneMidi() noexcept;
    EngineStats stats() const noexcept; // Independent atomic counters, no M1 refs.
    void requestStop() noexcept;
    void finishShutdownAfterAudioStopped();

  private:
    std::shared_ptr<Impl> impl_;
};
} // namespace bessel
