#include "BesselProcessor.hpp"
#include "HostState.hpp"
#include "support/test_modules.hpp"
#include "support/allocation_probe.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include <limits>
using namespace bessel;
using namespace bessel::desktop;
using namespace bessel::test;
namespace {
void fill(juce::AudioBuffer<float>& b, float value=.25f) {
    for(int c=0;c<b.getNumChannels();++c) std::fill_n(b.getWritePointer(c),b.getNumSamples(),value);
}
void output(const juce::AudioBuffer<float>& b,float value) {
    for(int c=0;c<b.getNumChannels();++c) for(int f=0;f<b.getNumSamples();++f) CHECK_NEAR(b.getSample(c,f),value,1e-6);
}
}
BESSEL_TEST(juce_processor_identity_and_default_audio,"juce_processor") {
    BesselProcessor p;
    CHECK(p.getParameters().size()==128);
    CHECK(!p.hasEditor()); CHECK(p.createEditor()==nullptr);
    for(int i=0;i<128;++i) {
        auto* parameter=dynamic_cast<juce::AudioProcessorParameterWithID*>(p.getParameters()[i]);
        CHECK(parameter); CHECK(parameter->paramID.toStdString()==*hostParameterId(i));
        CHECK(parameter->getVersionHint()==1);
    }
    p.prepareToPlay(48000,16);
    CHECK(p.lastError().empty());
    juce::AudioBuffer<float> b(2,129); juce::MidiBuffer midi; fill(b);
    p.processBlock(b,midi); output(b,.25f);
}
BESSEL_TEST(juce_processor_configured_and_editorless_restore,"juce_processor") {
    BesselProcessor p; juce::MemoryBlock configured; p.getStateInformation(configured);
    CHECK(configured.getSize()>0);
    auto decoded=decodeHostState({static_cast<const char*>(configured.getData()),configured.getSize()});
    CHECK(decoded); CHECK(std::holds_alternative<RigPreset>(decoded.value->core));
    p.prepareToPlay(48000,128);
    CHECK(p.getParameters().size()==128);
    p.getParameters()[0]->setValue(.515625f); // gain .5
    juce::AudioBuffer<float> b(2,128); juce::MidiBuffer midi; fill(b); p.processBlock(b,midi);
    fill(b); p.processBlock(b,midi); output(b,.125f);
    juce::MemoryBlock state; p.getStateInformation(state); CHECK(state.getSize()>0);
    BesselProcessor restored; restored.setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    restored.prepareToPlay(96000,16); CHECK(restored.lastError().empty());
    fill(b); restored.processBlock(b,midi); output(b,.125f);
    CHECK_NEAR(restored.getParameters()[0]->getValue(),.515625f,1e-7);
}
BESSEL_TEST(juce_processor_callback_is_realtime_safe,"juce_processor") {
    BesselProcessor p; p.prepareToPlay(48000,16); CHECK(p.getParameters().size()==128);
    juce::AudioBuffer<float> b(2,129); juce::MidiBuffer midi; fill(b);
    realtime::resetCounters();
    { AllocationProbe probe; realtime::Scope scope;
      p.getParameters()[0]->setValue(.5f); p.getParameters()[127]->setValue(.7f);
      p.processBlock(b,midi);
    }
    CHECK(allocationCount==0); CHECK(deallocationCount==0);
    auto counts=realtime::snapshot(); CHECK(counts.locks==0); CHECK(counts.files==0); CHECK(counts.planDestructions==0);
    CHECK_NEAR(b.getSample(0,128),0,1e-6);
}
