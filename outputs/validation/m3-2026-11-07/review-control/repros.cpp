#include "bessel/control/control_runtime.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace bessel;
RigPreset rig() {
    RigPreset p; p.graph.rigId="review"; p.graph.nodes={{"g","utility.gain"}};
    p.controls.baseValues={{{"g","gain"},1}};
    p.controls.scenes={{"A",{{{"g","gain"},2}}, {}}};p.controls.defaultScene="A";return p;
}
std::unique_ptr<PreparedControl> ready(RigPreset p, const std::vector<ParameterSpec>& specs,
    RigLoadMode mode=RigLoadMode::replaceRig, PreparedControl* prior=nullptr, bool adopt=false,
    std::optional<ControlFrame> frame={}) {
    auto r=compileControl(p,specs,{},mode,frame,adopt);
    if(!r)throw std::runtime_error("compile rejected");
    if(prior&&!r.control->prepareTransition(*prior).empty())throw std::runtime_error("transition rejected");
    r.control->activate(prior?prior->generation()+1:1,prior);return std::move(r.control);
}
ControlFrame frame(PreparedControl& c) {c.publish();return *c.snapshot();}
float gain(PreparedControl& c) {return frame(c).state.parameters[0].effectiveValue;}
void bind(PreparedControl& c) {ControlCommand cmd;cmd.kind=ControlCommandKind::bindHost;cmd.address={"g","gain"};cmd.value=.75f;if(c.apply(cmd)!=ControlOutcome::applied)throw std::runtime_error("bind rejected");}
int main(int argc,char**argv) {
    if(argc!=2)return 2;std::string name=argv[1];auto p=rig();auto specs=makeBuiltinCatalog(p);
    if(name=="metadata") {
        p.controls.macros={{"m",{{{"g","gain"},0,10,1}}}};
        ControlBinding b;b.id="binding";b.sourceId="pedal";b.macroId="m";
        b.target.address.instanceId=std::string(8*1024*1024,'x');p.controls.scenes[0].bindings.push_back(b);
        ControlLimits limits;limits.maxMetadataBytes=1024*1024;
        auto result=compileControl(p,specs,limits);
        std::cout<<"budget="<<limits.maxMetadataBytes<<" ignored_address_bytes="<<b.target.address.instanceId.size()<<" compile_accepted="<<bool(result)<<"\n";
        if(result)std::cout<<"retained_address_bytes="<<result.control->preset().controls.scenes[0].bindings[0].target.address.instanceId.size()<<"\n";
        return result?1:0;
    }
    if(name=="adopt") {
        auto old=ready(p,specs);bind(*old);
        auto next=ready(p,specs,RigLoadMode::sameRigEdit,old.get(),true);
        auto f=frame(*next);std::cout<<"host_slots="<<f.document.hostSlots.size()<<" gain="<<f.state.parameters[0].effectiveValue<<" source="<<static_cast<int>(f.state.parameters[0].source)<<" expected_gain=2 expected_source=1\n";
        return gain(*next)==2&&f.state.parameters[0].source==ControlSource::scene?0:1;
    }
    if(name=="invalid-host") {
        auto old=ready(p,specs);bind(*old);specs[0].definition.unit="changed-unit";
        auto incompatible=ready(p,specs,RigLoadMode::sameRigEdit,old.get());
        const auto before=gain(*incompatible);
        auto next=ready(p,specs,RigLoadMode::sameRigEdit,incompatible.get());
        std::cout<<"after_semantic_change="<<before<<" after_unrelated_transition="<<gain(*next)<<" expected=2 retained_slots="<<frame(*next).document.hostSlots.size()<<"\n";
        return before==2&&gain(*next)==2?0:1;
    }
    if(name=="invalid-host-restore") {
        auto old=ready(p,specs);bind(*old);specs[0].definition.unit="changed-unit";
        auto incompatible=ready(p,specs,RigLoadMode::sameRigEdit,old.get());auto saved=frame(*incompatible);
        auto restored=ready(p,specs,RigLoadMode::restoreDaw,nullptr,false,saved);
        std::cout<<"saved_gain="<<saved.state.parameters[0].effectiveValue<<" restored_gain="<<gain(*restored)<<" expected=2\n";
        return gain(*restored)==2?0:1;
    }
    return 2;
}
