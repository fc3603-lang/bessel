#include "bessel/application/rig_service.hpp"
#include "support/test_modules.hpp"
#include "support/allocation_probe.hpp"
#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
using namespace bessel;
using namespace bessel::test;
namespace {
float render(RealtimeEngine &e) {
    std::array<float, 1> in{1}, out{};
    const float *i[] = {in.data()};
    float *o[] = {out.data()};
    e.process({i, o, 1});
    return out[0];
}
RigDocument rig(float gain) {
    auto d = identity();
    auto g = node("g", "gain");
    g.gain = gain;
    d.nodes.insert(d.nodes.begin() + 1, g);
    d.connections = {wire("i", "g"), wire("g", "o")};
    return d;
}
} // namespace
BESSEL_TEST(service_deterministic_slow_a_fast_b_and_payload_is_owned, "service") {
    RealtimeEngine e;
    std::vector<RigService::Task> jobs;
    RigService service(e, [&](auto task) { jobs.push_back(std::move(task)); });
    auto doc = rig(.2f);
    auto a = service.beginRequest(doc, {}, 1);
    doc.nodes[1].gain = .9f;
    auto b = service.beginRequest(rig(.7f), {}, 2);
    CHECK(a.outcome == RequestOutcome::accepted);
    CHECK(b.outcome == RequestOutcome::accepted);
    CHECK(jobs.size() == 2);
    jobs[1]();
    jobs[0]();
    CHECK_NEAR(render(e), .7f, 1e-6);
    CHECK(e.readApplied().ticket == b.ticket);
    CHECK(service.readRequest(a.ticket).outcome == RequestOutcome::superseded);
}
BESSEL_TEST(service_close_cancel_queued_jobs_remain_safe_and_active_audio_survives, "service") {
    RealtimeEngine e;
    std::vector<RigService::Task> jobs;
    PlanTicket pending;
    {
        RigService service(e, [&](auto task) { jobs.push_back(std::move(task)); });
        auto a = service.beginRequest(rig(.4f), {}, 1);
        CHECK(a.outcome == RequestOutcome::accepted);
        CHECK(!jobs.empty());
        jobs.back()();
        CHECK_NEAR(render(e), .4f, 1e-6);
        auto b = service.beginRequest(rig(.8f), {}, 2);
        pending = b.ticket;
        CHECK(service.cancel(b.ticket) == RequestOutcome::cancelled);
        auto c = service.beginRequest(rig(.9f), {}, 3);
        CHECK(c.outcome == RequestOutcome::accepted);
        service.close();
        CHECK(service.beginRequest(rig(1), {}, 4).outcome == RequestOutcome::stopped);
    }
    for (auto &job : jobs)
        job();
    CHECK_NEAR(render(e), .4f, 1e-6);
    CHECK(e.readRequest(pending).outcome == RequestOutcome::cancelled);
}
BESSEL_TEST(service_engine_destroyed_before_external_jobs_and_stop_before_completion, "service") {
    std::vector<RigService::Task> jobs;
    std::unique_ptr<RigService> service;
    {
        RealtimeEngine e;
        service =
            std::make_unique<RigService>(e, [&](auto task) { jobs.push_back(std::move(task)); });
        CHECK(service->beginRequest(rig(.6f), {}, 1).outcome == RequestOutcome::accepted);
        e.requestStop();
        e.finishShutdownAfterAudioStopped();
    }
    CHECK(!jobs.empty());
    jobs[0]();
    CHECK(service->beginRequest(rig(1), {}, 2).outcome == RequestOutcome::stopped);
    service.reset();
    jobs[0]();
}
BESSEL_TEST(service_compile_failure_and_budget_failure_preserve_active_audio, "service") {
    RealtimeEngine e;
    std::vector<RigService::Task> jobs;
    RigService s(e, [&](auto t) { jobs.push_back(std::move(t)); });
    CHECK(s.beginRequest(rig(.3f), {}, 1).outcome == RequestOutcome::accepted);
    jobs.back()();
    render(e);
    auto bad = rig(1);
    bad.connections.push_back(wire("g", "g"));
    auto b = s.beginRequest(bad, {}, 2);
    jobs.back()();
    CHECK(s.readRequest(b.ticket).state == RequestState::rejected);
    CHECK_NEAR(render(e), .3f, 1e-6);
    DeviceProfile tiny;
    tiny.maxNodes = 1;
    auto c = s.beginRequest(rig(.9f), tiny, 3);
    jobs.back()();
    CHECK(s.readRequest(c.ticket).state == RequestState::rejected);
    CHECK_NEAR(render(e), .3f, 1e-6);
}
BESSEL_TEST(service_in_progress_compile_cannot_publish_after_close, "service") {
    RealtimeEngine e;
    std::vector<RigService::Task> jobs;
    RigService service(e, [&](auto t) { jobs.push_back(std::move(t)); });
    std::mutex m;
    std::condition_variable cv;
    bool entered = false, release = false;
    auto registry = makeBuiltinRegistry();
    registry.add("test.blocking", [&](const NodeSpec &n, const ProcessSpec &spec) {
        {
            std::unique_lock lock(m);
            entered = true;
            cv.notify_all();
            cv.wait(lock, [&] { return release; });
        }
        return makeBuiltinRegistry().create(NodeSpec{n.instanceId, "utility.gain"}, spec);
    });
    auto d = rig(.5f);
    d.nodes[1].typeId = "test.blocking";
    auto a = service.beginRequest(d, {}, registry, 1);
    CHECK(a.outcome == RequestOutcome::accepted);
    CHECK(!jobs.empty());
    std::thread worker([job = jobs[0]] { job(); });
    {
        std::unique_lock lock(m);
        cv.wait(lock, [&] { return entered; });
    }
    service.close();
    {
        std::lock_guard lock(m);
        release = true;
    }
    cv.notify_all();
    worker.join();
    CHECK_NEAR(render(e), 0, 1e-6);
    CHECK(e.readApplied().generation == 0);
    CHECK(service.readRequest(a.ticket).outcome == RequestOutcome::cancelled);
}
BESSEL_TEST(service_default_worker_joins_on_destruction, "service") {
    RealtimeEngine e;
    {
        RigService service(e);
        CHECK(service.beginRequest(rig(.5f), {}, 1).outcome == RequestOutcome::accepted);
    }
    // No sleep-based scheduling assumption: close may cancel or a worker may
    // already have queued, but the worker is joined and cannot resurrect it.
    render(e);
    CHECK(e.readApplied().generation == 0);
}
BESSEL_TEST(service_cancelled_queued_jobs_do_not_exhaust_worker_queue, "service") {
    RealtimeEngine e({}, {2, 1, 1, 1});
    std::mutex m;
    std::condition_variable cv;
    bool entered = false, release = false;
    auto registry = makeBuiltinRegistry();
    registry.add("test.blocking", [&](const NodeSpec &n, const ProcessSpec &spec) {
        {
            std::unique_lock lock(m);
            entered = true;
            cv.notify_all();
            cv.wait(lock, [&] { return release; });
        }
        return makeBuiltinRegistry().create(NodeSpec{n.instanceId, "utility.gain"}, spec);
    });
    RigService service(e);
    auto d = rig(.5f);
    d.nodes[1].typeId = "test.blocking";
    const auto first = service.beginRequest(d, {}, registry, 1);
    {
        std::unique_lock lock(m);
        cv.wait(lock, [&] { return entered; });
    }
    bool allAccepted = first.outcome == RequestOutcome::accepted;
    for (std::uint64_t revision = 2; revision < 10; ++revision) {
        const auto next = service.beginRequest(rig(.7f), {}, revision);
        allAccepted = allAccepted && next.outcome == RequestOutcome::accepted;
        service.cancel(next.ticket);
        e.collectRetired();
    }
    {
        std::lock_guard lock(m);
        release = true;
    }
    cv.notify_all();
    service.close();
    CHECK(allAccepted);
}
BESSEL_TEST(service_diagnostic_allocation_failure_releases_compiler_lease, "service") {
    RealtimeEngine e({}, {1, 1, 1, 1});
    std::vector<RigService::Task> jobs;
    RigService service(e, [&](auto task) { jobs.push_back(std::move(task)); });
    auto registry = makeBuiltinRegistry();
    registry.add("test.oom", [](const NodeSpec &, const ProcessSpec &) -> ModuleDefinition {
        rejectAllocationsAtOrAbove = 1;
        throw std::bad_alloc();
    });
    auto d = rig(.5f);
    d.nodes[1].typeId = "test.oom";
    const auto request = service.beginRequest(d, {}, registry, 1);
    {
        AllocationFailureScope failure;
        try {
            jobs[0]();
        } catch (const std::bad_alloc &) {
        }
    }
    CHECK(service.readRequest(request.ticket).state == RequestState::rejected);
    CHECK(e.collectRetired().size() == 1);
    CHECK(service.beginRequest(rig(.2f), {}, 2).outcome == RequestOutcome::accepted);
}
BESSEL_TEST(service_executor_exception_does_not_leak_reserved_slot_under_oom, "service") {
    RealtimeEngine e({}, {1, 1, 1, 1});
    RigService service(e, [](auto) {
        rejectAllocationsAtOrAbove = 1;
        throw std::bad_alloc();
    });
    {
        AllocationFailureScope failure;
        try {
            service.beginRequest(rig(.5f), {}, 1);
        } catch (const std::bad_alloc &) {
        }
    }
    CHECK(e.collectRetired().size() == 1);
    CHECK(e.beginRequest({2, {}, "replacement"}).outcome == RequestOutcome::accepted);
}
BESSEL_TEST(service_discarded_executor_task_cancels_without_service_close, "service") {
    RealtimeEngine e({}, {1, 1, 1, 1});
    RigService service(e, [](auto) {});
    const auto request = service.beginRequest(rig(.5f), {}, 1);
    CHECK(request.outcome == RequestOutcome::accepted);
    CHECK(service.readRequest(request.ticket).state == RequestState::cancelled);
    CHECK(e.collectRetired().size() == 1);
    CHECK(e.beginRequest({2, {}, "replacement"}).outcome == RequestOutcome::accepted);
}
