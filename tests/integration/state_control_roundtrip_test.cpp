#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/test_harness.hpp"
#include <algorithm>
using namespace bessel;
namespace {
RigPreset slashIdentities() {
    RigPreset p;
    p.graph.rigId = "slash-identities";
    p.graph.nodes = {{"x/y", "utility.gain"}, {"y", "utility.gain"}};
    p.controls.scenes = {
        {"A",
         {},
         {{"a", "pedal1", {{"x/y", "gain"}, 0, 2, 1}, "", TakeoverPolicy::pickup},
          {"a/x", "pedal2", {{"y", "gain"}, 0, 2, 1}, "", TakeoverPolicy::pickup}}}};
    p.controls.defaultScene = "A";
    return p;
}
ControlFrame publishedFrame(const RigPreset &p) {
    auto compiled = compileControl(p, makeBuiltinCatalog(p));
    CHECK(compiled);
    compiled.control->activate(41, nullptr);
    compiled.control->publish();
    auto frame = compiled.control->snapshot();
    CHECK(frame);
    return *frame;
}
void checkReadback(const ControlFrame &actual, const ControlFrame &expected) {
    CHECK(actual.generation == expected.generation);
    CHECK(actual.controlRevision == expected.controlRevision);
    CHECK(actual.lastSequence == expected.lastSequence);
    CHECK(actual.state.sceneId == expected.state.sceneId);
    CHECK(actual.state.bindings.size() == expected.state.bindings.size());
    for (std::size_t i = 0; i < actual.state.bindings.size(); ++i) {
        const auto &a = actual.state.bindings[i];
        const auto &e = expected.state.bindings[i];
        CHECK(a.bindingId == e.bindingId);
        CHECK(a.address == e.address);
        CHECK(a.state == e.state);
        CHECK(a.anchor == e.anchor);
        CHECK(a.lastPosition == e.lastPosition);
    }
    CHECK(actual.state.macros.size() == expected.state.macros.size());
    for (std::size_t i = 0; i < actual.state.macros.size(); ++i) {
        const auto &a = actual.state.macros[i];
        const auto &e = expected.state.macros[i];
        CHECK(a.id == e.id);
        CHECK(a.position == e.position);
        CHECK(a.hasValue == e.hasValue);
    }
    CHECK(actual.state.parameters.size() == expected.state.parameters.size());
    for (std::size_t i = 0; i < actual.state.parameters.size(); ++i) {
        const auto &a = actual.state.parameters[i];
        const auto &e = expected.state.parameters[i];
        CHECK(a.address == e.address);
        CHECK(a.baseValue == e.baseValue);
        CHECK(a.effectiveValue == e.effectiveValue);
        CHECK(a.sceneValue == e.sceneValue);
        CHECK(a.source == e.source);
    }
}
void reverseRoundtrip(bool macro) {
    RigPreset p;
    p.graph.rigId = macro ? "reverse-macro" : "reverse-direct";
    p.graph.nodes = {{"g", "utility.gain"}};
    BindingTarget target{{"g", "gain"}, 2, 0, 1};
    p.controls.scenes = {{"A", {}, {{"binding", "pedal", target, "", TakeoverPolicy::immediate}}}};
    p.controls.defaultScene = "A";
    if (macro) {
        p.controls.macros = {{"reverse", {target}}};
        p.controls.scenes[0].bindings[0].macroId = "reverse";
        p.controls.scenes[0].bindings[0].target = {};
    }
    auto compiled = compileControl(p, makeBuiltinCatalog(p));
    CHECK(compiled);
    compiled.control->activate(41, nullptr);
    ControlCommand command;
    command.generation = 41;
    command.sequence = 1;
    command.kind = ControlCommandKind::physical;
    command.id = "pedal";
    command.value = .25f;
    CHECK(compiled.control->apply(command) == ControlOutcome::applied);
    compiled.control->publish();
    auto frame = compiled.control->snapshot();
    CHECK(frame);
    auto gain =
        std::find_if(frame->state.parameters.begin(), frame->state.parameters.end(),
                     [](const auto &r) { return r.address == ParameterAddress{"g", "gain"}; });
    CHECK(gain != frame->state.parameters.end());
    CHECK_NEAR(gain->effectiveValue, 1.5f, 1e-6f);
    if (macro) {
        CHECK(frame->state.macros.size() == 1);
        CHECK(frame->state.macros[0].id == "reverse");
        CHECK(frame->state.macros[0].position == .25f);
        CHECK(frame->state.macros[0].hasValue);
    }

    auto presetBytes = encodePreset(makePresetForSave(p, *frame));
    CHECK(presetBytes);
    auto preset = decodePreset(*presetBytes.value);
    CHECK(preset);
    const auto &savedTarget = macro ? preset.value->controls.macros[0].targets[0]
                                    : preset.value->controls.scenes[0].bindings[0].target;
    CHECK(savedTarget.address == target.address);
    CHECK(savedTarget.minimum == 2);
    CHECK(savedTarget.maximum == 0);
    CHECK(savedTarget.curveExponent == 1);
    CHECK(encodePreset(*preset.value).value == presetBytes.value);
    auto dawBytes = encodeDawState(makeDawState(p, *frame));
    CHECK(dawBytes);
    auto daw = decodeDawState(*dawBytes.value);
    CHECK(daw);
    checkReadback(daw.value->applied, *frame);
    CHECK(encodeDawState(*daw.value).value == dawBytes.value);
    auto restored = compileControl(daw.value->committed, makeBuiltinCatalog(daw.value->committed),
                                   {}, RigLoadMode::restoreDaw, daw.value->applied);
    CHECK(restored);
    restored.control->activate(42, nullptr);
    restored.control->publish();
    auto restoredFrame = restored.control->snapshot();
    CHECK(restoredFrame);
    auto restoredGain =
        std::find_if(restoredFrame->state.parameters.begin(), restoredFrame->state.parameters.end(),
                     [](const auto &r) { return r.address == ParameterAddress{"g", "gain"}; });
    CHECK(restoredGain != restoredFrame->state.parameters.end());
    CHECK_NEAR(restoredGain->effectiveValue, 1.5f, 1e-6f);
}
} // namespace
BESSEL_TEST(state_binding_identity_tuple_roundtrips_production_frame, "state") {
    auto p = slashIdentities();
    CHECK(encodePreset(p));
    auto frame = publishedFrame(p);
    CHECK(frame.state.bindings.size() == 2);
    CHECK(frame.state.bindings[0].bindingId == "a");
    CHECK(frame.state.bindings[0].address.instanceId == "x/y");
    CHECK(frame.state.bindings[1].bindingId == "a/x");
    CHECK(frame.state.bindings[1].address.instanceId == "y");
    auto bytes = encodeDawState(makeDawState(p, frame));
    CHECK(bytes);
    auto decoded = decodeDawState(*bytes.value);
    CHECK(decoded);
    checkReadback(decoded.value->applied, frame);
    CHECK(encodeDawState(*decoded.value).value == bytes.value);
}
BESSEL_TEST(state_binding_identity_exact_duplicates_and_invalid_components_reject, "state") {
    auto p = slashIdentities();
    auto frame = publishedFrame(p);
    frame.state.bindings.resize(1);
    auto duplicate = makeDawState(p, frame);
    duplicate.applied.state.bindings.push_back(frame.state.bindings.front());
    auto result = encodeDawState(duplicate);
    CHECK(!result);
    CHECK(result.diagnostics[0].message == "duplicate applied binding identity");
    for (unsigned component = 0; component < 3; ++component) {
        for (const auto &invalid : {std::string{}, std::string("bad\0id", 6)}) {
            auto bad = makeDawState(p, frame);
            auto &binding = bad.applied.state.bindings[0];
            auto &id = component == 0   ? binding.bindingId
                       : component == 1 ? binding.address.instanceId
                                        : binding.address.parameterId;
            id = invalid;
            auto encoded = encodeDawState(bad);
            CHECK(!encoded);
            CHECK(encoded.diagnostics[0].message == "invalid applied binding identity");
        }
    }
}
BESSEL_TEST(state_reverse_direct_binding_production_frame_roundtrip, "state") {
    reverseRoundtrip(false);
}
BESSEL_TEST(state_reverse_macro_binding_production_frame_roundtrip, "state") {
    reverseRoundtrip(true);
}
