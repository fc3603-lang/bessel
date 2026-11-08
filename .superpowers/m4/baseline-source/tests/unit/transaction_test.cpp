#include "bessel/engine/realtime_engine.hpp"
#include "support/allocation_probe.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "support/test_modules.hpp"
#include <array>
#include <limits>
using namespace bessel;
using namespace bessel::test;
namespace {
RigDocument gainRig(float value = 1) {
    auto rig = identity();
    rig.rigId = "gain-rig";
    auto g = node("g", "gain");
    g.gain = value;
    rig.nodes.insert(rig.nodes.begin() + 1, g);
    rig.connections = {wire("i", "g"), wire("g", "o")};
    return rig;
}
std::unique_ptr<RuntimePlan> plan(float gain = 1, ProcessSpec spec = {}) {
    auto c = compileRig(gainRig(gain), {}, spec);
    CHECK(c);
    return std::move(c.plan);
}
float block(RealtimeEngine &e, std::span<const ParameterEvent> events = {}) {
    const std::array<float, 4> in{1, 2, 3, 4};
    std::array<float, 4> out{};
    const float *ins[] = {in.data()};
    float *outs[] = {out.data()};
    e.process({ins, outs, 4}, events);
    return out[0];
}
BeginResult begin(RealtimeEngine &e, std::uint64_t revision) {
    auto r = e.beginRequest({revision, {}, "gain-rig"});
    CHECK(r.outcome == RequestOutcome::accepted);
    return r;
}
void submit(RealtimeEngine &e, PlanTicket t, float value = 1) {
    CHECK(e.submitPrepared(t, plan(value)) == RequestOutcome::accepted);
}
} // namespace
BESSEL_TEST(transaction_accepted_is_not_applied_and_zero_invalid_blocks_do_not_commit,
            "transaction") {
    RealtimeEngine e;
    auto a = begin(e, 1);
    CHECK(e.readRequest(a.ticket).state == RequestState::preparing);
    submit(e, a.ticket, .5f);
    CHECK(e.readRequest(a.ticket).state == RequestState::commitQueued);
    CHECK(e.readApplied().generation == 0);
    e.process({{}, {}, 0});
    CHECK(e.readApplied().generation == 0);
    float *invalid[] = {nullptr};
    e.process({{}, invalid, 4});
    CHECK(e.readApplied().generation == 0);
    CHECK(e.stats().invalidBlocks == 1);
    CHECK_NEAR(block(e), .5f, 1e-6);
    CHECK(e.readApplied().generation == 1);
    CHECK(e.cancel(a.ticket) == RequestOutcome::tooLate);
}
BESSEL_TEST(transaction_slow_late_and_already_queued_old_intentions_cannot_apply, "transaction") {
    RealtimeEngine e;
    auto a = begin(e, 1);
    submit(e, a.ticket, .1f);
    auto b = begin(e, 2);
    submit(e, b.ticket, .8f);
    CHECK_NEAR(block(e), .8f, 1e-6);
    CHECK(e.readApplied().ticket == b.ticket);
    CHECK(e.readApplied().generation == 1);
    CHECK(e.readRequest(a.ticket).outcome == RequestOutcome::superseded);
    auto c = begin(e, 3);
    auto d = begin(e, 4);
    submit(e, d.ticket, .4f);
    CHECK(e.submitPrepared(c.ticket, plan(.2f)) == RequestOutcome::superseded);
    CHECK_NEAR(block(e), .4f, 1e-6);
    CHECK(e.readApplied().generation == 2);
}
BESSEL_TEST(transaction_retirement_reports_applied_and_retired_once_without_collection_gap,
            "transaction") {
    RealtimeEngine e;
    auto a = begin(e, 1);
    submit(e, a.ticket, .2f);
    CHECK_NEAR(block(e), .2f, 1e-6);
    auto b = begin(e, 2);
    submit(e, b.ticket, .6f);
    block(e);
    const auto receipts = e.collectRetired();
    unsigned applied = 0, retired = 0;
    for (auto &r : receipts)
        if (r.ticket == a.ticket) {
            applied += r.state == RequestState::applied;
            retired += r.state == RequestState::retired;
            CHECK(r.generation == 1);
        }
    CHECK(applied == 1);
    CHECK(retired == 1);
    CHECK(e.collectRetired().empty());
    CHECK(e.cancel(a.ticket) == RequestOutcome::invalidTicket);
}
BESSEL_TEST(transaction_queue_repository_capacity_duplicate_cancel_and_ticket_aba, "transaction") {
    RealtimeEngine e({}, {2, 1, 2, 4});
    auto a = begin(e, 1);
    submit(e, a.ticket);
    auto b = begin(e, 2);
    CHECK(e.submitPrepared(b.ticket, plan(.7f)) == RequestOutcome::busy);
    CHECK(e.readRequest(b.ticket).state == RequestState::ready);
    CHECK(e.submitPrepared(b.ticket, plan()) == RequestOutcome::rejected);
    CHECK(e.beginRequest({3, {}, "x"}).outcome == RequestOutcome::busy);
    CHECK(e.cancel(a.ticket) == RequestOutcome::cancelled);
    CHECK(e.cancel(a.ticket) == RequestOutcome::cancelled);
    CHECK(e.beginRequest({3, {}, "x"}).outcome == RequestOutcome::busy);
    block(e);
    e.collectRetired();
    auto c = begin(e, 3);
    CHECK(c.ticket.serial != a.ticket.serial);
    CHECK(e.submitPrepared(a.ticket, plan()) == RequestOutcome::invalidTicket);
    CHECK(e.cancel(b.ticket) == RequestOutcome::cancelled);
    CHECK(e.cancel(c.ticket) == RequestOutcome::cancelled);
    e.collectRetired();
}
BESSEL_TEST(transaction_revisions_generation_preconditions_rejection_preserve_running_audio,
            "transaction") {
    RealtimeEngine e;
    auto a = begin(e, 1);
    submit(e, a.ticket, .3f);
    block(e);
    CHECK(e.beginRequest({1, {}, "x"}).outcome == RequestOutcome::rejected);
    CHECK(e.beginRequest({2, 0, "x"}).outcome == RequestOutcome::rejected);
    auto b = e.beginRequest({2, 1, "gain-rig"});
    CHECK(b.outcome == RequestOutcome::accepted);
    CHECK(e.reject(b.ticket, {{"invalid_graph", "g", "", "cycle"}}) == RequestOutcome::rejected);
    CHECK_NEAR(block(e), .3f, 1e-6);
    CHECK(e.readApplied().generation == 1);
    CHECK(e.readRequest(b.ticket).diagnostics.size() == 1);
    auto c = begin(e, 3);
    CHECK(e.submitPrepared(c.ticket, plan(.8f, {44100, 128, 8})) == RequestOutcome::rejected);
    CHECK_NEAR(block(e), .3f, 1e-6);
}
BESSEL_TEST(transaction_parameters_own_addresses_coalesce_sequence_and_do_not_migrate,
            "transaction") {
    RealtimeEngine e({}, {4, 2, 1, 2});
    auto a = begin(e, 1);
    submit(e, a.ticket, .3f);
    block(e);
    {
        std::string instance = "g", parameter = "gain";
        CHECK(e.postParameter(1, instance, parameter, .4f, 1) == RequestOutcome::accepted);
        instance = "destroyed";
    }
    CHECK(e.postParameter(1, "g", "gain", .7f, 2) == RequestOutcome::accepted);
    CHECK(e.postParameter(1, "g", "gain", .1f, 1) == RequestOutcome::rejected);
    CHECK(e.postParameter(1, "x", "gain", .1f, 1) == RequestOutcome::busy);
    CHECK(e.postParameter(1, "g", "gain", std::numeric_limits<float>::infinity(), 3) ==
          RequestOutcome::rejected);
    CHECK_NEAR(block(e), .7f, 1e-6);
    auto b = begin(e, 2);
    submit(e, b.ticket, .2f);
    CHECK_NEAR(block(e), .2f, 1e-6);
    CHECK(e.postParameter(1, "g", "gain", .8f, 3) == RequestOutcome::rejected);
    CHECK_NEAR(block(e), .2f, 1e-6);
}
BESSEL_TEST(transaction_shutdown_without_callback_reclaims_and_control_outlives_engine,
            "transaction") {
    std::optional<RealtimeEngine::ControlHandle> handle;
    {
        RealtimeEngine e;
        handle = e.control();
        auto a = begin(e, 1);
        submit(e, a.ticket);
        e.requestStop();
        e.finishShutdownAfterAudioStopped();
        CHECK(e.readApplied().generation == 0);
        auto receipts = e.collectRetired();
        CHECK(receipts.size() == 1);
        CHECK(receipts[0].outcome == RequestOutcome::cancelled);
        CHECK(e.beginRequest({2, {}, "x"}).outcome == RequestOutcome::stopped);
        CHECK_NEAR(block(e), 0, 1e-6);
    }
    CHECK(handle->beginRequest({3, {}, "x"}).outcome == RequestOutcome::stopped);
}
BESSEL_TEST(transaction_rt_process_is_guarded_and_bounded_events_are_reported, "transaction") {
    RealtimeEngine e({}, {4, 2, 2, 1});
    auto a = begin(e, 1);
    submit(e, a.ticket);
    realtime::resetCounters();
    const ParameterEvent events[] = {{"g", "gain", .5f, 0}, {"g", "gain", .2f, 1}};
    CHECK_NEAR(block(e, events), .5f, 1e-6);
    CHECK(e.stats().invalidEvents == 1);
    auto counters = realtime::snapshot();
    CHECK(counters.allocations == 0);
    CHECK(counters.deallocations == 0);
    CHECK(counters.planDestructions == 0);
    CHECK(counters.locks == 0);
}
BESSEL_TEST(transaction_cancelled_inflight_preparation_keeps_repository_lease_until_completion,
            "transaction") {
    RealtimeEngine e({}, {1, 1, 1, 1});
    auto a = begin(e, 1);
    CHECK(e.control().startPreparation(a.ticket) == RequestOutcome::accepted);
    CHECK(e.cancel(a.ticket) == RequestOutcome::cancelled);
    e.collectRetired();
    CHECK(e.beginRequest({2, {}, "gain-rig"}).outcome == RequestOutcome::busy);
    CHECK(e.submitPrepared(a.ticket, plan(.5f)) == RequestOutcome::cancelled);
    const auto receipts = e.collectRetired();
    CHECK(receipts.size() == 1);
    CHECK(receipts[0].outcome == RequestOutcome::cancelled);
    CHECK(begin(e, 2).outcome == RequestOutcome::accepted);
}
BESSEL_TEST(transaction_aggregate_metadata_budget_rejects_before_large_allocation, "transaction") {
    bool rejectedBudget = false;
    {
        bessel::test::AllocationFailureScope failure;
        bessel::test::rejectAllocationsAtOrAbove = 1024 * 1024;
        try {
            RealtimeEngine e({}, {65536, 1, 65536, 65536});
        } catch (const std::invalid_argument &) {
            rejectedBudget = true;
        } catch (const std::bad_alloc &) {
        } // A missing budget check must fail safely.
    }
    CHECK(rejectedBudget);
}
BESSEL_TEST(transaction_moved_from_plan_is_rejected_and_running_audio_survives, "transaction") {
    RealtimeEngine e;
    const auto first = begin(e, 1);
    submit(e, first.ticket, .3f);
    block(e);
    const auto next = begin(e, 2);
    auto empty = plan(.9f);
    RuntimePlan retained(std::move(*empty));
    CHECK(e.submitPrepared(next.ticket, std::move(empty)) == RequestOutcome::rejected);
    CHECK_NEAR(block(e), .3f, 1e-6);
    CHECK(e.readApplied().generation == 1);
}
BESSEL_TEST(transaction_collection_oom_does_not_consume_unreturned_receipts, "transaction") {
    RealtimeEngine e;
    const auto a = begin(e, 1);
    submit(e, a.ticket, .2f);
    block(e);
    const auto b = begin(e, 2);
    submit(e, b.ticket, .6f);
    block(e);
    bool threw = false;
    {
        AllocationFailureScope failure;
        rejectAllocationsAtOrAbove = 2 * sizeof(RequestReceipt);
        try {
            e.collectRetired();
        } catch (const std::bad_alloc &) {
            threw = true;
        }
    }
    CHECK(threw);
    const auto receipts = e.collectRetired();
    unsigned appliedA = 0, retiredA = 0, appliedB = 0;
    for (const auto &receipt : receipts) {
        appliedA += receipt.ticket == a.ticket && receipt.state == RequestState::applied;
        retiredA += receipt.ticket == a.ticket && receipt.state == RequestState::retired;
        appliedB += receipt.ticket == b.ticket && receipt.state == RequestState::applied;
    }
    CHECK(appliedA == 1);
    CHECK(retiredA == 1);
    CHECK(appliedB == 1);
    CHECK(e.collectRetired().empty());
    CHECK_NEAR(block(e), .6f, 1e-6);
}
