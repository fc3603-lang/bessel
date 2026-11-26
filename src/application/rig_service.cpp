#include "bessel/application/rig_service.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "bessel/assets/prepared_assets.hpp"
#include <algorithm>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace bessel {
namespace {
// Copies of an injected task share this reservation. Destroying the last copy
// without invoking it must not strand an accepted request in Preparing.
struct PendingTask {
    RealtimeEngine::ControlHandle control;
    PlanTicket ticket;
    std::atomic<bool> started{false};
    PendingTask(RealtimeEngine::ControlHandle handle, PlanTicket value)
        : control(std::move(handle)), ticket(value) {}
    ~PendingTask() {
        if (!started.load(std::memory_order_relaxed))
            control.cancel(ticket);
    }
};
// Installed immediately after pinning. Even failure to allocate a diagnostic
// must release the compiler lease on this non-audio thread.
struct PreparationCompletion {
    RealtimeEngine::ControlHandle control;
    PlanTicket ticket;
    bool completed{};
    ~PreparationCompletion() {
        if (!completed)
            control.reject(ticket, {});
    }
};
} // namespace
struct RigService::State {
    realtime::CheckedMutex mutex;
    bool closed{};
    RealtimeEngine::ControlHandle control;
    std::vector<PlanTicket> tickets; // One record per repository slot, never grows.
    std::vector<std::shared_ptr<const RigPreset>> drafts;
    explicit State(RealtimeEngine::ControlHandle handle)
        : control(std::move(handle)), tickets(control.repositoryCapacity()),
          drafts(control.repositoryCapacity()) {}
};
struct RigService::Worker {
    std::mutex mutex;
    std::condition_variable ready;
    struct Work {
        PlanTicket ticket;
        Task task;
    };
    std::deque<Work> queue;
    RealtimeEngine::ControlHandle control;
    const std::size_t capacity;
    bool stopping{};
    std::thread thread;
    explicit Worker(RealtimeEngine::ControlHandle handle)
        : control(std::move(handle)), capacity(control.repositoryCapacity()),
          thread([this] { run(); }) {}
    ~Worker() { stop(); }
    void post(PlanTicket ticket, Task task) {
        {
            std::lock_guard lock(mutex);
            for (auto it = queue.begin(); it != queue.end();) {
                if (control.readRequest(it->ticket).state != RequestState::preparing)
                    it = queue.erase(it);
                else
                    ++it;
            }
            if (stopping || queue.size() >= capacity)
                throw std::runtime_error("compiler queue is full or closed");
            queue.push_back({ticket, std::move(task)});
        }
        ready.notify_one();
    }
    void run() noexcept {
        for (;;) {
            Task task;
            {
                std::unique_lock lock(mutex);
                ready.wait(lock, [this] { return stopping || !queue.empty(); });
                if (stopping)
                    return;
                task = std::move(queue.front().task);
                queue.pop_front();
            }
            // The task's completion guard releases its lease even when reporting
            // an exception cannot allocate. Keep serving later requests.
            try {
                task();
            } catch (...) {
            }
        }
    }
    void stop() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
            queue.clear();
        }
        ready.notify_all();
        if (thread.joinable())
            thread.join();
    }
};
RigService::RigService(RealtimeEngine &engine, Executor executor)
    : state_(std::make_shared<State>(engine.control())), executor_(std::move(executor)) {
    if (!executor_) {
        worker_ = std::make_unique<Worker>(state_->control);
    }
}
RigService::~RigService() { close(); }
BeginResult RigService::beginPreset(RigPreset preset, DeviceProfile profile, std::uint64_t revision,
                                    RigLoadMode mode, std::optional<ControlFrame> restore,
                                    bool adopt) {
    auto document = std::make_shared<const RigPreset>(std::move(preset));
    BeginResult result;
    {
        std::lock_guard lock(state_->mutex);
        if (state_->closed)
            return {RequestOutcome::stopped, {}};
        // The engine pins the applied generation while accepting. Reading it here
        // first let audio apply a queued edit in between and reject this one.
        result = state_->control.beginRequest(
            {revision, {}, document->graph.rigId, mode == RigLoadMode::sameRigEdit});
        if (result.outcome != RequestOutcome::accepted)
            return result;
        state_->tickets[result.ticket.slot] = result.ticket;
        state_->drafts[result.ticket.slot] = document;
    }
    auto state = state_;
    const auto ticket = result.ticket;
    try {
        auto reservation = std::make_shared<PendingTask>(state->control, ticket);
        Task task = [state, ticket, reservation, document, profile, mode,
                     restore = std::move(restore), adopt, extend = extend_] {
            reservation->started.store(true, std::memory_order_relaxed);
            {
                std::lock_guard lock(state->mutex);
                if (state->closed || state->tickets[ticket.slot] != ticket ||
                    state->control.readRequest(ticket).state != RequestState::preparing)
                    return;
                if (state->control.startPreparation(ticket) != RequestOutcome::accepted)
                    return;
            }
            PreparationCompletion completion{state->control, ticket};
            CompileResult compiled;
            ControlCompileResult controlled;
            std::vector<Diagnostic> diagnostics;
            try {
                auto validated = validatePreset(*document);
                if (!validated)
                    diagnostics = std::move(validated.diagnostics);
                else {
                    {
                        compiled = compilePreset(*validated.value, profile,
                                                 state->control.processSpec(), extend);
                        if (!compiled)
                            diagnostics = std::move(compiled.diagnostics);
                        else {
                            ControlLimits limits;
                            limits.maxParameters = static_cast<std::uint32_t>(
                                std::min<std::size_t>(512, state->control.parameterCapacity()));
                            controlled =
                                compileControl(*validated.value, compiled.plan->parameterCatalog(),
                                               limits, mode, restore, adopt);
                            if (!controlled)
                                diagnostics = std::move(controlled.diagnostics);
                        }
                    }
                }
            } catch (const std::exception &error) {
                diagnostics.push_back({"preset_prepare_exception", "", "", error.what()});
            } catch (...) {
                diagnostics.push_back(
                    {"preset_prepare_exception", "", "", "unknown prepare exception"});
            }
            std::lock_guard lock(state->mutex);
            if (state->closed || state->tickets[ticket.slot] != ticket) {
                state->control.reject(ticket, {});
                completion.completed = true;
                return;
            }
            if (compiled && controlled && diagnostics.empty())
                state->control.submitControlled(ticket, std::move(compiled.plan),
                                                std::move(controlled.control));
            else
                state->control.reject(ticket, std::move(diagnostics));
            completion.completed = true;
        };
        if (worker_)
            worker_->post(ticket, std::move(task));
        else
            executor_(std::move(task));
    } catch (...) {
        std::lock_guard lock(state_->mutex);
        const auto cancelled = state_->control.cancel(ticket);
        result.outcome =
            cancelled == RequestOutcome::tooLate ? RequestOutcome::accepted : cancelled;
    }
    return result;
}
BeginResult RigService::beginRestore(DawState state, DeviceProfile profile,
                                     std::uint64_t revision) {
    // The typed entry point gets the same structural/version checks as bytes.
    // Callers retain codec diagnostics/original bytes before passing ownership.
    if (!encodeDawState(state))
        return {RequestOutcome::rejected, {}};
    return beginPreset(std::move(state.committed), profile, revision, RigLoadMode::restoreDaw,
                       std::move(state.applied));
}
std::optional<RigPreset> RigService::readDraft(PlanTicket ticket) const {
    std::lock_guard lock(state_->mutex);
    if (ticket.slot >= state_->tickets.size() || state_->tickets[ticket.slot] != ticket ||
        !state_->drafts[ticket.slot])
        return {};
    return *state_->drafts[ticket.slot];
}
BeginResult RigService::beginRequest(RigDocument document, DeviceProfile profile,
                                     std::uint64_t revision,
                                     std::optional<std::uint64_t> expected) {
    return beginRequest(std::move(document), profile, makeBuiltinRegistry(), revision, expected);
}
BeginResult RigService::beginRequest(RigDocument document, DeviceProfile profile,
                                     ModuleRegistry registry, std::uint64_t revision,
                                     std::optional<std::uint64_t> expected) {
    BeginResult result;
    {
        std::lock_guard lock(state_->mutex);
        if (state_->closed)
            return {RequestOutcome::stopped, {}};
        result = state_->control.beginRequest({revision, expected, document.rigId});
        if (result.outcome != RequestOutcome::accepted)
            return result;
        state_->tickets[result.ticket.slot] = result.ticket;
        state_->drafts[result.ticket.slot].reset();
    }
    auto state = state_;
    const auto ticket = result.ticket;
    try {
        auto reservation = std::make_shared<PendingTask>(state->control, ticket);
        Task task = [state, ticket, reservation, document = std::move(document), profile,
                     registry = std::move(registry)] {
            reservation->started.store(true, std::memory_order_relaxed);
            {
                std::lock_guard lock(state->mutex);
                if (state->closed || state->tickets[ticket.slot] != ticket ||
                    state->control.readRequest(ticket).state != RequestState::preparing)
                    return;
                if (state->control.startPreparation(ticket) != RequestOutcome::accepted)
                    return;
            }
            PreparationCompletion completion{state->control, ticket};
            CompileResult compiled;
            try {
                compiled = compileRig(document, profile, state->control.processSpec(), registry);
            } catch (const std::exception &error) {
                compiled.diagnostics.push_back({"compiler_exception", "", "", error.what()});
            } catch (...) {
                compiled.diagnostics.push_back(
                    {"compiler_exception", "", "", "unknown compiler exception"});
            }
            std::lock_guard lock(state->mutex);
            if (state->closed || state->tickets[ticket.slot] != ticket) {
                state->control.reject(ticket, {});
                return; // Release the cancelled compiler lease.
            }
            if (compiled)
                state->control.submitPrepared(ticket, std::move(compiled.plan));
            else
                state->control.reject(ticket, std::move(compiled.diagnostics));
            completion.completed = true;
        };
        if (worker_)
            worker_->post(ticket, std::move(task));
        else
            executor_(std::move(task));
    } catch (...) {
        std::lock_guard lock(state_->mutex);
        // An executor may have started its task before throwing. Cancellation
        // preserves an in-flight compiler lease; it must not be forcibly rejected
        // and recycled here. No diagnostic allocation is required for cleanup.
        const auto cancelled = state_->control.cancel(ticket);
        result.outcome =
            cancelled == RequestOutcome::tooLate ? RequestOutcome::accepted : cancelled;
    }
    return result;
}
RequestOutcome RigService::cancel(PlanTicket ticket) {
    std::lock_guard lock(state_->mutex);
    return state_->control.cancel(ticket);
}
RequestReceipt RigService::readRequest(PlanTicket ticket) const {
    std::lock_guard lock(state_->mutex);
    return state_->control.readRequest(ticket);
}
void RigService::close() {
    {
        std::lock_guard lock(state_->mutex);
        if (!state_->closed) {
            state_->closed = true;
            for (auto ticket : state_->tickets)
                if (ticket)
                    state_->control.cancel(ticket);
        }
    }
    if (worker_)
        worker_->stop(); // Join outside the completion mutex.
}
} // namespace bessel
