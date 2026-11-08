#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"
#include <iostream>
using namespace bessel;
int main() {
  RigPreset p;
  p.graph.rigId="slash-identities";
  p.graph.nodes={{"x/y","utility.gain"},{"y","utility.gain"}};
  p.controls.scenes={{"A",{}, {
      {"a","pedal1",{{"x/y","gain"},0,2,1},"",TakeoverPolicy::pickup},
      {"a/x","pedal2",{{"y","gain"},0,2,1},"",TakeoverPolicy::pickup}
  }}};
  p.controls.defaultScene="A";
  auto preset=encodePreset(p);
  std::cout << "valid preset encode=" << bool(preset) << '\n';
  auto c=compileControl(p,makeBuiltinCatalog(p));
  std::cout << "production control compile=" << bool(c) << '\n';
  if (!c) return 2;
  c.control->activate(1,nullptr); c.control->publish();
  auto frame=c.control->snapshot();
  if (!frame) return 3;
  for (const auto& b:frame->state.bindings)
    std::cout << "binding tuple=(" << b.bindingId << "," << b.address.instanceId << "," << b.address.parameterId << ")\n";
  auto daw=encodeDawState(makeDawState(p,*frame));
  std::cout << "DAW encode=" << bool(daw) << '\n';
  for(const auto& d:daw.diagnostics)std::cout << d.code << ": " << d.message << '\n';
  return daw?0:1;
}
