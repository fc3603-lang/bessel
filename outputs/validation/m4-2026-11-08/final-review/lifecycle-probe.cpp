#include "BesselProcessor.hpp"
#include "StandaloneBridge.hpp"
#include <iostream>
#include <cmath>
using namespace bessel;
using namespace bessel::desktop;
float tick(BesselProcessor& p) {
 juce::AudioBuffer<float> b(2,128); juce::MidiBuffer midi;
 for(int c=0;c<2;++c) std::fill_n(b.getWritePointer(c),128,.25f);
 p.processBlock(b,midi); return b.getSample(0,127);
}
RigPreset rig() {
 RigPreset r; r.graph.rigId="review-replacement";
 r.graph.nodes={{"in","utility.input",2},{"g","utility.gain",2},{"out","utility.output",2}};
 r.graph.connections={{"in","out","g","in"},{"g","out","out","in"}};
 r.controls.baseValues={{{"g","gain"},1}};
 r.controls.hostSlots={{0,{"g","gain"},.53125f}}; return r;
}
int main(){
 BesselProcessor source; source.prepareToPlay(48000,128);
 source.getParameters()[0]->setValue(.515625f); tick(source); tick(source);
 juce::MemoryBlock saved; source.getStateInformation(saved);
 int failures=0;
 for(bool releaseFirst:{false,true}) {
  BesselProcessor p; p.prepareToPlay(48000,128);
  p.setStateInformation(saved.getData(),(int)saved.getSize());
  std::cout<<"restore_then_reprepare releaseFirst="<<releaseFirst<<" restoreError="<<p.lastError();
  if(releaseFirst)p.releaseResources();
  p.prepareToPlay(96000,128);
  float sample=tick(p);
  bool ok=std::abs(sample-.125f)<1e-6;
  failures+=!ok;
  std::cout<<" prepareError="<<p.lastError()<<" expected=.125 actual="<<sample<<" cache="<<p.getParameters()[0]->getValue()<<" pass="<<ok<<"\n";
 }
 {
  BesselProcessor p; p.prepareToPlay(48000,128);
  p.setStateInformation(saved.getData(),(int)saved.getSize());
  auto accepted=p.loadPreset(rig(),RigLoadMode::replaceRig,true);
  float sample=0; for(int i=0;i<16;++i)sample=tick(p);
  auto current=p.readAppliedState();
  bool ok=std::abs(sample-.25f)<1e-6; failures+=!ok;
  std::cout<<"restore_then_preset accepted="<<(accepted.outcome==RequestOutcome::accepted)<<" current="<<(current?current->committed.graph.rigId:"none")<<" expected=.25 actual="<<sample<<" pass="<<ok<<"\n";
 }
 {
  BesselProcessor p; StandaloneBridge bridge(p);
  bool first=bridge.prepare(48000,128,2,2); bridge.stop();
  bool second=bridge.prepare(48000,128,1,1);
  failures+=!second;
  std::cout<<"default_layout_change stereo="<<first<<" mono="<<second<<" error="<<bridge.error()<<" pass="<<second<<"\n";
 }
 {
  BesselProcessor p; p.prepareToPlay(48000,128);
  auto replacement=rig(); replacement.controls.hostSlots[0].normalizedValue=.515625f;
  auto accepted=p.loadPreset(replacement,RigLoadMode::replaceRig,true);
  tick(p); float sample=tick(p);
  auto current=p.readAppliedState();
  float applied=current->applied.document.hostSlots[0].normalizedValue;
  float cache=p.getParameters()[0]->getValue();
  bool ok=std::abs(cache-applied)<1e-7; failures+=!ok;
  std::cout<<"adopt_preset_parameter_cache accepted="<<(accepted.outcome==RequestOutcome::accepted)<<" output="<<sample<<" applied="<<applied<<" cache="<<cache<<" pass="<<ok<<"\n";
 }
 std::cout<<"failures="<<failures<<"\n";
 return failures ? 1:0;
}
