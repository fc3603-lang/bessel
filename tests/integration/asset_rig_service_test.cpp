#include <cmath>
#include "bessel/application/rig_service.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/test_modules.hpp"
#include "support/allocation_probe.hpp"
#include <bit>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace bessel;
using namespace bessel::test;
namespace {
struct IrFile {
    std::filesystem::path directory, path;
    std::string bytes;
    IrFile() {
        directory = std::filesystem::temp_directory_path() /
            ("bessel-m5-service-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directory(directory);
        path = directory / "analytic.wav";
        const auto u16 = [&](unsigned v) { bytes.push_back(char(v)); bytes.push_back(char(v >> 8)); };
        const auto u32 = [&](unsigned v) { u16(v); u16(v >> 16); };
        bytes = "RIFF"; u32(44); bytes += "WAVEfmt "; u32(16); u16(3); u16(1);
        u32(48000); u32(192000); u16(4); u16(32); bytes += "data"; u32(8);
        u32(std::bit_cast<unsigned>(.5f)); u32(std::bit_cast<unsigned>(.25f));
        std::ofstream file(path, std::ios::binary); file.write(bytes.data(), bytes.size());
    }
    ~IrFile() { std::error_code ec; std::filesystem::remove_all(directory, ec); }
    RigPreset preset() const {
        RigPreset p;
        p.graph = {"cab-service", {node("i", "input"), {"cab", "cab.ir"}, node("o", "output")},
                   {wire("i", "cab"), wire("cab", "o")}};
        p.assets = {{"cab", path.string(), sha256(bytes)}};
        return p;
    }
};
void impulse(RealtimeEngine &engine) {
    std::array<float, 128> in{}, out{};
    in[0] = 1;
    const float *inputs[] = {in.data()}; float *outputs[] = {out.data()};
    {
        AllocationProbe probe;
        engine.process({inputs, outputs, 128});
    }
    CHECK(allocationCount == 0 && deallocationCount == 0);
    // The IR {0.5, 0.25} played at unit energy: divided by sqrt(0.3125).
    CHECK_NEAR(out[0], .5f / std::sqrt(.3125f), 1e-6); CHECK_NEAR(out[1], .25f / std::sqrt(.3125f), 1e-6);
    for (unsigned n = 2; n < out.size(); ++n) CHECK_NEAR(out[n], 0, 1e-6);
}
}
BESSEL_TEST(asset_service_publishes_cab_restores_and_preserves_old_audio_on_failure, "assets") {
    IrFile file;
    RealtimeEngine engine;
    RigService::Task job;
    RigService service(engine, [&](auto task) { job = std::move(task); });
    auto accepted = service.beginPreset(file.preset(), {}, 1);
    CHECK(accepted.outcome == RequestOutcome::accepted);
    CHECK(job); job();
    CHECK(service.readRequest(accepted.ticket).state == RequestState::commitQueued);
    impulse(engine);
    CHECK(engine.readApplied().ticket == accepted.ticket);
    CHECK(engine.readApplied().latencyFrames == 0);
    CHECK(engine.readApplied().tailFrames == 1);
    auto state = engine.readDawState(); CHECK(state);
    auto bytes = encodeDawState(*state); CHECK(bytes);
    auto decoded = decodeDawState(*bytes.value); CHECK(decoded);
    RealtimeEngine reopened;
    RigService restored(reopened, [&](auto task) { task(); });
    auto reloaded = restored.beginRestore(*decoded.value, {}, 1);
    CHECK(reloaded.outcome == RequestOutcome::accepted);
    impulse(reopened);
    auto bad = file.preset(); bad.assets[0].sha256.assign(64, '0');
    auto failed = service.beginPreset(bad, {}, 2); CHECK(job); job();
    CHECK(service.readRequest(failed.ticket).state == RequestState::rejected);
    impulse(engine); CHECK(engine.readApplied().ticket == accepted.ticket);
    std::filesystem::remove(file.path);
    impulse(engine); // published processors own decoded coefficients, no disk access
    auto missing = service.beginPreset(file.preset(), {}, 3); CHECK(job); job();
    CHECK(service.readRequest(missing.ticket).state == RequestState::rejected);
    impulse(engine); CHECK(engine.readApplied().ticket == accepted.ticket);
}
