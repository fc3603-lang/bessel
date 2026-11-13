#include "bessel/application/rig_service.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <unordered_set>

namespace {
using namespace bessel;
RigPreset stressPreset() {
    RigPreset p;
    p.graph.rigId = "m3-stress";
    p.graph.nodes = {{"i", "utility.input"},
                     {"g", "utility.gain"},
                     {"h", "utility.gain"},
                     {"o", "utility.output"}};
    p.graph.connections = {
        {"i", "out", "g", "in"}, {"g", "out", "h", "in"}, {"h", "out", "o", "in"}};
    p.controls.scenes = {{"A", {{{"g", "gain"}, 1}, {{"h", "gain"}, 1}}, {}},
                         {"B", {{{"g", "gain"}, .5f}, {{"h", "gain"}, .5f}}, {}}};
    p.controls.defaultScene = "A";
    p.controls.macros = {{"both", {{{"g", "gain"}, 0, 2, 1}, {{"h", "gain"}, 0, 2, 1}}}};
    return p;
}
bool coherent(const DawState &state) {
    float g = -1, h = -2;
    for (const auto &p : state.applied.state.parameters) {
        if (p.address == ParameterAddress{"g", "gain"})
            g = p.effectiveValue;
        if (p.address == ParameterAddress{"h", "gain"})
            h = p.effectiveValue;
    }
    return state.committed.graph.rigId == "m3-stress" && state.committed.graph.nodes.size() == 4 &&
           state.applied.generation > 0 && state.applied.controlRevision > 0 && g == h && g >= 0 &&
           g <= 2;
}
struct OwnedDirectory {
    std::filesystem::path path;
    OwnedDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned n = 0; n < 100; ++n) {
            auto p = std::filesystem::temp_directory_path() /
                     ("bessel-m3-stress-" + std::to_string(stamp) + "-" + std::to_string(n));
            if (std::filesystem::create_directory(p)) {
                path = std::move(p);
                return;
            }
        }
        throw std::runtime_error("cannot create owned stress directory");
    }
    ~OwnedDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
} // namespace
BESSEL_TEST(control_10000_commands_concurrent_prepare_snapshot_save_and_retire, "stress") {
    constexpr std::uint64_t iterations = 10000;
    RealtimeEngine engine({48000, 32, 8}, {6, 2, 8, 16, 16});
    RigService service(engine);
    auto preset = stressPreset();
    auto initial = service.beginPreset(preset, {}, 1);
    CHECK(initial.outcome == RequestOutcome::accepted);
    std::unordered_set<std::uint64_t> graphs{initial.ticket.requestId}, terminal, controlReceipts;
    std::uint64_t posted = 0, applied = 0, busy = 0, graphBusy = 0;
    auto collect = [&] {
        for (const auto &r : engine.collectControlReceipts()) {
            CHECK(controlReceipts.insert(r.ticket.serial).second);
            CHECK(r.outcome == ControlOutcome::applied);
            ++applied;
        }
        for (const auto &r : engine.collectRetired())
            if (r.state != RequestState::applied)
                CHECK(terminal.insert(r.ticket.requestId).second);
    };
    OwnedDirectory files;
    std::atomic<bool> badAudio{false}, badState{false};
    std::atomic<std::uint64_t> callbacks{0}, snapshots{0}, saves{0};
    realtime::resetCounters();
    std::jthread audio([&](std::stop_token stop) {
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
                badAudio = true;
            for (float x : output)
                if (!std::isfinite(x) || x < 0 || x > 4.00001f)
                    badAudio = true;
            ++callbacks;
            std::this_thread::yield();
        }
    });
    std::jthread observer([&](std::stop_token stop) {
        try {
            std::uint64_t previousGeneration = 0, previousRevision = 0;
            while (!stop.stop_requested()) {
                auto state = engine.readDawState();
                if (!state) {
                    std::this_thread::yield();
                    continue;
                }
                if (!coherent(*state) || state->applied.generation < previousGeneration ||
                    (state->applied.generation == previousGeneration &&
                     state->applied.controlRevision < previousRevision))
                    badState = true;
                previousGeneration = state->applied.generation;
                previousRevision = state->applied.controlRevision;
                auto bytes = encodeDawState(*state);
                if (!bytes) {
                    badState = true;
                    break;
                }
                auto decoded = decodeDawState(*bytes.value);
                if (!decoded || !coherent(*decoded.value) ||
                    decoded.value->applied.generation != state->applied.generation ||
                    decoded.value->applied.controlRevision != state->applied.controlRevision)
                    badState = true;
                if (snapshots.load() % 32 == 0) {
                    const auto path = files.path / "applied.bstate";
                    if (!atomicSave(path, *bytes.value).empty())
                        badState = true;
                    std::ifstream input(path, std::ios::binary);
                    const std::string readback{std::istreambuf_iterator<char>(input), {}};
                    if (readback != *bytes.value || !decodeDawState(readback))
                        badState = true;
                    ++saves;
                }
                ++snapshots;
                std::this_thread::yield();
            }
        } catch (...) {
            badState = true;
        }
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(180);
    auto checkTime = [&] { CHECK(std::chrono::steady_clock::now() < deadline); };
    while (engine.readApplied().generation == 0) {
        checkTime();
        std::this_thread::yield();
    }
    for (std::uint64_t n = 0; n < iterations; ++n) {
        ControlCommand c;
        c.sequence = n + 1;
        if (n % 7 == 0) {
            c.kind = ControlCommandKind::scene;
            c.id = n % 2 ? "A" : "B";
        } else {
            c.kind = ControlCommandKind::macro;
            c.id = "both";
            c.value = static_cast<float>(n % 101) / 100;
        }
        for (;;) {
            c.generation = engine.readApplied().generation;
            const auto outcome = engine.postControl(c).outcome;
            if (outcome == ControlOutcome::accepted) {
                ++posted;
                break;
            }
            CHECK(outcome == ControlOutcome::busy || outcome == ControlOutcome::rejected);
            ++busy;
            collect();
            checkTime();
            std::this_thread::yield();
        }
        if (n % 100 == 99) {
            auto changed = preset;
            if ((n / 100) % 2 == 0)
                changed.graph.connections = {
                    {"i", "out", "h", "in"}, {"h", "out", "g", "in"}, {"g", "out", "o", "in"}};
            const auto revision = n / 100 + 2;
            for (;;) {
                const auto before = engine.readApplied().generation;
                const auto request =
                    service.beginPreset(changed, {}, revision, RigLoadMode::sameRigEdit);
                if (request.outcome == RequestOutcome::accepted) {
                    CHECK(graphs.insert(request.ticket.requestId).second);
                    break;
                }
                if (request.outcome != RequestOutcome::busy) {
                    const auto receipt = service.readRequest(request.ticket);
                    std::ostringstream message;
                    message << __FILE__ << ':' << __LINE__ << ": beginPreset outcome "
                            << static_cast<int>(request.outcome) << " n " << n << " revision "
                            << revision << " ticket " << request.ticket.slot << '/'
                            << request.ticket.serial << '/' << request.ticket.requestId
                            << " generation before " << before << " after "
                            << engine.readApplied().generation << " receipt state "
                            << static_cast<int>(receipt.state) << " outcome "
                            << static_cast<int>(receipt.outcome);
                    for (const auto &d : receipt.diagnostics)
                        message << " [" << d.code << ": " << d.message << ']';
                    throw std::runtime_error(message.str());
                }
                ++graphBusy;
                collect();
                checkTime();
                std::this_thread::yield();
            }
        }
        collect();
        checkTime();
    }
    service.close();
    while (applied < posted || terminal.size() + 1 < graphs.size() || saves.load() == 0) {
        collect();
        checkTime();
        CHECK(!badState);
        std::this_thread::yield();
    }
    observer.request_stop();
    observer.join();
    engine.requestStop();
    audio.request_stop();
    audio.join();
    engine.finishShutdownAfterAudioStopped();
    collect();
    CHECK(posted == iterations);
    CHECK(applied == iterations);
    CHECK(graphs.size() == 101);
    CHECK(terminal.size() == graphs.size());
    CHECK(!badAudio);
    CHECK(!badState);
    CHECK(callbacks > 0);
    CHECK(snapshots > 0);
    CHECK(saves > 0);
    const auto guard = realtime::snapshot();
    CHECK(guard.allocations == 0);
    CHECK(guard.deallocations == 0);
    CHECK(guard.locks == 0);
    CHECK(guard.files == 0);
    CHECK(guard.planDestructions == 0);
    const auto state = engine.readDawState();
    CHECK(state);
    CHECK(coherent(*state));
    if (const auto *location = std::getenv("BESSEL_STRESS_REPORT_DIR")) {
        const std::filesystem::path directory(location);
        std::filesystem::create_directories(directory);
        const auto bytes = encodeDawState(*state);
        CHECK(bytes);
        CHECK(atomicSave(directory / "control-last.bstate", *bytes.value).empty());
        std::ofstream report(directory / "control.json");
        report << "{\"result\":\"PASS\",\"commands\":" << posted
               << ",\"appliedReceipts\":" << applied << ",\"graphRequests\":" << graphs.size()
               << ",\"graphTerminalReceipts\":" << terminal.size()
               << ",\"busyOrGenerationRetries\":" << busy << ",\"graphBusy\":" << graphBusy
               << ",\"callbacks\":" << callbacks.load()
               << ",\"coherentCodecRoundtrips\":" << snapshots.load()
               << ",\"actualAtomicSavesReadBack\":" << saves.load()
               << ",\"rtForbiddenOperations\":0,\"scope\":\"synthetic concurrent "
                  "controls/save/migration; no device deadline\"}\n";
        report.flush();
        CHECK(report.good());
        report.close();
        CHECK(!report.fail());
    }
    realtime::resetCounters();
}

// Regression: the same-Rig edit's expected generation used to be read by the
// service in one engine critical section and checked by beginRequest in another.
// A queued edit applied by audio in between made the service reject a request
// the caller could not have issued any earlier or later. An inline executor
// queues every edit before beginPreset returns, so audio keeps applying one
// right around the next call.
BESSEL_TEST(control_same_rig_edit_begin_never_rejects_against_a_racing_commit, "stress") {
    constexpr std::uint64_t iterations = 4000;
    RealtimeEngine engine({48000, 32, 8}, {6, 2, 8, 16, 16});
    RigService service(engine, [](RigService::Task task) { task(); });
    const auto preset = stressPreset();
    CHECK(service.beginPreset(preset, {}, 1).outcome == RequestOutcome::accepted);
    std::jthread audio([&](std::stop_token stop) {
        std::array<float, 32> input{}, output{};
        const float *in[] = {input.data()};
        float *out[] = {output.data()};
        while (!stop.stop_requested())
            engine.process({in, out, 32});
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
    while (engine.readApplied().generation == 0) {
        CHECK(std::chrono::steady_clock::now() < deadline);
        std::this_thread::yield();
    }
    std::uint64_t rejected = 0, other = 0, firstRejected = iterations;
    for (std::uint64_t n = 0; n < iterations; ++n) {
        auto changed = preset;
        if (n % 2 == 0)
            changed.graph.connections = {
                {"i", "out", "h", "in"}, {"h", "out", "g", "in"}, {"g", "out", "o", "in"}};
        for (;;) {
            const auto outcome =
                service.beginPreset(changed, {}, n + 2, RigLoadMode::sameRigEdit).outcome;
            if (outcome == RequestOutcome::accepted)
                break;
            if (outcome == RequestOutcome::rejected) {
                ++rejected;
                firstRejected = std::min(firstRejected, n);
            }
            else if (outcome != RequestOutcome::busy)
                ++other;
            engine.collectRetired();
            CHECK(std::chrono::steady_clock::now() < deadline);
            std::this_thread::yield();
        }
        engine.collectRetired();
    }
    service.close();
    engine.requestStop();
    audio.request_stop();
    audio.join();
    engine.finishShutdownAfterAudioStopped();
    if (rejected || other) {
        std::ostringstream message;
        message << __FILE__ << ':' << __LINE__ << ": same-Rig begin rejected " << rejected
                << " times (first at edit " << firstRejected
                << "), other unexpected outcomes " << other << ", of " << iterations;
        throw std::runtime_error(message.str());
    }
}
