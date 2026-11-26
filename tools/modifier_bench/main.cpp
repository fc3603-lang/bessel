// Times the engine on a chain of 16 Gains for 60 s of 48 kHz audio in 128-frame blocks, without
// a Modifier and with one moving all 16 (LFO, then step sequencer), and prints the cost per
// block. A measurement for the record, not a test: run it on a Release build.
#include "bessel/application/rig_service.hpp"
#include "bessel/engine/realtime_engine.hpp"
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>
using namespace bessel;
namespace {
RigPreset chain(int modifier) {
    RigPreset p;
    p.graph.rigId = "bench";
    p.graph.nodes.push_back({"i", "utility.input", 2});
    std::string previous = "i";
    ModifierDefinition m;
    m.id = "m";
    m.kind = modifier == 2 ? ModifierKind::sequencer : ModifierKind::lfo;
    m.rateHz = 5;
    m.steps = {0, .5f, 1, .25f};
    for (int k = 0; k < 16; ++k) {
        const auto id = "g" + std::to_string(k);
        p.graph.nodes.push_back({id, "utility.gain", 2});
        p.graph.connections.push_back({previous, "out", id, "in"});
        previous = id;
        m.targets.push_back({{id, "gain"}, .9f, 1.1f, 1});
    }
    p.graph.nodes.push_back({"o", "utility.output", 2});
    p.graph.connections.push_back({previous, "out", "o", "in"});
    if (modifier) p.controls.modifiers = {m};
    return p;
}
double run(const RigPreset &p) {
    constexpr std::uint32_t block = 128, rate = 48000, seconds = 60;
    RealtimeEngine engine{{rate, block, 4}};
    RigService service{engine, [](auto task) { task(); }};
    if (service.beginPreset(p, {}, 1, RigLoadMode::replaceRig).outcome != RequestOutcome::accepted) return -1;
    std::vector<float> l(block, .25f), r(block, .25f), ol(block), orr(block);
    const float *ins[] = {l.data(), r.data()};
    float *outs[] = {ol.data(), orr.data()};
    for (int i = 0; i < 100; ++i) engine.process({ins, outs, block}); // Warm up, apply.
    const auto blocks = rate * seconds / block;
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t i = 0; i < blocks; ++i) engine.process({ins, outs, block});
    const std::chrono::duration<double, std::micro> took = std::chrono::steady_clock::now() - start;
    return took.count() / blocks;
}
} // namespace
int main() {
    const double budget = 128.0 / 48000 * 1e6;
    for (int modifier : {0, 1, 2}) {
        const double us = run(chain(modifier));
        std::printf("%-26s %8.2f us per 128-frame block (%.2f%% of its %.0f us)\n",
                    modifier == 0 ? "16 Gains, no Modifier" : modifier == 1 ? "16 Gains, LFO on all 16" : "16 Gains, sequencer on all 16",
                    us, 100 * us / budget, budget);
    }
}
