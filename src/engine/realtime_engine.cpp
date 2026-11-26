#include "bessel/engine/realtime_engine.hpp"
#include "bessel/engine/detail/spsc_queue.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace bessel {
namespace {
constexpr auto acquire = std::memory_order_acquire;
constexpr auto release = std::memory_order_release;
constexpr auto relaxed = std::memory_order_relaxed;
constexpr auto seq = std::memory_order_seq_cst;
constexpr std::uint32_t noSlot = UINT32_MAX;
enum class Decision { open, attempting, committed, cancelled, superseded, rejected };
RequestOutcome outcome(RequestState s) noexcept {
    switch (s) {
    case RequestState::applied:
    case RequestState::retired:
        return RequestOutcome::applied;
    case RequestState::rejected:
        return RequestOutcome::rejected;
    case RequestState::superseded:
        return RequestOutcome::superseded;
    case RequestState::cancelled:
        return RequestOutcome::cancelled;
    case RequestState::unknown:
        return RequestOutcome::invalidTicket;
    default:
        return RequestOutcome::accepted;
    }
}
void silence(AudioBlockView b) noexcept {
    for (auto *p : b.outputs)
        if (p)
            std::fill_n(p, b.frames, 0.0f);
}
bool sameSpec(ProcessSpec a, ProcessSpec b) noexcept {
    return a.sampleRate == b.sampleRate && a.maxBlockFrames == b.maxBlockFrames &&
           a.maxChannels == b.maxChannels;
}
} // namespace

