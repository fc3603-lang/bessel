#include "bessel/application/rig_service.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_modules.hpp"
#include <array>

using namespace bessel;
using namespace bessel::test;
namespace {
RigPreset preset(float gain = .25f) {
    RigPreset p;
    p.graph = identity();
    p.graph.rigId = "controlled-rig";
    auto g = node("g", "gain");
    g.gain = gain;
    p.graph.nodes.insert(p.graph.nodes.begin() + 1, g);
    p.graph.connections = {wire("i", "g"), wire("g", "o")};
    p.controls.scenes = {{"A", {{{"g", "gain"}, gain}}, {}}, {"B", {{{"g", "gain"}, .75f}}, {}}};
    p.controls.defaultScene = "A";
    return p;
}
float render(RealtimeEngine &e, std::uint32_t frames = 128,
             std::span<const ParameterEvent> events = {}) {
    std::array<float, 128> in{}, out{};
    in.fill(1);
    const float *i[] = {in.data()};
    float *o[] = {out.data()};
    {
        AllocationProbe probe;
        e.process({i, o, frames}, events);
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    return frames ? out[frames - 1] : 0;
}
DawState saved(RealtimeEngine &e) {
    auto state = e.readDawState();
    CHECK(state);
    return *state;
}
float target(const DawState &s, std::string_view id = "g", std::string_view parameter = "gain") {
    for (const auto &p : s.applied.state.parameters)
        if (p.address == ParameterAddress{std::string(id), std::string(parameter)})
            return p.effectiveValue;
    CHECK(false);
    return 0;
}
const MacroReadback &macroState(const DawState &s) {
    CHECK(s.applied.state.macros.size() == 1);
    return s.applied.state.macros.front();
}
ControlCommand command(RealtimeEngine &e, std::uint64_t sequence, ControlCommandKind kind,
                       std::string id = {}, float value = 0) {
    ControlCommand c;
    c.generation = e.readApplied().generation;
    c.sequence = sequence;
    c.kind = kind;
    c.id = std::move(id);
    c.value = value;
    return c;
}
void post(RealtimeEngine &e, ControlCommand c) {
    CHECK(e.postControl(std::move(c)).outcome == ControlOutcome::accepted);
}
RigPreset performancePreset() {
    auto p = preset();
    p.controls.scenes[1].bindings = {
        {"expression", "pedal", {{"g", "gain"}, 0, 1, 1}, "", TakeoverPolicy::immediate}};
    p.controls.macros = {{"gain-macro", {{{"g", "gain"}, 0, 1, 1}}}};
    p.controls.stomps = {{"bypass", {{{"g", "bypass"}, 1}}, true}};
    return p;
}
} // namespace
BESSEL_TEST(controlled_service_acceptance_is_pending_and_owns_unresolved_document,
            "control_integration") {
    RealtimeEngine e;
    std::vector<RigService::Task> jobs;
    RigService service(e, [&](auto task) { jobs.push_back(std::move(task)); });
    const auto request = service.beginPreset(preset(), {}, 1);
    CHECK(request.outcome == RequestOutcome::accepted);
    CHECK(jobs.size() == 1);
    CHECK(e.readApplied().generation == 0);
    CHECK(!e.readDawState());
    const auto draft = service.readDraft(request.ticket);
    CHECK(draft);
    CHECK(draft->graph.rigId == "controlled-rig");
}
BESSEL_TEST(controlled_scene_atomicity_bounded_receipts_and_actual_audio, "control_integration") {
    RealtimeEngine e({}, {4, 2, 8, 4, 1});
    RigService service(e, [](auto task) { task(); });
    const auto request = service.beginPreset(preset(), {}, 1);
    CHECK(request.outcome == RequestOutcome::accepted);
    CHECK_NEAR(render(e), .25f, 1e-6);
    const auto initial = e.readDawState();
    CHECK(initial);
    ControlCommand scene;
    scene.generation = initial->applied.generation;
    scene.sequence = 1;
    scene.kind = ControlCommandKind::scene;
    scene.id = "B";
    auto accepted = e.postControl(scene);
    CHECK(accepted.outcome == ControlOutcome::accepted);
    scene.sequence = 2;
    CHECK(e.postControl(scene).outcome == ControlOutcome::busy);
    render(e, 0);
    CHECK(e.readDawState()->applied.controlRevision == initial->applied.controlRevision);
    CHECK_NEAR(render(e), .75f, 1e-6);
    const auto applied = e.readDawState();
    CHECK(applied->applied.generation == initial->applied.generation);
    CHECK(applied->applied.controlRevision > initial->applied.controlRevision);
    auto receipts = e.collectControlReceipts();
    CHECK(receipts.size() == 1);
    CHECK(receipts[0].ticket == accepted.ticket);
    CHECK(receipts[0].outcome == ControlOutcome::applied);
    CHECK(e.collectControlReceipts().empty());
    CHECK(e.postControl(scene).outcome == ControlOutcome::accepted);
}
BESSEL_TEST(controlled_preparing_save_and_commit_migrate_latest_scene_host_stomp_values,
            "control_integration") {
    RealtimeEngine e({}, {4, 2, 8, 8, 16});
    std::vector<RigService::Task> jobs;
    RigService service(e, [&](auto task) { jobs.push_back(std::move(task)); });
    CHECK(service.beginPreset(performancePreset(), {}, 1).outcome == RequestOutcome::accepted);
    jobs.back()();
    render(e);
    auto candidate = performancePreset();
    auto h = node("h", "gain");
    h.gain = .5f;
    candidate.graph.nodes.insert(candidate.graph.nodes.end() - 1, h);
    candidate.graph.connections = {wire("i", "g"), wire("g", "h"), wire("h", "o")};
    const auto request = service.beginPreset(candidate, {}, 2, RigLoadMode::sameRigEdit);
    CHECK(request.outcome == RequestOutcome::accepted);
    post(e, command(e, 1, ControlCommandKind::scene, "B"));
    post(e, command(e, 2, ControlCommandKind::physical, "pedal", .2f));
    auto macro = command(e, 3, ControlCommandKind::macro, "gain-macro", .6f);
    macro.explicitRelease = true;
    post(e, macro);
    auto host = command(e, 4, ControlCommandKind::bindHost, {}, .525f);
    host.address = {"g", "gain"};
    host.hostSlot = 7;
    post(e, host);
    CHECK_NEAR(render(e), .8f, 2e-6);
    auto before = saved(e);
    CHECK(before.applied.generation == 1);
    CHECK(before.committed.graph.nodes.size() == 3);
    const auto preparing =
        makeDawState(before.committed, before.applied, service.readDraft(request.ticket));
    auto bytes = encodeDawState(preparing);
    CHECK(bytes);
    auto decoded = decodeDawState(*bytes.value);
    CHECK(decoded);
    CHECK(decoded.value->committed.graph.nodes.size() == 3);
    CHECK(decoded.value->recoveryDraft->graph.nodes.size() == 4);
    jobs.back()(); // Prepared and queued before these final old-generation controls.
    host = command(e, 5, ControlCommandKind::hostValue, {}, .5625f);
    host.hostSlot = 7;
    post(e, host);
    post(e, command(e, 6, ControlCommandKind::stomp, "bypass", 1));
    CHECK_NEAR(render(e), .5f, 1e-6);
    auto after = saved(e);
    CHECK(after.applied.generation == 2);
    CHECK(after.applied.controlRevision > before.applied.controlRevision);
    CHECK(after.applied.state.sceneId == "B");
    CHECK_NEAR(target(after), 2, 1e-6);
    CHECK_NEAR(target(after, "g", "bypass"), 1, 0);
    CHECK_NEAR(target(after, "h"), .5f, 0);
    CHECK(after.applied.document.hostSlots[0].slot == 7);
    CHECK(macroState(after).hasValue);
    CHECK_NEAR(macroState(after).position, .6f, 1e-6);
    auto receipts = e.collectControlReceipts();
    CHECK(receipts.size() == 6);
    for (const auto &r : receipts)
        CHECK(r.outcome == ControlOutcome::applied);
    const auto rigSave = makePresetForSave(after.committed, after.applied);
    RealtimeEngine fresh;
    RigService reopen(fresh, [](auto task) { task(); });
    CHECK(reopen.beginRestore(after, {}, 1).outcome == RequestOutcome::accepted);
    CHECK_NEAR(render(fresh), .5f, 1e-6);
    CHECK(macroState(saved(fresh)).hasValue);
    CHECK_NEAR(macroState(saved(fresh)).position, .6f, 1e-6);
    RealtimeEngine ordinary;
    RigService import(ordinary, [](auto task) { task(); });
    CHECK(import.beginPreset(rigSave, {}, 1).outcome == RequestOutcome::accepted);
    CHECK_NEAR(render(ordinary), 1, 1e-6);
    CHECK(!macroState(saved(ordinary)).hasValue);
}
BESSEL_TEST(controlled_replacement_host_preservation_adoption_and_raw_ownership,
            "control_integration") {
    RealtimeEngine e;
    RigService service(e, [](auto task) { task(); });
    CHECK(service.beginPreset(preset(), {}, 1).outcome == RequestOutcome::accepted);
    render(e);
    auto host = command(e, 1, ControlCommandKind::bindHost, {}, .5625f);
    host.address = {"g", "gain"};
    host.hostSlot = 3;
    post(e, host);
    CHECK_NEAR(render(e), 2, 0);
    auto next = preset(.5f);
    next.graph.rigId = "another-rig";
    next.controls.hostSlots = {{3, {"g", "gain"}, .515625f, true}};
    CHECK(service.beginPreset(next, {}, 2).outcome == RequestOutcome::accepted);
    CHECK_NEAR(render(e), 2, 0);
    CHECK(saved(e).applied.document.hostSlots[0].normalizedValue == .5625f);
    CHECK(service.beginPreset(next, {}, 3, RigLoadMode::replaceRig, std::nullopt, true).outcome ==
          RequestOutcome::accepted);
    CHECK_NEAR(render(e), .5f, 0);
    const ParameterEvent raw[] = {{"g", "gain", 9, 17}};
    const auto invalid = e.stats().invalidEvents;
    CHECK_NEAR(render(e, 128, raw), .5f, 0);
    CHECK(e.stats().invalidEvents == invalid + 1);
    CHECK(e.postParameter(e.readApplied().generation, "g", "gain", 3, 2) ==
          RequestOutcome::accepted);
    CHECK_NEAR(render(e), .5f, 0);
    auto rejected = e.collectControlReceipts();
    CHECK(rejected.back().outcome == ControlOutcome::rejected);
}
BESSEL_TEST(controlled_compile_asset_version_and_schema_failures_preserve_audio_and_draft,
            "control_integration") {
    RealtimeEngine e;
    RigService service(e, [](auto task) { task(); });
    CHECK(service.beginPreset(preset(), {}, 1).outcome == RequestOutcome::accepted);
    render(e);
    for (std::uint64_t revision = 2; revision < 6; ++revision) {
        auto bad = preset(.9f);
        if (revision == 2)
            bad.graph.connections.push_back(wire("g", "g"));
        if (revision == 3)
            bad.assets = {
                {"g", "/private/tmp/bessel-m3-deliberately-missing-asset", std::string(64, '0')}};
        if (revision == 4)
            bad.schemaVersion = 100;
        if (revision == 5) {
            bad = *validatePreset(bad).value;
            bad.modules[1].algorithmVersion = 100;
        }
        const auto result = service.beginPreset(bad, {}, revision);
        CHECK(result.outcome == RequestOutcome::accepted);
        CHECK(service.readRequest(result.ticket).state == RequestState::rejected);
        CHECK(!service.readRequest(result.ticket).diagnostics.empty());
        CHECK(service.readDraft(result.ticket));
        CHECK_NEAR(render(e), .25f, 0);
        CHECK(e.readApplied().generation == 1);
        e.collectRetired();
    }
    RealtimeEngine fresh;
    RigService empty(fresh, [](auto task) { task(); });
    auto bad = preset();
    bad.schemaVersion = 100;
    const auto first = empty.beginPreset(bad, {}, 1);
    CHECK(first.outcome == RequestOutcome::accepted);
    CHECK(empty.readRequest(first.ticket).state == RequestState::rejected);
    CHECK(empty.readDraft(first.ticket));
    CHECK_NEAR(render(fresh), 0, 0);
}
BESSEL_TEST(controlled_receipt_oom_and_shutdown_preserve_work_and_last_snapshot,
            "control_integration") {
    RealtimeEngine e({}, {3, 2, 8, 4, 2});
    RigService service(e, [](auto task) { task(); });
    service.beginPreset(preset(), {}, 1);
    render(e);
    post(e, command(e, 1, ControlCommandKind::scene, "B"));
    render(e);
    bool threw = false;
    {
        AllocationFailureScope failure;
        rejectAllocationsAtOrAbove = 1;
        try {
            e.collectControlReceipts();
        } catch (const std::bad_alloc &) {
            threw = true;
        }
    }
    CHECK(threw);
    CHECK(e.collectControlReceipts().size() == 1);
    CHECK(e.collectControlReceipts().empty());
    post(e, command(e, 2, ControlCommandKind::scene, "A"));
    e.requestStop();
    e.finishShutdownAfterAudioStopped();
    const auto receipts = e.collectControlReceipts();
    CHECK(receipts.size() == 1);
    CHECK(receipts[0].outcome == ControlOutcome::stopped);
    const auto state = e.readDawState();
    CHECK(state);
    CHECK(state->applied.state.sceneId == "B");
    CHECK(target(*state) == .75f);
}
BESSEL_TEST(controlled_deleted_target_keeps_invalid_host_identity_and_undo_adopts_valid_mapping,
            "control_integration") {
    auto p = preset();
    auto h = node("h", "gain");
    h.gain = .5f;
    p.graph.nodes.insert(p.graph.nodes.end() - 1, h);
    p.graph.connections = {wire("i", "g"), wire("g", "h"), wire("h", "o")};
    RealtimeEngine e;
    RigService service(e, [](auto task) { task(); });
    CHECK(service.beginPreset(p, {}, 1).outcome == RequestOutcome::accepted);
    render(e);
    auto host = command(e, 1, ControlCommandKind::bindHost, {}, .53125f);
    host.address = {"h", "gain"};
    host.hostSlot = 2;
    post(e, host);
    render(e);
    const auto undoState = saved(e);
    CHECK_NEAR(target(undoState, "h"), 1, 0);
    auto changed = p;
    changed.graph.nodes[2].instanceId = "new";
    changed.graph.nodes[2].gain = .6f;
    changed.graph.connections = {wire("i", "g"), wire("g", "new"), wire("new", "o")};
    CHECK(service.beginPreset(changed, {}, 2, RigLoadMode::sameRigEdit).outcome ==
          RequestOutcome::accepted);
    host = command(e, 2, ControlCommandKind::hostValue, {}, .5625f);
    host.hostSlot = 2;
    post(e, host);
    const ParameterEvent stale[] = {{"h", "gain", 10, 0}};
    CHECK_NEAR(render(e, 128, stale), .15f, 1e-6);
    const auto removed = saved(e);
    CHECK(removed.applied.document.hostSlots[0].address.instanceId == "h");
    CHECK(!removed.applied.document.hostSlots[0].targetValid);
    CHECK_NEAR(target(removed, "new"), .6f, 0);
    auto decoded = decodeDawState(*encodeDawState(removed).value);
    CHECK(decoded);
    CHECK(!decoded.value->applied.document.hostSlots[0].targetValid);
    const auto undo = makePresetForSave(undoState.committed, undoState.applied);
    CHECK(service.beginPreset(undo, {}, 3, RigLoadMode::sameRigEdit, std::nullopt, true).outcome ==
          RequestOutcome::accepted);
    CHECK_NEAR(render(e), .25f, 1e-6);
    CHECK(saved(e).applied.document.hostSlots[0].targetValid);
}
BESSEL_TEST(controlled_public_submission_rejects_mismatched_graph_and_parameter_semantics,
            "control_integration") {
    RealtimeEngine e;
    RigService service(e, [](auto task) { task(); });
    service.beginPreset(preset(), {}, 1);
    render(e);
    for (std::uint64_t revision = 2; revision < 4; ++revision) {
        auto p = preset();
        auto catalog = makeBuiltinCatalog(p);
        auto graph = p.graph;
        if (revision == 2)
            graph.nodes[1].gain = .9f;
        if (revision == 3)
            catalog[0].definition.maximum = 8;
        auto plan = compileRig(graph, {}, {});
        CHECK(plan);
        auto controls = compileControl(p, catalog);
        CHECK(controls);
        const auto request = e.beginRequest({revision, {}, p.graph.rigId});
        CHECK(request.outcome == RequestOutcome::accepted);
        CHECK(e.submitControlled(request.ticket, std::move(plan.plan),
                                 std::move(controls.control)) == RequestOutcome::rejected);
        CHECK_NEAR(render(e), .25f, 0);
        CHECK(e.readApplied().generation == 1);
        e.collectRetired();
    }
}
