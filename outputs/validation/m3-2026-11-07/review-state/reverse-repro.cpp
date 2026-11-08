#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"
#include <iostream>
using namespace bessel;
int main() {
  RigPreset p;
  p.graph.rigId="reverse-range";
  p.graph.nodes={{"g","utility.gain"}};
  p.controls.scenes={{"A",{}, {
      {"binding","pedal",{{"g","gain"},2,0,1},"",TakeoverPolicy::immediate}
  }}};
  p.controls.defaultScene="A";
  auto c=compileControl(p,makeBuiltinCatalog(p));
  std::cout << "production control compile=" << bool(c) << '\n';
  if (!c) return 2;
  c.control->activate(1,nullptr);
  ControlCommand command;
  command.generation=1;
  command.sequence=1;
  command.kind=ControlCommandKind::physical;
  command.id="pedal";
  command.value=.25f;
  auto outcome=c.control->apply(command);
  std::cout << "physical applied=" << (outcome==ControlOutcome::applied) << '\n';
  c.control->publish();
  auto frame=c.control->snapshot();
  if (!frame) return 3;
  for (const auto& r:frame->state.parameters)
    if (r.address.parameterId=="gain") std::cout << "reverse mapped gain=" << r.effectiveValue << " expected=1.5\n";
  auto preset=encodePreset(makePresetForSave(p,*frame));
  auto daw=encodeDawState(makeDawState(p,*frame));
  std::cout << "preset encode=" << bool(preset) << " DAW encode=" << bool(daw) << '\n';
  for(const auto& d:preset.diagnostics)std::cout << d.code << ": " << d.message << '\n';
  return preset&&daw?0:1;
}