struct RealtimeEngine::Impl {
    struct Mailbox {
        std::string instance, parameter; // Written once before mailboxCount release.
        std::atomic<std::uint64_t> version{0}, sequence{0};
        std::atomic<float> value{0};
        std::uint64_t lastPosted{}, lastApplied{}; // Control / audio respectively.
    };
    struct Slot {
        bool occupied{}, queued{}, appliedReported{}, preparingInFlight{};
        std::atomic<bool> appliedAck{false};
        PlanTicket ticket;
        RequestInfo info;
        std::unique_ptr<RuntimePlan> plan;
        std::unique_ptr<PreparedControl> controls;
        std::vector<Diagnostic> diagnostics;
        std::atomic<Decision> decision{Decision::open};
        std::atomic<RequestState> state{RequestState::unknown};
        std::atomic<RequestState> terminal{RequestState::unknown};
        std::atomic<std::uint64_t> generation{0};
        std::unique_ptr<Mailbox[]> mailboxes;
        std::unique_ptr<ParameterEvent[]> events;
        std::atomic<std::size_t> mailboxCount{0};
    };
    struct ControlEntry {
        bool occupied{};
        ControlTicket ticket;
        ControlCommand command;
        std::atomic<ControlOutcome> outcome{ControlOutcome::accepted};
        std::atomic<std::uint64_t> generation{0}, revision{0};
    };
    const ProcessSpec spec;
    const RealtimeOptions options;
    mutable realtime::CheckedMutex mutex;
    std::unique_ptr<Slot[]> slots;
    detail::SpscQueue<PlanTicket> commits;
    std::unique_ptr<ControlEntry[]> controlEntries;
    detail::SpscQueue<std::uint32_t> controlQueue;
    std::uint64_t controlSerial{}, lastPostedControlSequence{};
    mutable std::optional<DawState> lastDawState;
    // Intention is requestId<<1 plus a claimed bit. CAS is the commit
    // linearization point; begin's exchange and cancel's per-slot CAS cannot
    // let a newer intention be overwritten by a late completion.
    std::atomic<std::uint64_t> intention{0};
    std::atomic<std::uint32_t> active{noSlot};
    std::atomic<bool> stopped{false};
    bool finished{};
    std::uint64_t nextId{}, nextSerial{}, lastRevision{};
    std::uint32_t audioActive{noSlot}; // Audio only until external callback join.
    std::uint64_t audioGeneration{};
    std::atomic<std::uint64_t> processed{}, sanitized{}, nonfinite{}, invalidEvents{},
        invalidBlocks{};
    // A block's events: the control program's and mailboxes' (a parameter each), the host's,
    // and Modifier ticks (one per grid point for each target). Ticks have room for blocks up to
    // maxBlockFrames (4096 at most); in a longer block the later ticks count as invalid events
    // and the Modifier holds there. The host's events always keep their room.
    static std::size_t eventCapacityFor(const ProcessSpec &s, const RealtimeOptions &o) noexcept {
        const std::size_t ticks = std::min<std::uint32_t>(s.maxBlockFrames, 4096) / modifierInterval + 1;
        return 2 * o.parameterCapacity + o.maxAudioEvents + ticks * ControlLimits{}.maxModifierTargets;
    }
    std::size_t eventCapacity{};
    float inputPeak{}; // Audio thread: the input's peak so far in the current Modifier interval.
    Impl(ProcessSpec s, RealtimeOptions o)
        : spec(s), options(o), commits(o.commitQueueCapacity), controlQueue(o.controlCapacity) {
        eventCapacity = eventCapacityFor(s, o);
        if (!std::isfinite(s.sampleRate) || s.sampleRate < 8000 || s.sampleRate > 384000 ||
            !s.maxBlockFrames || s.maxBlockFrames > 1048576 || !s.maxChannels ||
            s.maxChannels > 8 || !o.repositoryCapacity || o.repositoryCapacity > 65536 ||
            !o.parameterCapacity || o.parameterCapacity > 65536 || o.maxAudioEvents > 65536 ||
            o.controlCapacity > 4096 || o.maxHostEvents > 4096)
            throw std::invalid_argument("invalid immutable realtime engine spec/budget");
        // Bound the product, not only each individual dimension. Include the
        // worst-case owned mailbox addresses (two strings of at most 255 bytes).
        // These dimensions are validated above, so the uint64_t sum cannot wrap.
        constexpr std::uint64_t metadataBudget = 64 * 1024 * 1024;
        const std::uint64_t perSlot =
            sizeof(Slot) + std::uint64_t(o.parameterCapacity) * (sizeof(Mailbox) + 2 * 256) +
            std::uint64_t(eventCapacityFor(s, o)) * sizeof(ParameterEvent);
        if (sizeof(Impl) + std::uint64_t(o.repositoryCapacity) * perSlot +
                std::uint64_t(o.commitQueueCapacity + 1) * sizeof(PlanTicket) +
                std::uint64_t(o.controlCapacity) *
                    (sizeof(ControlEntry) + 3 * 256 + sizeof(std::uint32_t)) >
            metadataBudget)
            throw std::invalid_argument("realtime repository metadata exceeds 64 MiB budget");
        slots = std::make_unique<Slot[]>(o.repositoryCapacity);
        controlEntries = std::make_unique<ControlEntry[]>(o.controlCapacity);
        for (std::size_t i = 0; i < o.repositoryCapacity; ++i) {
            slots[i].mailboxes = std::make_unique<Mailbox[]>(o.parameterCapacity);
            slots[i].events = std::make_unique<ParameterEvent[]>(eventCapacityFor(s, o));
        }
    }
    Slot *find(PlanTicket t) noexcept {
        if (t.slot >= options.repositoryCapacity)
            return nullptr;
        auto &s = slots[t.slot];
        return s.occupied && s.ticket == t ? &s : nullptr;
    }
    std::uint64_t currentGeneration() const noexcept {
        const auto index = active.load(acquire);
        return index == noSlot ? 0 : slots[index].generation.load(acquire);
    }
    void acknowledge(Slot &s, RequestState state) noexcept {
        s.state.store(state, release);
        s.terminal.store(state, release); // Persistent until collected, no ack FIFO.
    }
    void rejectLocked(Slot &s, RequestState state) {
        auto d = state == RequestState::cancelled    ? Decision::cancelled
                 : state == RequestState::superseded ? Decision::superseded
                                                     : Decision::rejected;
        s.decision.store(d, release);
        acknowledge(s, state); // Only before publication, or after callbacks stopped.
    }
    RequestOutcome enqueue(Slot &s) {
        if (stopped.load(acquire)) {
            rejectLocked(s, RequestState::cancelled);
            return RequestOutcome::stopped;
        }
        if (intention.load(seq) != (s.ticket.requestId << 1)) {
            rejectLocked(s, RequestState::superseded);
            return RequestOutcome::superseded;
        }
        // A queued token publishes all immutable metadata/plan/mailbox storage.
        s.state.store(RequestState::commitQueued, release);
        s.queued = true;
        if (!commits.tryPush(s.ticket)) {
            s.queued = false;
            s.state.store(RequestState::ready, release);
            return RequestOutcome::busy;
        }
        return RequestOutcome::accepted;
    }
    RequestReceipt receipt(Slot &s, RequestState state) const {
        return {
            s.ticket,     state, outcome(state), s.info.editRevision, s.generation.load(acquire),
            s.diagnostics};
    }
    ControlPostResult postControlLocked(ControlCommand command) {
        if (stopped.load(acquire))
            return {ControlOutcome::stopped, {}};
        const auto index = active.load(acquire);
        if (index == noSlot || !slots[index].controls ||
            command.generation != slots[index].generation.load(acquire) || !command.sequence ||
            command.sequence <= lastPostedControlSequence || controlSerial == UINT64_MAX ||
            command.id.size() > 255 || command.address.instanceId.size() > 255 ||
            command.address.parameterId.size() > 255 ||
            !slots[index].controls->validateCommand(command))
            return {};
        std::uint32_t free = noSlot;
        for (std::size_t i = 0; i < options.controlCapacity; ++i)
            if (!controlEntries[i].occupied) {
                free = static_cast<std::uint32_t>(i);
                break;
            }
        if (free == noSlot)
            return {ControlOutcome::busy, {}};
        auto &entry = controlEntries[free];
        entry.ticket = {free, ++controlSerial};
        entry.command = std::move(command);
        entry.occupied = true;
        entry.generation.store(0, relaxed);
        entry.revision.store(0, relaxed);
        entry.outcome.store(ControlOutcome::accepted, relaxed);
        if (!controlQueue.tryPush(free)) {
            entry.command = {};
            entry.occupied = false;
            return {ControlOutcome::busy, {}};
        }
        lastPostedControlSequence = entry.command.sequence;
        return {ControlOutcome::accepted, entry.ticket};
    }
    void drainControls() noexcept {
        std::uint32_t index;
        for (std::size_t n = 0; n < options.controlCapacity && controlQueue.tryPop(index); ++n) {
            auto &entry = controlEntries[index];
            auto *controls = audioActive == noSlot ? nullptr : slots[audioActive].controls.get();
            auto result = ControlOutcome::rejected;
            if (controls &&
                (entry.command.generation == audioGeneration ||
                 controls->acceptsPreviousGeneration(entry.command, entry.command.generation)))
                result = controls->apply(entry.command);
            entry.generation.store(audioGeneration, relaxed);
            entry.revision.store(controls ? controls->revision() : 0, relaxed);
            entry.outcome.store(result, release);
        }
    }
    std::optional<DawState> snapshotLocked() const {
        const auto index = active.load(acquire);
        if (index == noSlot)
            return stopped.load(acquire) ? lastDawState : std::nullopt;
        const auto &slot = slots[index];
        if (!slot.controls)
            return std::nullopt;
        auto frame = slot.controls->snapshot();
        if (frame && frame->generation == slot.generation.load(acquire) && frame->generation != 0) {
            auto complete = makeDawState(slot.controls->preset(), *frame);
            if (!lastDawState || complete.applied.generation >= lastDawState->applied.generation)
                lastDawState = std::move(complete);
        }
        return lastDawState;
    }
};
static_assert(std::atomic<float>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

RealtimeEngine::RealtimeEngine(ProcessSpec s, RealtimeOptions o)
    : impl_(std::make_shared<Impl>(s, o)) {}
RealtimeEngine::~RealtimeEngine() {
    requestStop();
    finishShutdownAfterAudioStopped();
}

RequestOutcome
RealtimeEngine::ControlHandle::submitControlled(PlanTicket ticket,
                                                std::unique_ptr<RuntimePlan> plan,
                                                std::unique_ptr<PreparedControl> controls) const {
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    auto *s = p.find(ticket);
    if (!s)
        return RequestOutcome::invalidTicket;
    s->preparingInFlight = false;
    if (s->decision.load(acquire) == Decision::cancelled && !s->queued) {
        p.acknowledge(*s, RequestState::cancelled);
        return RequestOutcome::cancelled;
    }
    const auto terminal = s->terminal.load(acquire);
    if (terminal != RequestState::unknown)
        return outcome(terminal);
    const auto state = s->state.load(acquire);
    if (state == RequestState::applied || state == RequestState::commitQueued)
        return RequestOutcome::tooLate;
    if (p.stopped.load(acquire)) {
        p.rejectLocked(*s, RequestState::cancelled);
        return RequestOutcome::stopped;
    }
    if (p.intention.load(seq) != (ticket.requestId << 1)) {
        p.rejectLocked(*s, RequestState::superseded);
        return RequestOutcome::superseded;
    }
    if (state == RequestState::ready)
        return RequestOutcome::rejected; // Retry retained Ready via submitPrepared(ticket,nullptr).
    if (!plan || !plan->valid() || !sameSpec(plan->processSpec(), p.spec) || !controls ||
        controls->parameterCount() > p.options.parameterCapacity ||
        controls->preset().graph.rigId != s->info.rigId ||
        !plan->matchesDocument(controls->preset().graph) ||
        !plan->matchesParameterCatalog(controls->catalog())) {
        s->diagnostics = {{"controlled_bundle_mismatch", "", "",
                           "control definitions must match the prepared graph/spec/budget"}};
        p.rejectLocked(*s, RequestState::rejected);
        return RequestOutcome::rejected;
    }
    const auto current = p.active.load(acquire);
    auto *previous = current == noSlot ? nullptr : p.slots[current].controls.get();
    if (controls->loadMode() == RigLoadMode::sameRigEdit && !previous) {
        s->diagnostics = {
            {"migration_source_missing", "", "", "same-Rig edit needs an active controlled plan"}};
        p.rejectLocked(*s, RequestState::rejected);
        return RequestOutcome::rejected;
    }
    if (previous) {
        auto diagnostics = controls->prepareTransition(*previous);
        if (!diagnostics.empty()) {
            s->diagnostics = std::move(diagnostics);
            p.rejectLocked(*s, RequestState::rejected);
            return RequestOutcome::rejected;
        }
        // Immutable transition tables describe this exact generation. A newer
        // graph appearing before activation must reject this candidate.
        const auto source = p.slots[current].generation.load(acquire);
        if (s->info.expectedGeneration && *s->info.expectedGeneration != source) {
            p.rejectLocked(*s, RequestState::rejected);
            return RequestOutcome::rejected;
        }
        s->info.expectedGeneration = source;
    }
    s->plan = std::move(plan);
    s->controls = std::move(controls);
    s->state.store(RequestState::ready, release);
    return p.enqueue(*s);
}
ControlPostResult RealtimeEngine::ControlHandle::postControl(ControlCommand command) const {
    std::lock_guard lock(impl_->mutex);
    return impl_->postControlLocked(std::move(command));
}
std::vector<ControlReceipt> RealtimeEngine::ControlHandle::collectControlReceipts() const {
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    std::vector<ControlReceipt> receipts;
    for (std::size_t i = 0; i < p.options.controlCapacity; ++i) {
        auto &e = p.controlEntries[i];
        if (!e.occupied)
            continue;
        const auto result = e.outcome.load(acquire);
        if (result == ControlOutcome::accepted)
            continue;
        receipts.push_back({e.ticket, result, e.command.sequence, e.generation.load(relaxed),
                            e.revision.load(relaxed)});
    }
    // Commit only returned entries, after all allocations have succeeded.
    for (const auto &receipt : receipts) {
        auto &e = p.controlEntries[receipt.ticket.slot];
        e.command = {};
        e.occupied = false;
    }
    return receipts;
}
std::optional<DawState> RealtimeEngine::ControlHandle::readDawState() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->snapshotLocked();
}
RequestOutcome RealtimeEngine::submitControlled(PlanTicket t, std::unique_ptr<RuntimePlan> p,
                                                std::unique_ptr<PreparedControl> c) {
    return control().submitControlled(t, std::move(p), std::move(c));
}
ControlPostResult RealtimeEngine::postControl(ControlCommand c) {
    return control().postControl(std::move(c));
}
std::vector<ControlReceipt> RealtimeEngine::collectControlReceipts() {
    return control().collectControlReceipts();
}
std::optional<DawState> RealtimeEngine::readDawState() const { return control().readDawState(); }

