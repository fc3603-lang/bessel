#include "bessel/application/rig_service.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unordered_set>

namespace {
using namespace bessel;
thread_local bool testAudioThread = false;

struct Tracking {
    std::atomic<std::uint64_t> created{0}, destroyed{0}, peakLive{0};
    std::atomic<bool> destroyedOnAudio{false}, missingGuard{false};
};

class TrackedGain final : public Processor {
  public:
    TrackedGain(std::unique_ptr<Processor> inner, Tracking &tracking)
        : inner_(std::move(inner)), tracking_(tracking) {
        const auto created = ++tracking_.created;
        const auto live = created - tracking_.destroyed.load();
        auto peak = tracking_.peakLive.load();
        while (peak < live && !tracking_.peakLive.compare_exchange_weak(peak, live)) {
        }
    }
    ~TrackedGain() override {
        if (testAudioThread)
            tracking_.destroyedOnAudio = true;
        ++tracking_.destroyed;
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (!realtime::isAudioThread())
            tracking_.missingGuard = true;
        inner_->process(inputs, outputs, frames);
    }
    void reset() noexcept override { inner_->reset(); }
    bool setParameter(std::string_view id, float value) noexcept override {
        return inner_->setParameter(id, value);
    }

  private:
    std::unique_ptr<Processor> inner_;
    Tracking &tracking_;
};

ModuleRegistry trackedRegistry(Tracking &tracking) {
    auto builtins = makeBuiltinRegistry();
    ModuleRegistry registry;
    for (const std::string type : {"utility.input", "utility.output", "utility.gain"}) {
        registry.add(
            type, [builtins, type, &tracking](const NodeSpec &node, const ProcessSpec &spec) {
                auto definition = builtins.create(node, spec);
                if (type == "utility.gain")
                    definition.processor =
                        std::make_unique<TrackedGain>(std::move(definition.processor), tracking);
                return definition;
            });
    }
    return registry;
}

RigDocument gainRig(float gain) {
    RigDocument rig{};
    rig.rigId = "lifecycle-rig";
    rig.nodes = {{"i", "utility.input"}, {"g", "utility.gain"}, {"o", "utility.output"}};
    rig.nodes[1].gain = gain;
    rig.connections = {{"i", "out", "g", "in"}, {"g", "out", "o", "in"}};
    return rig;
}

void lifecycleStress(bool asynchronous) {
    constexpr std::uint64_t iterations = 10000;
    constexpr std::size_t capacity = 6;
    Tracking tracking;
    const auto registry = trackedRegistry(tracking);
    RealtimeEngine engine({48000, 32, 8}, {capacity, 2, 4, 16});
    std::unique_ptr<RigService> service;
    if (asynchronous)
        service = std::make_unique<RigService>(engine);

    std::unordered_set<std::uint64_t> accepted, terminal, applied, receiptEvents;
    std::uint64_t busy = 0, cancelAttempts = 0, parameterPosts = 0;
    auto collect = [&] {
        for (const auto &receipt : engine.collectRetired()) {
            CHECK(receiptEvents
                      .insert(receipt.ticket.requestId * 16 + static_cast<unsigned>(receipt.state))
                      .second);
            if (receipt.state == RequestState::applied) {
                CHECK(applied.insert(receipt.ticket.requestId).second);
                CHECK(receipt.generation > 0);
            } else if (receipt.state == RequestState::retired ||
                       receipt.state == RequestState::cancelled ||
                       receipt.state == RequestState::superseded ||
                       receipt.state == RequestState::rejected) {
                CHECK(terminal.insert(receipt.ticket.requestId).second);
            }
        }
    };

    auto initial = engine.beginRequest({1, {}, "lifecycle-rig"});
    CHECK(initial.outcome == RequestOutcome::accepted);
    auto seed = compileRig(gainRig(1), {}, engine.control().processSpec(), registry);
    CHECK(seed);
    CHECK(engine.submitPrepared(initial.ticket, std::move(seed.plan)) == RequestOutcome::accepted);
    accepted.insert(initial.ticket.requestId);
    std::array<float, 32> firstInput{}, firstOutput{};
    firstInput.fill(1);
    const float *firstIn[] = {firstInput.data()};
    float *firstOut[] = {firstOutput.data()};
    realtime::resetCounters();
    engine.process({firstIn, firstOut, 32});
    collect();

    std::atomic<bool> audioFailed{false}, snapshotFailed{false};
    std::atomic<std::uint64_t> callbacks{0}, snapshots{0};
    std::jthread audio([&](std::stop_token stop) {
        testAudioThread = true;
        std::array<float, 32> input{}, output{};
        input.fill(1);
        const float *in[] = {input.data()};
        float *out[] = {output.data()};
        while (!stop.stop_requested()) {
            {
                bessel::test::AllocationProbe probe;
                engine.process({in, out, 32});
            }
            if (bessel::test::allocationCount || bessel::test::deallocationCount)
                audioFailed = true;
            const auto value = output[0];
            if (!std::isfinite(value) || value < 0 || value > 2)
                audioFailed = true;
            for (auto sample : output)
                if (sample != value)
                    audioFailed = true;
            ++callbacks;
            std::this_thread::yield();
        }
        testAudioThread = false;
    });
    std::jthread observer([&](std::stop_token stop) {
        std::uint64_t previous = 0;
        while (!stop.stop_requested()) {
            const auto value = engine.readApplied();
            if (value.ticket) {
                if (value.generation < previous || value.generation == 0 ||
                    value.editRevision == 0 || value.rigId != "lifecycle-rig")
                    snapshotFailed = true;
                previous = value.generation;
            }
            ++snapshots;
            std::this_thread::yield();
        }
    });

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
    const auto checkDeadline = [&] { CHECK(std::chrono::steady_clock::now() < deadline); };
    for (std::uint64_t index = 0; index < iterations; ++index) {
        const auto revision = index + 2;
        const auto rig = gainRig(0.25f * static_cast<float>(1 + index % 8));
        BeginResult request;
        while (true) {
            request = service ? service->beginRequest(rig, {}, registry, revision)
                              : engine.beginRequest({revision, {}, rig.rigId});
            if (request.outcome != RequestOutcome::busy)
                break;
            ++busy;
            collect();
            checkDeadline();
            std::this_thread::yield();
        }
        CHECK(request.outcome == RequestOutcome::accepted);
        CHECK(accepted.insert(request.ticket.requestId).second);
        if (!service) {
            auto prepared = compileRig(rig, {}, engine.control().processSpec(), registry);
            CHECK(prepared);
            if (index % 5 == 0) {
                engine.cancel(request.ticket);
                ++cancelAttempts;
            }
            const auto outcome = engine.submitPrepared(request.ticket, std::move(prepared.plan));
            CHECK(outcome == RequestOutcome::accepted || outcome == RequestOutcome::busy ||
                  outcome == RequestOutcome::cancelled || outcome == RequestOutcome::superseded);
        }
        if (index % 3 == 0) {
            if (service)
                service->cancel(request.ticket);
            else
                engine.cancel(request.ticket);
            ++cancelAttempts;
        }
        if (index % 7 == 0) {
            const auto current = engine.readApplied();
            if (current.ticket) {
                const auto result =
                    engine.postParameter(current.generation, "g", "gain",
                                         0.25f * static_cast<float>(1 + index % 8), revision);
                CHECK(result == RequestOutcome::accepted || result == RequestOutcome::rejected ||
                      result == RequestOutcome::superseded);
                ++parameterPosts;
            }
        }
        collect();
        checkDeadline();
    }
    // Service teardown occurs while callbacks continue. Its worker is joined,
    // while the independently owned active engine must keep producing blocks.
    service.reset();
    while (terminal.size() + 1 < accepted.size()) {
        collect();
        checkDeadline();
        std::this_thread::yield();
    }
    const auto beforeCloseCheck = callbacks.load();
    while (callbacks.load() < beforeCloseCheck + 8) {
        checkDeadline();
        std::this_thread::yield();
    }
    collect();
    observer.request_stop();
    observer.join();
    engine.requestStop();
    audio.request_stop();
    audio.join();
    engine.finishShutdownAfterAudioStopped();
    collect();

    const auto guard = realtime::snapshot();
    CHECK(accepted.size() == iterations + 1);
    CHECK(terminal.size() == accepted.size());
    CHECK(!audioFailed);
    CHECK(!snapshotFailed);
    CHECK(callbacks > 0);
    CHECK(snapshots > 0);
    CHECK(tracking.created == tracking.destroyed);
    CHECK(tracking.peakLive <= capacity);
    CHECK(!tracking.destroyedOnAudio);
    CHECK(!tracking.missingGuard);
    CHECK(guard.allocations == 0);
    CHECK(guard.deallocations == 0);
    CHECK(guard.locks == 0);
    CHECK(guard.files == 0);
    CHECK(guard.planDestructions == 0);
    CHECK(engine.stats().invalidBlocks == 0);

    if (const auto *path = std::getenv("BESSEL_STRESS_REPORT_DIR")) {
        std::filesystem::create_directories(path);
        std::ofstream report(std::filesystem::path(path) /
                             (asynchronous ? "async-worker.json" : "prepared.json"));
        report << "{\"result\":\"PASS\",\"iterations\":" << iterations
               << ",\"accepted\":" << accepted.size() << ",\"terminalReceipts\":" << terminal.size()
               << ",\"appliedReceipts\":" << applied.size() << ",\"busyResponses\":" << busy
               << ",\"cancelAttempts\":" << cancelAttempts
               << ",\"parameterPosts\":" << parameterPosts << ",\"callbacks\":" << callbacks.load()
               << ",\"snapshots\":" << snapshots.load()
               << ",\"createdProcessors\":" << tracking.created.load()
               << ",\"destroyedProcessors\":" << tracking.destroyed.load()
               << ",\"peakLiveProcessors\":" << tracking.peakLive.load()
               << ",\"repositoryCapacity\":" << capacity
               << ",\"rtForbiddenOperations\":0,\"scope\":\"synthetic concurrent lifecycle; no "
                  "device deadline measurement\"}\n";
        CHECK(report.good());
    }
    realtime::resetCounters();
}
} // namespace

BESSEL_TEST(lifecycle_10000_prepared_commits_cancel_and_retire, "stress") {
    lifecycleStress(false);
}
BESSEL_TEST(lifecycle_10000_background_worker_and_service_close, "stress") {
    lifecycleStress(true);
}
