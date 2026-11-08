#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"
#include <iostream>
using namespace bessel;
int main() {
    RigPreset p;
    p.graph.rigId = "invalid-host-rebind";
    p.graph.nodes = {{"g", "utility.gain"}};
    p.controls.hostSlots = {{1, {"g", "gain"}, .5625f, true}};
    auto first = compileControl(p, makeBuiltinCatalog(p));
    if (!first) return 2;
    first.control->activate(1, nullptr);
    auto removed = p;
    removed.graph.nodes.clear();
    removed.controls.hostSlots.clear();
    auto gone = compileControl(removed, makeBuiltinCatalog(removed), {}, RigLoadMode::sameRigEdit);
    if (!gone || !gone.control->prepareTransition(*first.control).empty()) return 3;
    gone.control->activate(2, first.control.get());
    p.controls.hostSlots.clear();
    auto returned = compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::sameRigEdit);
    if (!returned || !returned.control->prepareTransition(*gone.control).empty()) return 4;
    returned.control->activate(3, gone.control.get());
    ControlCommand bind;
    bind.generation = 3;
    bind.sequence = 1;
    bind.kind = ControlCommandKind::bindHost;
    bind.hostSlot = 2;
    bind.address = {"g", "gain"};
    bind.value = .75f;
    auto result = returned.control->apply(bind);
    std::cout << "new slot bind applied=" << (result == ControlOutcome::applied) << '\n';
    if (result != ControlOutcome::applied) return 5;
    returned.control->publish();
    const auto frame = returned.control->snapshot();
    if (!frame) return 6;
    for (const auto &slot : frame->document.hostSlots)
        std::cout << "slot=" << slot.slot << " occupied=" << slot.occupied
                  << " targetValid=" << slot.targetValid << " address="
                  << slot.address.instanceId << '/' << slot.address.parameterId << '\n';
    auto encoded = encodeDawState(makeDawState(p, *frame));
    std::cout << "DAW encode=" << bool(encoded) << '\n';
    if (!encoded) return 7;
    auto decoded = decodeDawState(*encoded.value);
    if (!decoded) return 8;
    auto restore = compileControl(decoded.value->committed,
                                  makeBuiltinCatalog(decoded.value->committed), {},
                                  RigLoadMode::restoreDaw, decoded.value->applied);
    std::cout << "restoration compile=" << bool(restore) << '\n';
    for (const auto &d : restore.diagnostics) std::cout << d.code << ": " << d.message << '\n';
    return restore ? 0 : 1;
}