BeginResult RealtimeEngine::ControlHandle::beginRequest(RequestInfo info) const {
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    if (p.stopped.load(acquire))
        return {RequestOutcome::stopped, {}};
    // Exactly one read: audio publishes generations without this mutex, so a
    // second read could already differ. A generation appearing after this read
    // is rejected at the submit/commit boundary as documented.
    const auto applied = p.currentGeneration();
    if (info.expectAppliedGeneration)
        info.expectedGeneration = applied;
    if (info.editRevision <= p.lastRevision || info.rigId.empty() ||
        (info.expectedGeneration && *info.expectedGeneration != applied) ||
        p.nextId >= (UINT64_MAX >> 1) || p.nextSerial == UINT64_MAX)
        return {RequestOutcome::rejected, {}};
    std::uint32_t index = noSlot;
    for (std::size_t i = 0; i < p.options.repositoryCapacity; ++i)
        if (!p.slots[i].occupied) {
            index = static_cast<std::uint32_t>(i);
            break;
        }
    if (index == noSlot)
        return {RequestOutcome::busy, {}};
    auto &s = p.slots[index];
    s.occupied = true;
    s.preparingInFlight = false;
    s.queued = false;
    s.appliedReported = false;
    s.appliedAck.store(false, relaxed);
    s.ticket = {index, ++p.nextSerial, ++p.nextId};
    s.info = std::move(info);
    s.diagnostics.clear();
    s.plan.reset();
    s.controls.reset();
    s.generation.store(0, relaxed);
    s.mailboxCount.store(0, relaxed);
    s.decision.store(Decision::open, relaxed);
    s.terminal.store(RequestState::unknown, relaxed);
    s.state.store(RequestState::preparing, release);
    p.lastRevision = s.info.editRevision;
    p.intention.exchange(s.ticket.requestId << 1, seq);
    return {RequestOutcome::accepted, s.ticket};
}
RequestOutcome RealtimeEngine::ControlHandle::startPreparation(PlanTicket ticket) const {
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    auto *s = p.find(ticket);
    if (!s)
        return RequestOutcome::invalidTicket;
    if (p.stopped.load(acquire))
        return RequestOutcome::stopped;
    if (s->preparingInFlight || s->state.load(acquire) != RequestState::preparing)
        return RequestOutcome::rejected;
    if (p.intention.load(seq) != (ticket.requestId << 1)) {
        p.rejectLocked(*s, RequestState::superseded);
        return RequestOutcome::superseded;
    }
    s->preparingInFlight = true;
    return RequestOutcome::accepted;
}
RequestOutcome
RealtimeEngine::ControlHandle::submitPrepared(PlanTicket t,
                                              std::unique_ptr<RuntimePlan> plan) const {
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    auto *s = p.find(t);
    if (!s)
        return RequestOutcome::invalidTicket;
    s->preparingInFlight = false;
    if (s->decision.load(acquire) == Decision::cancelled && !s->queued) {
        p.acknowledge(*s, RequestState::cancelled);
        return RequestOutcome::cancelled;
    }
    const auto terminal = s->terminal.load(acquire);
    if (terminal != RequestState::unknown)
        return outcome(terminal);
    const auto state = s->state.load(acquire);
    if (state == RequestState::applied || state == RequestState::commitQueued)
        return RequestOutcome::tooLate;
    if (p.stopped.load(acquire)) {
        p.rejectLocked(*s, RequestState::cancelled);
        return RequestOutcome::stopped;
    }
    if (p.intention.load(seq) != (t.requestId << 1)) {
        p.rejectLocked(*s, RequestState::superseded);
        return RequestOutcome::superseded;
    }
    if (state == RequestState::ready) {
        if (plan)
            return RequestOutcome::rejected; // Existing Ready plan retained.
        return p.enqueue(*s);
    }
    if (!plan || !plan->valid() || !sameSpec(plan->processSpec(), p.spec)) {
        s->diagnostics = {
            {"prepared_spec_mismatch", "", "", "prepared plan must match immutable engine spec"}};
        p.rejectLocked(*s, RequestState::rejected);
        return RequestOutcome::rejected;
    }
    s->plan = std::move(plan);
    s->state.store(RequestState::ready, release);
    return p.enqueue(*s);
}
RequestOutcome RealtimeEngine::ControlHandle::reject(PlanTicket t,
                                                     std::vector<Diagnostic> diagnostics) const {
    std::lock_guard lock(impl_->mutex);
    auto *s = impl_->find(t);
    if (!s)
        return RequestOutcome::invalidTicket;
    s->preparingInFlight = false;
    if (s->decision.load(acquire) == Decision::cancelled && !s->queued) {
        impl_->acknowledge(*s, RequestState::cancelled);
        return RequestOutcome::cancelled;
    }
    if (s->state.load(acquire) != RequestState::preparing)
        return outcome(s->state.load(acquire));
    s->diagnostics = std::move(diagnostics);
    const auto state = impl_->intention.load(seq) == (t.requestId << 1) ? RequestState::rejected
                                                                        : RequestState::superseded;
    impl_->rejectLocked(*s, state);
    return outcome(state);
}
RequestOutcome RealtimeEngine::ControlHandle::cancel(PlanTicket t) const {
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    auto *s = p.find(t);
    if (!s)
        return RequestOutcome::invalidTicket;
    auto decision = s->decision.load(acquire);
    // A non-RT caller may wait for a short audio claim already in flight. Audio
    // never waits on control and never retries this operation.
    while (decision == Decision::attempting) {
        std::this_thread::yield();
        decision = s->decision.load(acquire);
    }
    if (decision == Decision::committed || s->generation.load(acquire) != 0)
        return RequestOutcome::tooLate;
    if (decision == Decision::cancelled)
        return RequestOutcome::cancelled;
    if (decision == Decision::superseded)
        return RequestOutcome::superseded;
    if (decision == Decision::rejected)
        return RequestOutcome::rejected;
    if (!s->decision.compare_exchange_strong(decision, Decision::cancelled,
                                             std::memory_order_acq_rel)) {
        while (decision == Decision::attempting) {
            std::this_thread::yield();
            decision = s->decision.load(acquire);
        }
        return decision == Decision::committed    ? RequestOutcome::tooLate
               : decision == Decision::superseded ? RequestOutcome::superseded
               : decision == Decision::rejected   ? RequestOutcome::rejected
                                                  : RequestOutcome::cancelled;
    }
    auto expected = t.requestId << 1;
    p.intention.compare_exchange_strong(expected, 0, seq);
    if (!s->queued) {
        s->state.store(RequestState::cancelled, release);
        if (!s->preparingInFlight)
            p.acknowledge(*s, RequestState::cancelled);
    }
    // Queued tokens retain ownership until consumer's acknowledgement.
    return RequestOutcome::cancelled;
}
RequestReceipt RealtimeEngine::ControlHandle::readRequest(PlanTicket t) const {
    std::lock_guard lock(impl_->mutex);
    auto *s = impl_->find(t);
    if (!s)
        return {t, RequestState::unknown, RequestOutcome::invalidTicket, 0, 0, {}};
    return impl_->receipt(*s, s->state.load(acquire));
}
AppliedSnapshot RealtimeEngine::ControlHandle::readApplied() const {
    std::lock_guard lock(impl_->mutex);
    const auto index = impl_->active.load(acquire);
    if (index == noSlot)
        return {};
    const auto &s = impl_->slots[index];
    return {s.ticket,     s.info.editRevision,     s.generation.load(acquire),
            s.info.rigId, s.plan->latencyFrames(), s.plan->tailFrames()};
}
std::vector<RequestReceipt> RealtimeEngine::ControlHandle::collectRetired() const {
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    std::vector<RequestReceipt> receipts;
    for (std::size_t i = 0; i < p.options.repositoryCapacity; ++i) {
        auto &s = p.slots[i];
        if (!s.occupied)
            continue;
        bool reported = s.appliedReported;
        if (s.appliedAck.load(acquire) && !reported) {
            receipts.push_back(p.receipt(s, RequestState::applied));
            reported = true;
        }
        const auto terminal = s.terminal.load(acquire);
        if (terminal != RequestState::unknown) {
            // terminal acquire also makes any earlier applied generation visible.
            if (s.appliedAck.load(acquire) && !reported) {
                receipts.push_back(p.receipt(s, RequestState::applied));
            }
            receipts.push_back(p.receipt(s, terminal));
        }
    }
    // Receipt construction/copying can throw. Consume no acknowledgement until
    // the complete return value exists. Commit exactly these captured events:
    // audio may publish another terminal acknowledgement between the passes.
    for (const auto &receipt : receipts) {
        auto &s = p.slots[receipt.ticket.slot];
        if (receipt.state == RequestState::applied) {
            s.appliedReported = true;
        } else {
            s.plan.reset();
            s.controls.reset();
            s.occupied = false;
        }
    }
    // Progress Ready plans without requiring an extra callback worker or ticker.
    for (std::size_t i = 0; i < p.options.repositoryCapacity; ++i) {
        auto &s = p.slots[i];
        if (s.occupied && s.state.load(acquire) == RequestState::ready)
            p.enqueue(s);
    }
    return receipts;
}
RequestOutcome RealtimeEngine::ControlHandle::postParameter(std::uint64_t generation,
                                                            std::string_view instance,
                                                            std::string_view parameter, float value,
                                                            std::uint64_t sequence) const {
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    if (p.stopped.load(acquire))
        return RequestOutcome::stopped;
    if (!std::isfinite(value) || !sequence || instance.empty() || parameter.empty() ||
        instance.size() > 255 || parameter.size() > 255)
        return RequestOutcome::rejected;
    const auto index = p.active.load(acquire);
    if (index == noSlot)
        return RequestOutcome::rejected;
    auto &s = p.slots[index];
    if (s.generation.load(acquire) != generation)
        return RequestOutcome::rejected;
    if (s.controls) {
        ControlCommand command;
        command.generation = generation;
        command.sequence = sequence;
        command.address = {std::string(instance), std::string(parameter)};
        command.value = value;
        const auto result = p.postControlLocked(std::move(command)).outcome;
        if (result == ControlOutcome::accepted)
            return RequestOutcome::accepted;
        if (result == ControlOutcome::busy)
            return RequestOutcome::busy;
        if (result == ControlOutcome::stopped)
            return RequestOutcome::stopped;
        return RequestOutcome::rejected;
    }
    const auto count = s.mailboxCount.load(relaxed);
    Impl::Mailbox *mailbox = nullptr;
    for (std::size_t i = 0; i < count; ++i)
        if (s.mailboxes[i].instance == instance && s.mailboxes[i].parameter == parameter) {
            mailbox = &s.mailboxes[i];
            break;
        }
    if (!mailbox) {
        if (count == p.options.parameterCapacity)
            return RequestOutcome::busy;
        mailbox = &s.mailboxes[count];
        mailbox->instance = instance;
        mailbox->parameter = parameter;
        mailbox->version.store(0, seq);
        mailbox->sequence.store(0, seq);
        mailbox->value.store(0, seq);
        mailbox->lastPosted = 0;
        mailbox->lastApplied = 0;
    }
    if (sequence <= mailbox->lastPosted || mailbox->version.load(seq) > UINT64_MAX - 2)
        return RequestOutcome::rejected;
    mailbox->version.fetch_add(1, seq);
    mailbox->value.store(value, seq);
    mailbox->sequence.store(sequence, seq);
    mailbox->version.fetch_add(1, seq);
    mailbox->lastPosted = sequence;
    if (count < p.options.parameterCapacity && mailbox == &s.mailboxes[count])
        s.mailboxCount.store(count + 1, release);
    return RequestOutcome::accepted;
}
ProcessSpec RealtimeEngine::ControlHandle::processSpec() const noexcept { return impl_->spec; }
std::size_t RealtimeEngine::ControlHandle::repositoryCapacity() const noexcept {
    return impl_->options.repositoryCapacity;
}
std::size_t RealtimeEngine::ControlHandle::parameterCapacity() const noexcept {
    return impl_->options.parameterCapacity;
}

