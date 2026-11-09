#include "bessel/application/rig_service.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_modules.hpp"
#include <array>
#include <limits>
#include <type_traits>

using namespace bessel;
using namespace bessel::test;
namespace {
static_assert(std::is_trivially_copyable_v<HostValueEvent>);
static_assert(std::is_trivially_copyable_v<AudioAppliedSnapshot>);
RigPreset hostPreset() {
    RigPreset p;
    p.graph = identity();
    p.graph.rigId = "host-control";
    p.graph.nodes.insert(p.graph.nodes.begin() + 1, node("g", "gain"));
    p.graph.connections = {wire("i", "g"), wire("g", "o")};
    p.controls.hostSlots = {{3, {"g", "gain"}, .53125f, true}, {4, {"g", "bypass"}, 0, true}};
    return p;
}
struct Rendered {
    std::array<float, 128> samples{};
    AudioAppliedSnapshot applied;
};
Rendered render(RealtimeEngine &e, std::span<const HostValueEvent> hosts = {},
                std::uint32_t frames = 128, std::span<const ParameterEvent> parameters = {},
                bool invalid = false) {
    std::array<float, 128> in{};
    in.fill(1);
    Rendered result;
    const float *i[] = {in.data()};
    float *o[] = {invalid ? nullptr : result.samples.data()};
    realtime::resetCounters();
    {
        AllocationProbe probe;
        realtime::Scope callback;
        e.process({i, o, frames}, parameters, {}, hosts);
        result.applied = e.audioApplied();
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    const auto guarded = realtime::snapshot();
    CHECK(guarded.allocations == 0 && guarded.deallocations == 0 && guarded.locks == 0 &&
          guarded.files == 0 && guarded.planDestructions == 0);
    return result;
}
ControlCommand command(RealtimeEngine &e, std::uint64_t sequence, ControlCommandKind kind,
                       float value = 0) {
    ControlCommand c;
    c.generation = e.readApplied().generation;
    c.sequence = sequence;
    c.kind = kind;
    c.value = value;
    return c;
}
ControlFrame frame(PreparedControl &c) {
    c.publish();
    auto f = c.snapshot();
    CHECK(f);
    return *f;
}
std::unique_ptr<PreparedControl> prepare(RigPreset p = hostPreset(), ControlLimits limits = {}) {
    auto c = compileControl(p, makeBuiltinCatalog(p), limits);
    CHECK(c);
    c.control->activate(1, nullptr);
    return std::move(c.control);
}
} // namespace

// Missing host dispatch, incorrect physical conversion, ramp length or discrete mapping fail here.
BESSEL_TEST(host_audio_readback_tracks_occupied_values_and_never_allocates, "host_control") {
    auto preset = hostPreset();
    preset.controls.hostSlots.push_back({5, {"missing", "gain"}, .2f, true, false});
    RealtimeEngine e;
    CHECK(!e.audioHostValue(3));
    RigService service(e, [](auto task) { task(); });
    CHECK(service.beginPreset(preset, {}, 1).outcome == RequestOutcome::accepted);
    render(e);
    std::optional<float> gain, orphan, unbound;
    {
        AllocationProbe probe;
        gain = e.audioHostValue(3);
        orphan = e.audioHostValue(5);
        unbound = e.audioHostValue(UINT32_MAX);
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    CHECK(gain && *gain == .53125f);
    CHECK(orphan && *orphan == .2f);
    CHECK(!unbound);
    CHECK(!e.audioHostValue(0));
    const HostValueEvent events[] = {{3, .515625f}, {5, .7f}};
    render(e, events);
    CHECK(e.audioHostValue(3) == .515625f);
    CHECK(e.audioHostValue(5) == .7f);
    e.requestStop();
    e.finishShutdownAfterAudioStopped();
    CHECK(!e.audioHostValue(3));
}

BESSEL_TEST(host_values_drive_real_gain_ramp_and_discrete_bypass, "host_control") {
    RealtimeEngine e;
    RigService service(e, [](auto task) { task(); });
    CHECK(service.beginPreset(hostPreset(), {}, 1).outcome == RequestOutcome::accepted);
    render(e);
    const HostValueEvent gain[] = {{3, .5625f}}; // -16 + 32 * .5625 = 2.
    auto block = render(e, gain);
    for (std::size_t i = 0; i < 64; ++i)
        CHECK_NEAR(block.samples[i], 1 + float(i + 1) / 64, 1e-6);
    CHECK_NEAR(block.samples[127], 2, 0);
    const HostValueEvent bypass[] = {{4, .75f}};
    block = render(e, bypass);
    for (float v : block.samples)
        CHECK_NEAR(v, 1, 0);
    const HostValueEvent enable[] = {{4, .25f}};
    CHECK_NEAR(render(e, enable).samples[0], 2, 0);
    auto saved = e.readDawState();
    CHECK(saved && saved->applied.lastSequence == 0);
    CHECK(e.stats().invalidEvents == 0);
    CHECK(e.collectControlReceipts().empty());
}

BESSEL_TEST(host_values_preserve_host_priority_and_takeover_suspension, "host_control") {
    auto p = hostPreset();
    p.controls.scenes = {
        {"A", {}, {{"pedal", "expression", {{"g", "gain"}, 0, 8, 1}, "", TakeoverPolicy::pickup}}}};
    p.controls.defaultScene = "A";
    RealtimeEngine e;
    RigService service(e, [](auto task) { task(); });
    service.beginPreset(p, {}, 1);
    render(e);
    auto physical = command(e, 1, ControlCommandKind::physical, .9f);
    physical.id = "expression";
    CHECK(e.postControl(physical).outcome == ControlOutcome::accepted);
    auto manual = command(e, 2, ControlCommandKind::manual, 7);
    manual.address = {"g", "gain"};
    manual.explicitRelease = true;
    CHECK(e.postControl(manual).outcome == ControlOutcome::accepted);
    const HostValueEvent hosts[] = {{3, .59375f}}; // Physical gain 3.
    const ParameterEvent raw[] = {{"g", "gain", 9, 0}};
    const auto block = render(e, hosts, 128, raw);
    CHECK_NEAR(block.samples[127], 3, 0);
    const auto state = e.readDawState();
    CHECK(state && state->applied.state.bindings[0].state == TakeoverState::hostSuspended);
    CHECK(state->applied.lastSequence == 1);
    const auto receipts = e.collectControlReceipts();
    CHECK(receipts.size() == 2);
    CHECK(receipts[0].outcome == ControlOutcome::applied);
    CHECK(receipts[1].outcome == ControlOutcome::rejected);
    CHECK(e.stats().invalidEvents == 1);
}

BESSEL_TEST(host_values_unbound_and_invalid_identity_memory_have_distinct_outcomes,
            "host_control") {
    auto p = hostPreset();
    p.controls.hostSlots.push_back({7, {"missing", "gain"}, .1f, true, false});
    ControlLimits limits;
    limits.maxHostSlots = 8;
    auto c = prepare(p, limits);
    (void)c->takeEvents();
    const auto revision = c->revision();
    CHECK(c->applyHostValue({6, .4f}) == HostValueOutcome::unbound);
    CHECK(c->revision() == revision);
    CHECK(c->applyHostValue({7, .7f}) == HostValueOutcome::applied);
    CHECK(c->revision() == revision + 1);
    CHECK(c->lastSequence() == 0);
    CHECK(c->takeEvents().empty());
    const auto state = frame(*c);
    CHECK(state.document.hostSlots.size() == 3);
    CHECK(state.document.hostSlots[2].occupied && !state.document.hostSlots[2].targetValid);
    CHECK_NEAR(state.document.hostSlots[2].normalizedValue, .7f, 0);
    CHECK(state.document.hostSlots[2].address == ParameterAddress{"missing", "gain"});
    for (auto event : std::array<HostValueEvent, 6>{{{8, .5f},
                                                     {3, -.01f},
                                                     {3, 1.01f},
                                                     {3, std::numeric_limits<float>::quiet_NaN()},
                                                     {3, std::numeric_limits<float>::infinity()},
                                                     {6, -.1f}}})
        CHECK(c->applyHostValue(event) == HostValueOutcome::rejected);
    CHECK(c->revision() == revision + 1);
    CHECK_NEAR(frame(*c).document.hostSlots[0].normalizedValue, .53125f, 0);
}

BESSEL_TEST(host_values_revision_exhaustion_rejects_without_mutation, "host_control") {
    auto p = hostPreset();
    auto initial = prepare(p);
    CHECK(initial->applyHostValue({3, .5625f}) == HostValueOutcome::applied);
    auto saved = frame(*initial);
    saved.controlRevision = std::numeric_limits<std::uint64_t>::max();
    saved.lastSequence = 42;
    auto result = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::restoreDaw, saved);
    CHECK(result);
    auto &c = *result.control;
    c.activate(2, nullptr);
    (void)c.takeEvents();
    CHECK(c.applyHostValue({3, .9f}) == HostValueOutcome::rejected);
    CHECK(c.applyHostValue({6, .2f}) == HostValueOutcome::rejected);
    CHECK(c.revision() == std::numeric_limits<std::uint64_t>::max());
    CHECK(c.lastSequence() == 42);
    CHECK(c.takeEvents().empty());
    CHECK_NEAR(frame(c).document.hostSlots[0].normalizedValue, .5625f, 0);
}

BESSEL_TEST(host_values_apply_after_same_rig_commit_to_new_actual_mapping, "host_control") {
    RealtimeEngine e;
    RigService service(e, [](auto task) { task(); });
    service.beginPreset(hostPreset(), {}, 1);
    render(e);
    auto next = hostPreset();
    auto h = node("h", "gain");
    h.gain = .5f;
    next.graph.nodes.insert(next.graph.nodes.end() - 1, h);
    next.graph.connections = {wire("i", "g"), wire("g", "h"), wire("h", "o")};
    next.controls.hostSlots[0].address = {"h", "gain"};
    const auto pending = service.beginPreset(next, {}, 2, RigLoadMode::sameRigEdit, {}, true);
    CHECK(pending.outcome == RequestOutcome::accepted);
    const HostValueEvent hosts[] = {{3, .5625f}};
    const auto block = render(e, hosts);
    CHECK(block.applied.requestId == pending.ticket.requestId);
    CHECK(block.applied.generation == 2);
    CHECK_NEAR(block.samples[127], 2, 0);
    const auto state = e.readDawState();
    CHECK(state && state->applied.document.hostSlots[0].address == ParameterAddress{"h", "gain"});
    CHECK_NEAR(state->applied.document.hostSlots[0].normalizedValue, .5625f, 0);
}

BESSEL_TEST(host_values_zero_invalid_and_stopped_blocks_never_consume, "host_control") {
    RealtimeEngine e;
    RigService service(e, [](auto task) { task(); });
    auto pending = service.beginPreset(hostPreset(), {}, 1);
    const HostValueEvent hosts[] = {{3, .5625f}};
    CHECK(render(e, hosts, 0).applied.requestId == 0);
    CHECK(render(e, hosts, 128, {}, true).applied.requestId == 0);
    const auto original = render(e).applied;
    CHECK(original.requestId == pending.ticket.requestId);
    CHECK(render(e, hosts, 0).applied.controlRevision == original.controlRevision);
    CHECK(render(e, hosts, 128, {}, true).applied.controlRevision == original.controlRevision);
    CHECK_NEAR(render(e).samples[127], 1, 0);
    e.requestStop();
    const auto stopped = render(e, hosts);
    CHECK(stopped.applied.requestId == original.requestId);
    CHECK(stopped.applied.controlRevision == original.controlRevision);
    CHECK_NEAR(stopped.samples[127], 0, 0);
    CHECK(e.stats().invalidEvents == 0);
    e.finishShutdownAfterAudioStopped();
}

BESSEL_TEST(host_values_bounded_excess_disabled_unbound_and_invalid_accounting, "host_control") {
    RealtimeOptions options;
    options.maxHostEvents = 2;
    RealtimeEngine e({}, options);
    RigService service(e, [](auto task) { task(); });
    service.beginPreset(hostPreset(), {}, 1);
    const auto initial = render(e).applied;
    const HostValueEvent hosts[] = {{3, .5625f}, {6, .8f}, {3, .9f}};
    const auto block = render(e, hosts);
    CHECK_NEAR(block.samples[127], 2, 0);
    CHECK(block.applied.controlRevision == initial.controlRevision + 1);
    CHECK(e.stats().invalidEvents == 1);
    const HostValueEvent invalid[] = {{128, .3f}, {3, std::numeric_limits<float>::quiet_NaN()}};
    CHECK(render(e, invalid).applied.controlRevision == block.applied.controlRevision);
    CHECK(e.stats().invalidEvents == 3);
    options.maxHostEvents = 0;
    RealtimeEngine disabled({}, options);
    RigService other(disabled, [](auto task) { task(); });
    other.beginPreset(hostPreset(), {}, 1);
    CHECK_NEAR(render(disabled, hosts).samples[127], 1, 0);
    CHECK(disabled.stats().invalidEvents == 3);
    options.maxHostEvents = 4097;
    bool rejected = false;
    try {
        RealtimeEngine invalidOptions({}, options);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    CHECK(rejected);
    options.maxHostEvents = 4096;
    RealtimeEngine bounded({}, options);
    CHECK(render(bounded).applied.requestId == 0);
}

BESSEL_TEST(host_values_legacy_and_empty_graph_reject_and_count_all, "host_control") {
    RealtimeEngine e;
    const HostValueEvent hosts[] = {{0, .2f}, {3, .5625f}};
    CHECK(render(e, hosts).applied.requestId == 0);
    CHECK(e.stats().invalidEvents == 2);
    auto rig = identity();
    const auto pending = e.beginRequest({1, {}, rig.rigId});
    auto plan = compileRig(rig, {}, {});
    CHECK(plan);
    CHECK(e.submitPrepared(pending.ticket, std::move(plan.plan)) == RequestOutcome::accepted);
    const auto block = render(e, hosts);
    CHECK_NEAR(block.samples[127], 1, 0);
    CHECK(e.stats().invalidEvents == 4);
    CHECK(block.applied.requestId == pending.ticket.requestId);
    CHECK(block.applied.generation == 1 && block.applied.controlRevision == 0);
}

BESSEL_TEST(audio_applied_tracks_actual_identity_revision_latency_and_tail, "host_control") {
    RealtimeEngine e;
    auto zero = render(e).applied;
    CHECK(zero.requestId == 0 && zero.generation == 0 && zero.controlRevision == 0 &&
          zero.latencyFrames == 0 && zero.tailFrames == 0);
    auto p = hostPreset();
    auto latency = node("lat", "latency");
    latency.algorithmLatencyFrames = 17;
    auto delay = node("delay", "delay");
    delay.delayFrames = 23;
    p.graph.nodes.insert(p.graph.nodes.end() - 1, latency);
    p.graph.nodes.insert(p.graph.nodes.end() - 1, delay);
    p.graph.connections = {wire("i", "g"), wire("g", "lat"), wire("lat", "delay"),
                           wire("delay", "o")};
    RigService service(e, [](auto task) { task(); });
    const auto pending = service.beginPreset(p, {}, 1);
    CHECK(render(e, {}, 0).applied.requestId == 0);
    const auto actual = render(e).applied;
    CHECK(actual.requestId == pending.ticket.requestId && actual.generation == 1);
    CHECK(actual.controlRevision == 1 && actual.latencyFrames == 17 && actual.tailFrames == 23);
    auto future = service.beginPreset(p, {}, 2, RigLoadMode::sameRigEdit);
    CHECK(future.outcome == RequestOutcome::accepted);
    CHECK(render(e, {}, 0).applied.requestId == actual.requestId);
    const HostValueEvent hosts[] = {{3, .5625f}};
    const auto next = render(e, hosts).applied;
    CHECK(next.requestId == future.ticket.requestId && next.generation == 2);
    CHECK(next.controlRevision == 3 && next.latencyFrames == 17 && next.tailFrames == 23);
    const auto state = e.readDawState();
    CHECK(state && state->applied.controlRevision == next.controlRevision);
}
