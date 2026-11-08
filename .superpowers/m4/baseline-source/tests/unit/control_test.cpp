#include "bessel/control/control_runtime.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <atomic>
#include <thread>
#include <limits>
using namespace bessel;
namespace {
RigPreset rig() {
    RigPreset p;
    p.graph.rigId = "control-rig";
    p.graph.nodes = {{"g", "utility.gain"}, {"h", "utility.gain"}};
    p.controls.baseValues = {{{"g", "gain"}, 1}, {{"h", "gain"}, 2}};
    p.controls.scenes = {
        {"A", {{{"g", "gain"}, 2}}, {}},
        {"B",
         {{{"g", "gain"}, 4}},
         {{"pedal-g", "pedal", {{"g", "gain"}, 0, 10, 1}, "", TakeoverPolicy::pickup}}}};
    p.controls.defaultScene = "A";
    p.controls.stomps = {{"mute", {{{"g", "bypass"}, 1}}, true}};
    return p;
}
std::unique_ptr<PreparedControl> prep(RigPreset p = rig(),
                                      RigLoadMode mode = RigLoadMode::replaceRig,
                                      std::optional<ControlFrame> restore = {},
                                      bool adopt = false) {
    auto c = compileControl(p, makeBuiltinCatalog(p), {}, mode, std::move(restore), adopt);
    CHECK(c);
    c.control->activate(1, nullptr);
    c.control->publish();
    return std::move(c.control);
}
ControlCommand command(ControlCommandKind k, std::string id = {}, float value = 0) {
    ControlCommand c;
    c.kind = k;
    c.id = std::move(id);
    c.value = value;
    c.generation = 1;
    return c;
}
ControlCommand manual(float v, bool release = false, std::string node = "g",
                      std::string parameter = "gain") {
    auto c = command(ControlCommandKind::manual, {}, v);
    c.address = {std::move(node), std::move(parameter)};
    c.explicitRelease = release;
    return c;
}
ControlFrame frame(PreparedControl &p) {
    p.publish();
    auto f = p.snapshot();
    CHECK(f);
    return *f;
}
const ParameterReadback &param(const ControlFrame &f, std::string_view n = "g",
                               std::string_view p = "gain") {
    for (const auto &x : f.state.parameters)
        if (x.address.instanceId == n && x.address.parameterId == p)
            return x;
    throw std::runtime_error("missing readback");
}
float value(PreparedControl &p, std::string_view n = "g", std::string_view id = "gain") {
    return param(frame(p), n, id).effectiveValue;
}
void apply(PreparedControl &p, const ControlCommand &c) {
    CHECK(p.apply(c) == ControlOutcome::applied);
}
} // namespace
BESSEL_TEST(control_linear_units_endpoints_inverse_discrete_schema, "control") {
    auto p = rig();
    auto specs = makeBuiltinCatalog(p);
    CHECK(specs.size() == 4);
    const auto &d = specs[0].definition;
    CHECK(d.unit == "linear");
    CHECK(d.schemaVersion == 1);
    CHECK_NEAR(*normalizeParameter(d, -16), 0, 0);
    CHECK_NEAR(*normalizeParameter(d, 16), 1, 0);
    for (float v : {-16.f, -3.f, 0.f, 1.f, 16.f})
        CHECK_NEAR(*denormalizeParameter(d, *normalizeParameter(d, v)), v, 1e-6);
    CHECK(!normalizeParameter(d, 17));
    CHECK(!denormalizeParameter(d, -0.1f));
    CHECK(!normalizeParameter(specs[1].definition, .5f));
    specs[0].definition.schemaVersion = 2;
    CHECK(!compileControl(p, specs));
}
BESSEL_TEST(control_scene_pickup_crossing_anchor_manual_release_offline, "control") {
    auto c = prep();
    CHECK_NEAR(value(*c), 2, 0);
    apply(*c, command(ControlCommandKind::physical, "pedal", .1));
    const auto rev = c->revision();
    apply(*c, command(ControlCommandKind::scene, "B"));
    CHECK(c->generation() == 1);
    CHECK(c->revision() == rev + 1);
    CHECK_NEAR(value(*c), 4, 0);
    CHECK(frame(*c).state.bindings[0].state == TakeoverState::waiting);
    apply(*c, manual(6));
    CHECK_NEAR(frame(*c).state.bindings[0].anchor, 6, 0);
    apply(*c, command(ControlCommandKind::physical, "pedal", .5));
    CHECK_NEAR(value(*c), 6, 0);
    apply(*c, command(ControlCommandKind::physical, "pedal", .7));
    CHECK_NEAR(value(*c), 7, 1e-6);
    CHECK(c->apply(manual(3)) == ControlOutcome::rejected);
    CHECK_NEAR(value(*c), 7, 1e-6);
    apply(*c, manual(3, true));
    CHECK_NEAR(value(*c), 3, 0);
    apply(*c, command(ControlCommandKind::physical, "pedal", .9));
    CHECK_NEAR(value(*c), 3, 0);
    apply(*c, command(ControlCommandKind::scene, "B"));
    apply(*c, command(ControlCommandKind::physical, "pedal", .2));
    CHECK_NEAR(value(*c), 2, 1e-6);
    apply(*c, command(ControlCommandKind::disconnect, "pedal"));
    CHECK_NEAR(value(*c), 2, 1e-6);
    CHECK(frame(*c).state.bindings[0].state == TakeoverState::offline);
}
BESSEL_TEST(control_hold_requires_movement_immediate_uses_last_position, "control") {
    for (auto policy : {TakeoverPolicy::hold, TakeoverPolicy::immediate}) {
        auto p = rig();
        p.controls.scenes[1].bindings[0].takeover = policy;
        auto c = prep(p);
        apply(*c, command(ControlCommandKind::physical, "pedal", .8));
        apply(*c, command(ControlCommandKind::scene, "B"));
        CHECK_NEAR(value(*c), policy == TakeoverPolicy::hold ? 2 : 8, 1e-6);
        apply(*c, command(ControlCommandKind::physical, "pedal", .8));
        CHECK_NEAR(value(*c), policy == TakeoverPolicy::hold ? 2 : 8, 1e-6);
        apply(*c, command(ControlCommandKind::physical, "pedal", .9));
        CHECK_NEAR(value(*c), 9, 1e-6);
    }
}
BESSEL_TEST(control_scene_target_change_and_invalid_commands_are_atomic, "control") {
    auto p = rig();
    p.controls.scenes.push_back(
        {"C",
         {{{"h", "gain"}, 5}},
         {{"pedal-h", "pedal", {{"h", "gain"}, 0, 10, 1}, "", TakeoverPolicy::immediate}}});
    auto c = prep(p);
    apply(*c, command(ControlCommandKind::physical, "pedal", .3));
    apply(*c, command(ControlCommandKind::scene, "C"));
    CHECK_NEAR(value(*c, "h"), 3, 1e-6);
    CHECK_NEAR(value(*c), 1, 0);
    auto old = c->revision();
    CHECK(c->apply(command(ControlCommandKind::scene, "missing")) == ControlOutcome::rejected);
    CHECK(c->apply(manual(50)) == ControlOutcome::rejected);
    CHECK(c->apply(manual(3, false, "missing")) == ControlOutcome::rejected);
    CHECK(c->revision() == old);
    CHECK_NEAR(value(*c, "h"), 3, 1e-6);
}
BESSEL_TEST(control_macro_expansion_conflicts_and_atomic_fanout, "control") {
    auto p = rig();
    p.controls.macros = {{"both", {{{"g", "gain"}, 0, 10, 1}, {{"h", "gain"}, 0, 10, 1}}}};
    p.controls.scenes[1].bindings[0].macroId = "both";
    auto c = prep(p);
    auto r = c->revision();
    apply(*c, command(ControlCommandKind::macro, "both", .6));
    CHECK(c->revision() == r + 1);
    CHECK_NEAR(value(*c), 6, 1e-6);
    CHECK_NEAR(value(*c, "h"), 6, 1e-6);
    p.controls.scenes[1].bindings.push_back(
        {"duplicate", "other", {{"h", "gain"}, 0, 10, 1}, "", TakeoverPolicy::pickup});
    CHECK(!compileControl(p, makeBuiltinCatalog(p)));
    p = rig();
    p.controls.scenes[1].values[0].value = 12;
    CHECK(!compileControl(p, makeBuiltinCatalog(p)));
}
BESSEL_TEST(control_host_priority_stable_slot_manual_reject_and_scene_preserves, "control") {
    auto c = prep();
    auto b = command(ControlCommandKind::bindHost, {}, .75);
    b.hostSlot = 7;
    b.address = {"g", "gain"};
    apply(*c, b);
    CHECK_NEAR(value(*c), 8, 0);
    CHECK(c->apply(manual(1, true)) == ControlOutcome::rejected);
    apply(*c, command(ControlCommandKind::scene, "B"));
    CHECK_NEAR(value(*c), 8, 0);
    CHECK(frame(*c).state.bindings[0].state == TakeoverState::hostSuspended);
    apply(*c, command(ControlCommandKind::physical, "pedal", .2));
    CHECK_NEAR(value(*c), 8, 0);
    auto hv = command(ControlCommandKind::hostValue, {}, .5);
    hv.hostSlot = 7;
    apply(*c, hv);
    CHECK_NEAR(value(*c), 0, 0);
    b.address = {"h", "gain"};
    CHECK(c->apply(b) == ControlOutcome::rejected);
    auto release = command(ControlCommandKind::releaseHost);
    release.hostSlot = 7;
    apply(*c, release);
    CHECK(frame(*c).document.hostSlots.empty());
    CHECK_NEAR(value(*c), 4, 0);
}
BESSEL_TEST(control_stomp_temporary_reset_scene_and_legacy_event_smoothing, "control") {
    auto c = prep();
    (void)c->takeEvents();
    auto st = command(ControlCommandKind::stomp, "mute", 1);
    apply(*c, st);
    CHECK_NEAR(value(*c, "g", "bypass"), 1, 0);
    CHECK(frame(*c).state.stomps[0].active);
    CHECK(param(frame(*c), "g", "bypass").baseValue == 0);
    apply(*c, command(ControlCommandKind::scene, "A"));
    CHECK_NEAR(value(*c, "g", "bypass"), 0, 0);
    (void)c->takeEvents();
    ParameterEvent out;
    CHECK(c->applyParameter({"g", "gain", 3, 17}, out));
    CHECK(out.sampleOffset == 17);
    CHECK(out.rampFrames == 64);
    CHECK(out.value == 3);
    CHECK(c->takeEvents().empty());
}
BESSEL_TEST(control_limits_unknown_ids_bad_range_curve_and_versions, "control") {
    auto p = rig();
    auto catalog = makeBuiltinCatalog(p);
    CHECK(catalog.size() == 4);
    ControlLimits l;
    l.maxParameters = 1;
    CHECK(!compileControl(p, catalog, l));
    l = {};
    l.maxBindings = 0;
    CHECK(!compileControl(p, catalog, l));
    l = {};
    l.maxMetadataBytes = 32;
    CHECK(!compileControl(p, catalog, l));
    p.controls.scenes[1].bindings[0].target.curveExponent = 0;
    CHECK(!compileControl(p, catalog));
    p = rig();
    p.controls.baseValues[0].address.instanceId = "absent";
    CHECK(!compileControl(p, catalog));
    p = rig();
    p.controls.scenes[0].id = std::string(256, 'x');
    CHECK(!compileControl(p, catalog));
    p = rig();
    catalog[0].algorithmVersion = 2;
    CHECK(!compileControl(p, catalog));
}
BESSEL_TEST(control_same_rig_migrates_latest_values_scene_sources_and_stomp, "control") {
    auto p = rig();
    auto a = prep(p);
    auto r = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(r);
    CHECK(r.control->prepareTransition(*a).empty());
    apply(*a, command(ControlCommandKind::physical, "pedal", .1));
    apply(*a, command(ControlCommandKind::scene, "B"));
    apply(*a, command(ControlCommandKind::physical, "pedal", .8));
    apply(*a, command(ControlCommandKind::stomp, "mute", 1));
    r.control->activate(2, a.get());
    CHECK_NEAR(value(*r.control), 8, 1e-6);
    CHECK_NEAR(value(*r.control, "g", "bypass"), 1, 0);
    CHECK(frame(*r.control).state.sceneId == "B");
    CHECK(frame(*r.control).state.bindings[0].state == TakeoverState::acquired);
    auto old = manual(3, true);
    CHECK(r.control->acceptsPreviousGeneration(old, 1));
    p.graph.rigId = "different";
    auto bad = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(bad);
    CHECK(!bad.control->prepareTransition(*a).empty());
}
BESSEL_TEST(control_replacement_defaults_preserves_latest_host_or_explicit_adoption, "control") {
    auto a = prep();
    auto b = command(ControlCommandKind::bindHost, {}, .75);
    b.hostSlot = 9;
    b.address = {"g", "gain"};
    auto p = rig();
    p.controls.scenes[0].values[0].value = 5;
    auto r = compileControl(p, makeBuiltinCatalog(p));
    CHECK(r);
    CHECK(r.control->prepareTransition(*a).empty());
    apply(*a, b);
    r.control->activate(2, a.get());
    CHECK_NEAR(value(*r.control), 8, 0);
    CHECK(frame(*r.control).document.hostSlots[0].slot == 9);
    auto adopted = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::replaceRig, {}, true);
    CHECK(adopted);
    CHECK(adopted.control->prepareTransition(*a).empty());
    adopted.control->activate(3, a.get());
    CHECK_NEAR(value(*adopted.control), 5, 0);
    CHECK(frame(*adopted.control).document.hostSlots.empty());
}
BESSEL_TEST(control_restore_targets_and_physical_reconnect_policy, "control") {
    auto p = rig();
    auto a = prep(p);
    apply(*a, command(ControlCommandKind::physical, "pedal", .1));
    apply(*a, command(ControlCommandKind::scene, "B"));
    apply(*a, command(ControlCommandKind::physical, "pedal", .8));
    auto saved = frame(*a);
    auto c = prep(p, RigLoadMode::restoreDaw, saved);
    CHECK_NEAR(value(*c), 8, 1e-6);
    CHECK(!frame(*c).state.sources[0].connected);
    apply(*c, command(ControlCommandKind::physical, "pedal", .1));
    CHECK_NEAR(value(*c), 8, 1e-6);
    apply(*c, command(ControlCommandKind::physical, "pedal", .9));
    CHECK_NEAR(value(*c), 9, 1e-6);
}
BESSEL_TEST(control_audio_work_is_allocation_free_and_snapshots_are_atomic, "control") {
    auto p = rig();
    p.controls.macros = {{"both", {{{"g", "gain"}, 0, 10, 1}, {{"h", "gain"}, 0, 10, 1}}}};
    auto c = prep(p);
    auto cmd = command(ControlCommandKind::macro, "both", .5);
    apply(*c, cmd);
    c->publish();
    std::atomic<bool> done{false}, coherent{true};
    std::thread reader([&] {
        while (!done.load()) {
            auto f = c->snapshot();
            if (f &&
                (param(*f).effectiveValue != param(*f, "h").effectiveValue ||
                 f->state.macros.size() != 1 || !f->state.macros[0].hasValue ||
                 std::abs(f->state.macros[0].position * 10 - param(*f).effectiveValue) > 1e-5f))
                coherent = false;
        }
    });
    std::size_t allocations = 0, deallocations = 0;
    {
        test::AllocationProbe probe;
        realtime::Scope audio;
        for (unsigned i = 0; i < 10000; ++i) {
            cmd.value = float(i % 100) / 100;
            cmd.sequence = i + 1;
            c->beginBlock();
            (void)c->apply(cmd);
            (void)c->takeEvents();
            c->publish();
        }
        allocations = test::allocationCount;
        deallocations = test::deallocationCount;
    }
    done = true;
    reader.join();
    CHECK(coherent);
    CHECK(allocations == 0);
    CHECK(deallocations == 0);
    CHECK(frame(*c).lastSequence == 10000);
}
BESSEL_TEST(control_replacement_does_not_apply_discarded_preset_host_map, "control") {
    auto a = prep();
    auto p = rig();
    p.controls.hostSlots = {{4, {"g", "gain"}, 1, true}};
    auto r = compileControl(p, makeBuiltinCatalog(p));
    CHECK(r);
    CHECK(r.control->prepareTransition(*a).empty());
    r.control->activate(2, a.get());
    CHECK(frame(*r.control).document.hostSlots.empty());
    CHECK_NEAR(value(*r.control), 2, 0);
}
BESSEL_TEST(control_new_parameter_uses_active_scene_binding_on_migration, "control") {
    auto p = rig();
    auto a = prep(p);
    apply(*a, command(ControlCommandKind::physical, "pedal", .3));
    apply(*a, command(ControlCommandKind::scene, "B"));
    p.graph.nodes.push_back({"new", "utility.gain"});
    p.controls.scenes[1].values.push_back({{"new", "gain"}, 7});
    p.controls.scenes[1].bindings.push_back(
        {"new-binding", "pedal", {{"new", "gain"}, 0, 10, 1}, "", TakeoverPolicy::immediate});
    auto r = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(r);
    CHECK(r.control->prepareTransition(*a).empty());
    r.control->activate(2, a.get());
    CHECK_NEAR(value(*r.control, "new"), 3, 1e-6);
}
BESSEL_TEST(control_deleted_host_target_keeps_invalid_address_and_stale_manual_rejects, "control") {
    auto p = rig();
    auto a = prep(p);
    auto host = command(ControlCommandKind::bindHost, {}, .75);
    host.hostSlot = 5;
    host.address = {"h", "gain"};
    apply(*a, host);
    p.graph.nodes.pop_back();
    p.controls.baseValues.pop_back();
    auto r = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(r);
    CHECK(r.control->prepareTransition(*a).empty());
    r.control->activate(2, a.get());
    auto f = frame(*r.control);
    CHECK(f.document.hostSlots.size() == 1);
    CHECK(f.document.hostSlots[0].address.instanceId == "h");
    CHECK(!r.control->acceptsPreviousGeneration(manual(3, false, "h"), 1));
    auto update = command(ControlCommandKind::hostValue, {}, .2);
    update.hostSlot = 5;
    apply(*r.control, update);
    CHECK_NEAR(value(*r.control), 2, 0);
}
BESSEL_TEST(control_same_rig_binding_change_requires_reprepare_and_macro_redirect_survives_retire,
            "control") {
    auto p = rig();
    p.controls.macros = {{"both", {{{"g", "gain"}, 0, 10, 1}, {{"h", "gain"}, 0, 10, 1}}}};
    auto a = prep(p);
    auto altered = p;
    altered.controls.scenes[1].bindings[0].target.maximum = 12;
    auto bad = compileControl(altered, makeBuiltinCatalog(altered), {}, RigLoadMode::sameRigEdit);
    CHECK(bad);
    CHECK(!bad.control->prepareTransition(*a).empty());
    auto r = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(r);
    CHECK(r.control->prepareTransition(*a).empty());
    r.control->activate(2, a.get());
    a.reset();
    CHECK(r.control->acceptsPreviousGeneration(command(ControlCommandKind::macro, "both", .5), 1));
}
BESSEL_TEST(control_snapshot_allocation_failure_releases_pin_and_restore_stomp, "control") {
    auto c = prep();
    apply(*c, command(ControlCommandKind::stomp, "mute", 1));
    auto saved = frame(*c);
    auto restored = prep(rig(), RigLoadMode::restoreDaw, saved);
    CHECK_NEAR(value(*restored, "g", "bypass"), 1, 0);
    bool allocationFailed = false;
    {
        test::AllocationFailureScope scope;
        test::rejectAllocationsAtOrAbove = 1;
        try {
            (void)c->snapshot();
        } catch (const std::bad_alloc &) {
            allocationFailed = true;
        }
    }
    CHECK(allocationFailed);
    for (int i = 0; i < 10; ++i) {
        apply(*c, manual(float(i)));
        c->publish();
    }
    CHECK_NEAR(value(*c), 9, 0);
    saved.state.parameters[0].effectiveValue = 100;
    CHECK(!compileControl(rig(), makeBuiltinCatalog(rig()), {}, RigLoadMode::restoreDaw, saved));
}
BESSEL_TEST(control_pickup_initial_equality_acquires_and_offline_owner_needs_release, "control") {
    auto c = prep();
    apply(*c, command(ControlCommandKind::scene, "B"));
    apply(*c, command(ControlCommandKind::physical, "pedal", .4));
    CHECK(frame(*c).state.bindings[0].state == TakeoverState::acquired);
    apply(*c, command(ControlCommandKind::disconnect, "pedal"));
    CHECK(c->apply(manual(3)) == ControlOutcome::rejected);
    apply(*c, manual(3, true));
    CHECK_NEAR(value(*c), 3, 0);
}
BESSEL_TEST(control_macro_host_conflict_rejects_whole_fanout_and_new_mapping_rejects_migration,
            "control") {
    auto p = rig();
    p.controls.macros = {{"both", {{{"g", "gain"}, 0, 10, 1}, {{"h", "gain"}, 0, 10, 1}}}};
    auto c = prep(p);
    auto host = command(ControlCommandKind::bindHost, {}, .75);
    host.hostSlot = 5;
    host.address = {"h", "gain"};
    apply(*c, host);
    CHECK(c->apply(command(ControlCommandKind::macro, "both", .6)) == ControlOutcome::rejected);
    CHECK_NEAR(value(*c), 2, 0);
    CHECK_NEAR(value(*c, "h"), 8, 0);
    p.controls.scenes[0].bindings.push_back(
        {"new-owner", "new-source", {{"g", "gain"}, 0, 10, 1}, "", TakeoverPolicy::pickup});
    auto r = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(r);
    CHECK(!r.control->prepareTransition(*c).empty());
}
BESSEL_TEST(control_acquired_owner_survives_disconnect_until_explicit_release, "control") {
    auto c = prep();
    apply(*c, command(ControlCommandKind::physical, "pedal", .1));
    apply(*c, command(ControlCommandKind::scene, "B"));
    apply(*c, command(ControlCommandKind::physical, "pedal", .8));
    apply(*c, command(ControlCommandKind::disconnect, "pedal"));
    CHECK(c->apply(manual(3)) == ControlOutcome::rejected);
    CHECK_NEAR(value(*c), 8, 1e-6);
    apply(*c, manual(3, true));
    CHECK_NEAR(value(*c), 3, 0);
}
BESSEL_TEST(control_base_edits_preserve_all_scene_pickup_reachability, "control") {
    auto p = rig();
    p.controls.defaultScene.clear();
    p.controls.scenes[1].values.clear();
    auto c = prep(p);
    CHECK(c->apply(manual(12)) == ControlOutcome::rejected);
    CHECK_NEAR(value(*c), 1, 0);
    apply(*c, command(ControlCommandKind::scene, "B"));
    apply(*c, command(ControlCommandKind::physical, "pedal", .1));
    CHECK(c->apply(manual(12, true)) == ControlOutcome::rejected);
}
BESSEL_TEST(control_initial_hold_uses_saved_base_and_stale_source_wont_retarget_new_node,
            "control") {
    auto p = rig();
    p.controls.defaultScene = "B";
    p.controls.scenes[1].bindings[0].takeover = TakeoverPolicy::hold;
    p.controls.baseValues[0].value = 6;
    auto c = prep(p);
    CHECK_NEAR(value(*c), 6, 0);
    auto n = rig();
    auto old = prep(n);
    n.graph.nodes[0].instanceId = "new";
    n.controls.baseValues[0].address.instanceId = "new";
    n.controls.scenes[0].values[0].address.instanceId = "new";
    n.controls.scenes[1].values[0].address.instanceId = "new";
    n.controls.scenes[1].bindings[0].target.address.instanceId = "new";
    n.controls.stomps.clear();
    auto r = compileControl(n, makeBuiltinCatalog(n), {}, RigLoadMode::sameRigEdit);
    CHECK(r);
    CHECK(r.control->prepareTransition(*old).empty());
    r.control->activate(2, old.get());
    CHECK(!r.control->acceptsPreviousGeneration(command(ControlCommandKind::physical, "pedal", .5),
                                                1));
}
BESSEL_TEST(control_activation_migration_publish_and_raw_events_are_allocation_free, "control") {
    auto p = rig();
    auto old = prep(p);
    auto r = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(r);
    CHECK(r.control->prepareTransition(*old).empty());
    apply(*old, manual(5));
    std::size_t allocations = 0, deallocations = 0;
    bool routed = false;
    {
        test::AllocationProbe probe;
        realtime::Scope audio;
        r.control->activate(2, old.get());
        r.control->beginBlock();
        (void)r.control->takeEvents();
        ParameterEvent effective;
        routed = r.control->applyParameter({"g", "gain", 6, 12}, effective);
        r.control->publish();
        allocations = test::allocationCount;
        deallocations = test::deallocationCount;
    }
    CHECK(routed);
    CHECK(allocations == 0);
    CHECK(deallocations == 0);
    CHECK_NEAR(value(*r.control), 6, 0);
}
BESSEL_TEST(control_stomp_and_physical_bypass_overlap_rejected_before_audio, "control") {
    auto p = rig();
    p.controls.scenes[1].bindings.push_back(
        {"pedal-bypass", "pedal", {{"g", "bypass"}, 0, 1, 1}, "", TakeoverPolicy::immediate});
    CHECK(!compileControl(p, makeBuiltinCatalog(p)));
    p = rig();
    p.controls.macros = {{"bypass-macro", {{{"g", "bypass"}, 0, 1, 1}}}};
    p.controls.scenes[1].bindings.push_back(
        {"macro-bypass", "pedal", {}, "bypass-macro", TakeoverPolicy::immediate});
    CHECK(!compileControl(p, makeBuiltinCatalog(p)));
}
BESSEL_TEST(control_review_ignored_macro_target_metadata_is_bounded, "control") {
    auto p = rig();
    p.controls.macros = {{"m", {{{"g", "gain"}, 0, 10, 1}}}};
    auto &b = p.controls.scenes[1].bindings[0];
    b.macroId = "m";
    b.target.address.instanceId.assign(8 * 1024 * 1024, 'x');
    ControlLimits limits;
    limits.maxMetadataBytes = 1024 * 1024;
    CHECK(!compileControl(p, makeBuiltinCatalog(p), limits));
    b.target.address.instanceId.clear();
    b.target.address.parameterId.assign(256, 'y');
    CHECK(!compileControl(p, makeBuiltinCatalog(p), limits));
    b.target.address.parameterId.clear();
    CHECK(compileControl(p, makeBuiltinCatalog(p), limits));
}
BESSEL_TEST(control_review_same_rig_adopt_releases_old_host_and_retargets_slot, "control") {
    for (bool retarget : {false, true}) {
        auto p = rig();
        auto old = prep(p);
        auto host = command(ControlCommandKind::bindHost, {}, .75);
        host.hostSlot = 5;
        host.address = {"g", "gain"};
        apply(*old, host);
        if (retarget)
            p.controls.hostSlots = {{5, {"h", "gain"}, .625, true}};
        auto r = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit, {}, true);
        CHECK(r);
        CHECK(r.control->prepareTransition(*old).empty());
        r.control->activate(2, old.get());
        auto f = frame(*r.control);
        CHECK_NEAR(param(f).effectiveValue, 2, 0);
        CHECK(param(f).source == ControlSource::scene);
        CHECK(f.document.hostSlots.size() == (retarget ? 1 : 0));
        if (retarget) {
            CHECK_NEAR(param(f, "h").effectiveValue, 4, 0);
            CHECK(param(f, "h").source == ControlSource::host);
        }
    }
}
BESSEL_TEST(control_review_same_rig_adopt_reengages_physical_binding, "control") {
    auto p = rig();
    p.controls.scenes[1].bindings[0].takeover = TakeoverPolicy::immediate;
    auto old = prep(p);
    apply(*old, command(ControlCommandKind::physical, "pedal", .3));
    apply(*old, command(ControlCommandKind::scene, "B"));
    auto host = command(ControlCommandKind::bindHost, {}, .75);
    host.hostSlot = 5;
    host.address = {"g", "gain"};
    apply(*old, host);
    auto r = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit, {}, true);
    CHECK(r);
    CHECK(r.control->prepareTransition(*old).empty());
    r.control->activate(2, old.get());
    auto f = frame(*r.control);
    CHECK_NEAR(param(f).effectiveValue, 3, 1e-6);
    CHECK(param(f).source == ControlSource::physical);
    CHECK(f.state.bindings[0].state == TakeoverState::acquired);
}
BESSEL_TEST(control_review_semantically_invalid_host_stays_invalid_through_edit_and_restore,
            "control") {
    auto p = rig();
    p.controls.scenes[1].bindings.clear();
    auto old = prep(p);
    auto host = command(ControlCommandKind::bindHost, {}, .75);
    host.hostSlot = 5;
    host.address = {"g", "gain"};
    apply(*old, host);
    auto specs = makeBuiltinCatalog(p);
    specs[0].definition.unit = "changed-unit";
    auto changed = compileControl(p, specs, {}, RigLoadMode::sameRigEdit);
    CHECK(changed);
    CHECK(changed.control->prepareTransition(*old).empty());
    changed.control->activate(2, old.get());
    auto initial = frame(*changed.control);
    CHECK_NEAR(param(initial).effectiveValue, 2, 0);
    CHECK(!initial.document.hostSlots[0].targetValid);
    auto next = compileControl(p, specs, {}, RigLoadMode::sameRigEdit);
    CHECK(next);
    CHECK(next.control->prepareTransition(*changed.control).empty());
    next.control->activate(3, changed.control.get());
    auto saved = frame(*next.control);
    CHECK_NEAR(param(saved).effectiveValue, 2, 0);
    CHECK(!saved.document.hostSlots[0].targetValid);
    auto restored = compileControl(p, specs, {}, RigLoadMode::restoreDaw, saved);
    CHECK(restored);
    restored.control->activate(4, nullptr);
    CHECK_NEAR(value(*restored.control), 2, 0);
    CHECK(!frame(*restored.control).document.hostSlots[0].targetValid);
    auto update = command(ControlCommandKind::hostValue, {}, 1);
    update.hostSlot = 5;
    apply(*restored.control, update);
    CHECK_NEAR(value(*restored.control), 2, 0);
    auto release = command(ControlCommandKind::releaseHost);
    release.hostSlot = 5;
    apply(*restored.control, release);
    apply(*restored.control, host);
    CHECK(frame(*restored.control).document.hostSlots[0].targetValid);
    CHECK_NEAR(value(*restored.control), 8, 0);
}
BESSEL_TEST(control_review_deleted_host_target_reappearance_does_not_revalidate, "control") {
    auto p = rig();
    auto old = prep(p);
    auto host = command(ControlCommandKind::bindHost, {}, .75);
    host.hostSlot = 5;
    host.address = {"h", "gain"};
    apply(*old, host);
    auto removed = p;
    removed.graph.nodes.pop_back();
    removed.controls.baseValues.pop_back();
    auto a = compileControl(removed, makeBuiltinCatalog(removed), {}, RigLoadMode::sameRigEdit);
    CHECK(a);
    CHECK(a.control->prepareTransition(*old).empty());
    a.control->activate(2, old.get());
    CHECK(!frame(*a.control).document.hostSlots[0].targetValid);
    auto b = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(b);
    CHECK(b.control->prepareTransition(*a.control).empty());
    b.control->activate(3, a.control.get());
    CHECK_NEAR(value(*b.control, "h"), 2, 0);
    CHECK(!frame(*b.control).document.hostSlots[0].targetValid);
    p.controls.hostSlots = {{5, {"h", "gain"}, .75, true, true}};
    auto adopted = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit, {}, true);
    CHECK(adopted);
    CHECK(adopted.control->prepareTransition(*b.control).empty());
    adopted.control->activate(4, b.control.get());
    CHECK(frame(*adopted.control).document.hostSlots[0].targetValid);
    CHECK_NEAR(value(*adopted.control, "h"), 8, 0);
}
BESSEL_TEST(control_revision_exhaustion_rejects_commands_without_mutation, "control") {
    auto p = rig();
    auto original = prep(p);
    auto saved = frame(*original);
    saved.controlRevision = std::numeric_limits<std::uint64_t>::max();
    auto restored = prep(p, RigLoadMode::restoreDaw, saved);
    (void)restored->takeEvents();
    auto edit = manual(6);
    edit.sequence = 77;
    CHECK(restored->apply(edit) == ControlOutcome::rejected);
    CHECK(restored->apply(command(ControlCommandKind::scene, "B")) == ControlOutcome::rejected);
    auto f = frame(*restored);
    CHECK(f.controlRevision == saved.controlRevision);
    CHECK(f.lastSequence == saved.lastSequence);
    CHECK(f.state.sceneId == "A");
    CHECK_NEAR(param(f).effectiveValue, 2, 0);
    CHECK(restored->takeEvents().empty());
}
BESSEL_TEST(control_revision_exhaustion_rejects_raw_events_and_saturates_migration, "control") {
    auto p = rig();
    auto original = prep(p);
    auto saved = frame(*original);
    saved.controlRevision = std::numeric_limits<std::uint64_t>::max();
    auto restored = prep(p, RigLoadMode::restoreDaw, saved);
    (void)restored->takeEvents();
    ParameterEvent out{"sentinel", "gain", 7, 13, 0};
    CHECK(!restored->applyParameter({"g", "gain", 6, 9}, out));
    CHECK(out.instanceId == "sentinel");
    CHECK(out.value == 7);
    CHECK(restored->takeEvents().empty());
    auto next = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(next);
    CHECK(next.control->prepareTransition(*restored).empty());
    next.control->activate(2, restored.get());
    auto f = frame(*next.control);
    CHECK(f.generation == 2);
    CHECK(f.controlRevision == saved.controlRevision);
    CHECK_NEAR(param(f).effectiveValue, 2, 0);
}
namespace {
RigPreset macroRig() {
    auto p = rig();
    p.controls.macros = {{"both", {{{"g", "gain"}, 0, 10, 1}, {{"h", "gain"}, 0, 10, 1}}}};
    return p;
}
const MacroReadback &macroValue(const ControlFrame &f, std::string_view id = "both") {
    for (const auto &m : f.state.macros)
        if (m.id == id)
            return m;
    throw std::runtime_error("missing macro readback");
}
} // namespace
BESSEL_TEST(control_macro_position_readback_restore_and_failed_fanout_are_atomic, "control") {
    auto p = macroRig();
    auto c = prep(p);
    CHECK(!macroValue(frame(*c)).hasValue);
    apply(*c, command(ControlCommandKind::macro, "both", .6));
    auto saved = frame(*c);
    CHECK(macroValue(saved).hasValue);
    CHECK_NEAR(macroValue(saved).position, .6, 1e-6);
    CHECK_NEAR(param(saved).effectiveValue, 6, 1e-6);
    auto restored = prep(p, RigLoadMode::restoreDaw, saved);
    CHECK(macroValue(frame(*restored)).hasValue);
    CHECK_NEAR(macroValue(frame(*restored)).position, .6, 1e-6);
    auto host = command(ControlCommandKind::bindHost, {}, .75);
    host.hostSlot = 5;
    host.address = {"h", "gain"};
    apply(*c, host);
    const auto revision = c->revision();
    CHECK(c->apply(command(ControlCommandKind::macro, "both", .2)) == ControlOutcome::rejected);
    auto rejected = frame(*c);
    CHECK(c->revision() == revision);
    CHECK_NEAR(macroValue(rejected).position, .6, 1e-6);
    CHECK_NEAR(param(rejected).effectiveValue, 6, 1e-6);
    CHECK_NEAR(param(rejected, "h").effectiveValue, 8, 0);
}
BESSEL_TEST(control_macro_position_migrates_latest_compatible_id_only, "control") {
    auto p = macroRig();
    auto old = prep(p);
    apply(*old, command(ControlCommandKind::macro, "both", .2));
    p.controls.macros.insert(p.controls.macros.begin(), {"fresh", {{{"h", "gain"}, 0, 10, 1}}});
    auto next = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(next);
    CHECK(next.control->prepareTransition(*old).empty());
    apply(*old, command(ControlCommandKind::macro, "both", .7));
    std::size_t allocations = 0, deallocations = 0;
    {
        test::AllocationProbe probe;
        realtime::Scope audio;
        next.control->activate(2, old.get());
        next.control->publish();
        allocations = test::allocationCount;
        deallocations = test::deallocationCount;
    }
    CHECK(allocations == 0);
    CHECK(deallocations == 0);
    old.reset();
    auto f = frame(*next.control);
    CHECK(macroValue(f).hasValue);
    CHECK_NEAR(macroValue(f).position, .7, 1e-6);
    CHECK(!macroValue(f, "fresh").hasValue);
    auto replacement = compileControl(p, makeBuiltinCatalog(p));
    CHECK(replacement);
    CHECK(replacement.control->prepareTransition(*next.control).empty());
    replacement.control->activate(3, next.control.get());
    CHECK(!macroValue(frame(*replacement.control)).hasValue);
    p.controls.macros[1].targets[0].maximum = 8;
    auto changed = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    CHECK(changed);
    CHECK(changed.control->prepareTransition(*next.control).empty());
    changed.control->activate(4, next.control.get());
    CHECK(!macroValue(frame(*changed.control)).hasValue);
}
BESSEL_TEST(control_physical_macro_position_remembers_source_and_host_suspension, "control") {
    auto p = macroRig();
    p.controls.scenes[1].bindings[0].macroId = "both";
    auto c = prep(p);
    CHECK(!macroValue(frame(*c)).hasValue);
    apply(*c, command(ControlCommandKind::physical, "pedal", .1));
    CHECK(!macroValue(frame(*c)).hasValue);
    apply(*c, command(ControlCommandKind::scene, "B"));
    auto engaged = frame(*c);
    CHECK(macroValue(engaged).hasValue);
    CHECK_NEAR(macroValue(engaged).position, .1, 1e-6);
    CHECK_NEAR(param(engaged).effectiveValue, 4, 0);
    auto host = command(ControlCommandKind::bindHost, {}, .75);
    host.hostSlot = 5;
    host.address = {"g", "gain"};
    apply(*c, host);
    apply(*c, command(ControlCommandKind::physical, "pedal", .3));
    auto moved = frame(*c);
    CHECK_NEAR(macroValue(moved).position, .3, 1e-6);
    CHECK_NEAR(param(moved).effectiveValue, 8, 0);
}
BESSEL_TEST(control_macro_restore_rejects_invalid_readback_and_defaults_omitted, "control") {
    auto p = macroRig();
    auto c = prep(p);
    auto saved = frame(*c);
    CHECK(saved.state.macros.size() == 1);
    auto omitted = saved;
    omitted.state.macros.clear();
    auto restored = prep(p, RigLoadMode::restoreDaw, omitted);
    CHECK(!macroValue(frame(*restored)).hasValue);
    for (int kind = 0; kind < 5; ++kind) {
        auto bad = saved;
        bad.state.macros[0] = {"both", .5, true};
        if (kind == 0)
            bad.state.macros[0].id = "missing";
        if (kind == 1)
            bad.state.macros.push_back(bad.state.macros[0]);
        if (kind == 2)
            bad.state.macros[0].position = std::numeric_limits<float>::quiet_NaN();
        if (kind == 3)
            bad.state.macros[0].position = -.1;
        if (kind == 4) {
            bad.state.macros[0].position = 1.1;
            bad.state.macros[0].hasValue = false;
        }
        CHECK(!compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::restoreDaw, bad));
    }
}
BESSEL_TEST(control_invalid_host_history_and_new_valid_slot_restore_together, "control") {
    const auto full = rig();
    auto current = prep(full);
    auto transition = [&](const RigPreset &next) {
        auto result = compileControl(next, makeBuiltinCatalog(next), {}, RigLoadMode::sameRigEdit);
        CHECK(result);
        CHECK(result.control->prepareTransition(*current).empty());
        result.control->activate(current->generation() + 1, current.get());
        current = std::move(result.control);
    };
    auto removed = full;
    removed.graph.nodes.erase(removed.graph.nodes.begin());
    removed.controls.baseValues.erase(removed.controls.baseValues.begin());
    for (auto &scene : removed.controls.scenes) {
        scene.values.clear();
        scene.bindings.clear();
    }
    removed.controls.stomps.clear();
    for (std::uint32_t slot = 1; slot <= 3; ++slot) {
        auto bind = command(ControlCommandKind::bindHost, {}, .5f + slot * .125f);
        bind.hostSlot = slot;
        bind.address = {"g", "gain"};
        apply(*current, bind);
        if (slot < 3) {
            transition(removed);
            transition(full);
        }
    }
    const auto saved = frame(*current);
    CHECK(saved.document.hostSlots.size() == 3);
    CHECK(!saved.document.hostSlots[0].targetValid);
    CHECK(!saved.document.hostSlots[1].targetValid);
    CHECK(saved.document.hostSlots[2].targetValid);
    CHECK_NEAR(param(saved).effectiveValue, 12, 0);
    auto restored = prep(full, RigLoadMode::restoreDaw, saved);
    const auto reopened = frame(*restored);
    CHECK(reopened.document.hostSlots.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(reopened.document.hostSlots[i].slot == i + 1);
        CHECK(reopened.document.hostSlots[i].address == ParameterAddress{"g", "gain"});
        CHECK(reopened.document.hostSlots[i].targetValid == (i == 2));
    }
    auto update = command(ControlCommandKind::hostValue, {}, 0);
    update.hostSlot = 1;
    apply(*restored, update);
    CHECK_NEAR(value(*restored), 12, 0);
    update.hostSlot = 3;
    apply(*restored, update);
    CHECK_NEAR(value(*restored), -16, 0);
}
BESSEL_TEST(control_host_duplicate_checks_only_resolved_valid_owners_but_always_slot_ids,
            "control") {
    auto p = rig();
    p.controls.hostSlots = {{1, {"g", "gain"}, .5f, true, true},
                            {2, {"g", "gain"}, .75f, true, true}};
    CHECK(!compileControl(p, makeBuiltinCatalog(p)));
    p.controls.hostSlots[0].targetValid = false;
    auto c = prep(p);
    CHECK_NEAR(value(*c), 8, 0);
    CHECK(!frame(*c).document.hostSlots[0].targetValid);
    p.controls.hostSlots[1].slot = 1;
    p.controls.hostSlots[1].targetValid = false;
    CHECK(!compileControl(p, makeBuiltinCatalog(p)));
    p.controls.hostSlots = {{1, {"missing", "gain"}, .5f, true, true},
                            {2, {"missing", "gain"}, .75f, true, true}};
    auto unresolved = prep(p);
    const auto normalized = frame(*unresolved);
    CHECK(normalized.document.hostSlots.size() == 2);
    CHECK(!normalized.document.hostSlots[0].targetValid);
    CHECK(!normalized.document.hostSlots[1].targetValid);
    CHECK_NEAR(param(normalized).effectiveValue, 2, 0);
}