BeginResult RealtimeEngine::beginRequest(RequestInfo i) {
    return control().beginRequest(std::move(i));
}
RequestOutcome RealtimeEngine::submitPrepared(PlanTicket t, std::unique_ptr<RuntimePlan> p) {
    return control().submitPrepared(t, std::move(p));
}
RequestOutcome RealtimeEngine::reject(PlanTicket t, std::vector<Diagnostic> d) {
    return control().reject(t, std::move(d));
}
RequestOutcome RealtimeEngine::cancel(PlanTicket t) { return control().cancel(t); }
RequestReceipt RealtimeEngine::readRequest(PlanTicket t) const { return control().readRequest(t); }
AppliedSnapshot RealtimeEngine::readApplied() const { return control().readApplied(); }
std::vector<RequestReceipt> RealtimeEngine::collectRetired() { return control().collectRetired(); }
RequestOutcome RealtimeEngine::postParameter(std::uint64_t g, std::string_view i,
                                             std::string_view p, float v, std::uint64_t s) {
    return control().postParameter(g, i, p, v, s);
}

void RealtimeEngine::process(AudioBlockView block, std::span<const ParameterEvent> events,
                             const ProcessContext &context,
                             std::span<const HostValueEvent> hostValues,
                             std::span<const PhysicalEvent> physical) noexcept {
    realtime::Scope scope;
    auto &p = *impl_;
    if (!block.frames)
        return;
    bool valid =
        block.inputs.size() <= p.spec.maxChannels && block.outputs.size() <= p.spec.maxChannels;
    for (auto *output : block.outputs)
        valid = valid && output;
    if (!valid) {
        silence(block);
        p.invalidBlocks.fetch_add(1, relaxed);
        return;
    }
    if (p.stopped.load(acquire)) {
        silence(block);
        return;
    }
    if (p.audioActive != noSlot && p.slots[p.audioActive].controls)
        p.slots[p.audioActive].controls->beginBlock();
    // Apply accepted old-generation controls before migration reads the latest
    // audio-owned values. Commands racing this drain are handled next block by
    // the explicitly prepared previous-generation compatibility map.
    p.drainControls();
    PlanTicket token;
    for (std::size_t drained = 0;
         drained < p.options.commitQueueCapacity && p.commits.tryPop(token); ++drained) {
        auto &s = p.slots[token.slot]; // Token's repository lease survives until ack.
        auto decision = Decision::open;
        if (!s.decision.compare_exchange_strong(decision, Decision::attempting,
                                                std::memory_order_acq_rel)) {
            p.acknowledge(s, decision == Decision::cancelled ? RequestState::cancelled
                                                             : RequestState::superseded);
            continue;
        }
        auto expected = token.requestId << 1;
        if (!p.intention.compare_exchange_strong(expected, expected | 1, seq)) {
            s.decision.store(Decision::superseded, release);
            p.acknowledge(s, RequestState::superseded);
            continue;
        }
        if (p.stopped.load(acquire)) {
            s.decision.store(Decision::cancelled, release);
            p.acknowledge(s, RequestState::cancelled);
            continue;
        }
        if (s.info.expectedGeneration && *s.info.expectedGeneration != p.audioGeneration) {
            s.decision.store(Decision::rejected, release);
            p.acknowledge(s, RequestState::rejected);
            continue;
        }
        // Claim succeeded. Non-RT cancel must now return tooLate, even before
        // publication. No subsequent intention load can undo this linearization.
        s.decision.store(Decision::committed, release);
        s.generation.store(++p.audioGeneration, release);
        const auto old = p.audioActive;
        if (s.controls)
            s.controls->activate(p.audioGeneration,
                                 old == noSlot ? nullptr : p.slots[old].controls.get());
        p.audioActive = token.slot;
        p.active.store(token.slot, release);
        s.state.store(RequestState::applied, release);
        s.appliedAck.store(true, release);
        if (old != noSlot)
            p.acknowledge(p.slots[old], RequestState::retired);
    }
    EngineStats delta{};
    if (p.audioActive == noSlot) {
        silence(block);
        delta.processedFrames = block.frames;
        delta.invalidEvents = events.size() + hostValues.size() + physical.size();
    } else {
        auto &s = p.slots[p.audioActive];
        std::size_t count = 0;
        if (s.controls) {
            const auto hostCount = std::min(hostValues.size(), p.options.maxHostEvents);
            delta.invalidEvents += hostValues.size() - hostCount;
            for (std::size_t i = 0; i < hostCount; ++i)
                if (s.controls->applyHostValue(hostValues[i]) == HostValueOutcome::rejected)
                    ++delta.invalidEvents;
            const auto physicalCount = std::min(physical.size(), p.options.maxHostEvents);
            delta.invalidEvents += physical.size() - physicalCount;
            for (std::size_t i = 0; i < physicalCount; ++i) {
                const auto &event = physical[i];
                if (event.key == 0 || !std::isfinite(event.position) || event.position < 0 ||
                    event.position > 1)
                    ++delta.invalidEvents;
                else
                    (void)s.controls->applyPhysical(event);
            }
            for (const auto &event : s.controls->takeEvents())
                s.events[count++] = event;
        } else {
            delta.invalidEvents += hostValues.size() + physical.size();
        }
        const auto boxes = s.mailboxCount.load(acquire);
        for (std::size_t i = 0; i < boxes; ++i) {
            auto &m = s.mailboxes[i];
            // All atomic seqlock fields are seq_cst. At most two reads per key;
            // a concurrent update can be deferred to the next block, never torn.
            for (unsigned attempt = 0; attempt < 2; ++attempt) {
                const auto before = m.version.load(seq);
                if (before & 1)
                    continue;
                const auto sequence = m.sequence.load(seq);
                const auto value = m.value.load(seq);
                if (before != m.version.load(seq))
                    continue;
                if (sequence > m.lastApplied) {
                    s.events[count++] = {m.instance, m.parameter, value, 0};
                    m.lastApplied = sequence;
                }
                break;
            }
        }
        const auto audioEvents = std::min(events.size(), p.options.maxAudioEvents);
        delta.invalidEvents += events.size() - audioEvents;
        // Modifier ticks at their grid points, merged with the host's events by offset (the
        // plan takes events in offset order).
        // An envelope follower hears the main input's peak over each interval: channels 0-1 (the
        // side chain and further interface inputs follow them), read before the plan renders,
        // so in-place blocks are still the input; non-finite samples are left out.
        std::uint32_t tick = s.controls && s.controls->hasModifiers() ? s.controls->framesToModifierTick() : block.frames;
        std::uint32_t scanned = 0;
        std::size_t hostLeft = 0;
        const auto scan = [&](std::uint32_t to) noexcept {
            for (std::size_t c = 0; c < std::min<std::size_t>(block.inputs.size(), 2); ++c)
                if (const auto *channel = block.inputs[c])
                    for (auto i = scanned; i < to; ++i)
                        if (const auto v = std::abs(channel[i]); std::isfinite(v)) p.inputPeak = std::max(p.inputPeak, v);
            scanned = to;
        };
        const auto ticksUntil = [&](std::uint32_t until) noexcept {
            for (; tick < until && tick < block.frames; tick += modifierInterval) {
                scan(tick);
                s.controls->tickModifiers(p.spec.sampleRate, context.tempo, p.inputPeak);
                p.inputPeak = 0;
                // Room is kept for the host's events still to come.
                for (const auto &event : s.controls->takeEvents(tick)) {
                    if (count + hostLeft < p.eventCapacity) s.events[count++] = event;
                    else ++delta.invalidEvents;
                }
            }
        };
        std::uint32_t previousOffset = 0;
        for (std::size_t i = 0; i < audioEvents; ++i) {
            hostLeft = audioEvents - i;
            if (!s.controls) {
                s.events[count++] = events[i];
                continue;
            }
            const auto &event = events[i];
            if (event.sampleOffset >= previousOffset) ticksUntil(event.sampleOffset + 1);
            hostLeft = audioEvents - i - 1;
            const bool ordered = event.sampleOffset >= previousOffset;
            previousOffset = std::max(previousOffset, event.sampleOffset);
            ParameterEvent effective;
            if (ordered && event.sampleOffset < block.frames &&
                s.controls->applyParameter(event, effective))
                s.events[count++] = effective;
            else
                ++delta.invalidEvents;
        }
        if (s.controls) {
            ticksUntil(block.frames);
            if (s.controls->hasModifiers()) scan(block.frames);
        }
        s.plan->setTempo(context.tempo);
        s.plan->process(block, {s.events.get(), count}, delta);
        if (s.controls) {
            s.controls->advanceFrames(block.frames);
            s.controls->publish();
        }
    }
    p.processed.fetch_add(delta.processedFrames, relaxed);
    p.sanitized.fetch_add(delta.sanitizedInputSamples, relaxed);
    p.nonfinite.fetch_add(delta.nonFiniteOutputSamples, relaxed);
    p.invalidEvents.fetch_add(delta.invalidEvents, relaxed);
}
AudioAppliedSnapshot RealtimeEngine::audioApplied() const noexcept {
    const auto &p = *impl_;
    if (p.audioActive == noSlot)
        return {};
    const auto &slot = p.slots[p.audioActive];
    return {slot.ticket.requestId, p.audioGeneration, slot.controls ? slot.controls->revision() : 0,
            slot.plan->latencyFrames(), slot.plan->tailFrames()};
}
std::span<const SceneMidiMessage> RealtimeEngine::takeSceneMidi() noexcept {
    auto &p = *impl_;
    if (p.audioActive == noSlot || !p.slots[p.audioActive].controls) return {};
    return p.slots[p.audioActive].controls->takeSceneMidi();
}
std::optional<float> RealtimeEngine::audioHostValue(std::uint32_t slot) const noexcept {
    const auto &p = *impl_;
    if (p.audioActive == noSlot)
        return {};
    const auto &active = p.slots[p.audioActive];
    return active.controls ? active.controls->audioHostValue(slot) : std::nullopt;
}
EngineStats RealtimeEngine::stats() const noexcept {
    return {impl_->processed.load(relaxed), impl_->sanitized.load(relaxed),
            impl_->nonfinite.load(relaxed), impl_->invalidEvents.load(relaxed),
            impl_->invalidBlocks.load(relaxed)};
}
void RealtimeEngine::requestStop() noexcept {
    impl_->stopped.store(true, release);
    impl_->intention.exchange(0, seq);
}
void RealtimeEngine::finishShutdownAfterAudioStopped() {
    requestStop();
    std::lock_guard lock(impl_->mutex);
    auto &p = *impl_;
    if (p.finished)
        return;
    // Snapshot copying is non-RT. Allocation failure must never make destruction
    // throw or prevent reclamation; retain the last complete copied snapshot.
    try {
        p.snapshotLocked();
    } catch (...) {
    }
    // Caller has stopped/joined the consumer. Control may now drain its queue.
    PlanTicket token;
    while (p.commits.tryPop(token)) {
        auto &s = p.slots[token.slot];
        s.decision.store(Decision::cancelled, release);
        p.acknowledge(s, RequestState::cancelled);
    }
    std::uint32_t controlIndex;
    while (p.controlQueue.tryPop(controlIndex)) {
        auto &entry = p.controlEntries[controlIndex];
        entry.generation.store(p.audioGeneration, relaxed);
        entry.revision.store(p.audioActive != noSlot && p.slots[p.audioActive].controls
                                 ? p.slots[p.audioActive].controls->revision()
                                 : 0,
                             relaxed);
        entry.outcome.store(ControlOutcome::stopped, release);
    }
    p.active.store(noSlot, release);
    if (p.audioActive != noSlot) {
        p.acknowledge(p.slots[p.audioActive], RequestState::retired);
        p.audioActive = noSlot;
    }
    for (std::size_t i = 0; i < p.options.repositoryCapacity; ++i) {
        auto &s = p.slots[i];
        if (!s.occupied)
            continue;
        if (s.terminal.load(acquire) == RequestState::unknown)
            p.rejectLocked(s, RequestState::cancelled);
        // It is now safe to reclaim every plan without another audio callback;
        // immutable receipt metadata remains until collectRetired.
        s.plan.reset();
        s.controls.reset();
    }
    p.finished = true;
}
} // namespace bessel
