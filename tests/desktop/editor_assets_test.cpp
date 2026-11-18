#include "BesselProcessor.hpp"
#include "HostState.hpp"
#include "support/test_modules.hpp"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <thread>
#include <atomic>
#include <bit>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef BESSEL_ENABLE_NAM
#error "Editor asset tests require an explicit BESSEL_ENABLE_NAM build definition"
#endif
using namespace bessel;
using namespace bessel::desktop;
using namespace bessel::test;
namespace {
struct AssetsDirectory {
    std::filesystem::path path;
    AssetsDirectory() {
        std::string name=(std::filesystem::temp_directory_path()/"bessel-editor-assets-XXXXXX").string();
        std::vector<char> chars(name.begin(),name.end());chars.push_back(0);
        CHECK(mkdtemp(chars.data()));path=chars.data();
    }
    ~AssetsDirectory(){std::error_code ec;std::filesystem::remove_all(path,ec);}
};
void little(std::string &bytes,std::uint32_t v,unsigned n){for(unsigned i=0;i<n;++i)bytes.push_back(static_cast<char>(v>>(8*i)));}
// Three taps of unit energy (0.5, sqrt 0.375, -sqrt 0.375): played exactly
// as written; the first output sample and a steady level are both halved.
std::string impulseBytes(unsigned rate=48000) {
    std::string bytes="RIFF";little(bytes,48,4);bytes+="WAVEfmt ";little(bytes,16,4);
    little(bytes,3,2);little(bytes,1,2);little(bytes,rate,4);little(bytes,rate*4,4);little(bytes,4,2);little(bytes,32,2);
    bytes+="data";little(bytes,12,4);little(bytes,std::bit_cast<std::uint32_t>(.5f),4);
    little(bytes,std::bit_cast<std::uint32_t>(0.61237244f),4);little(bytes,std::bit_cast<std::uint32_t>(-0.61237244f),4);return bytes;
}
// A mono float WAV holding exactly these samples.
std::string makeIrOf(AssetsDirectory &d,std::string name,const std::vector<float> &samples,unsigned rate=48000) {
    const auto size=static_cast<std::uint32_t>(samples.size()*4);
    std::string bytes="RIFF";little(bytes,36+size,4);bytes+="WAVEfmt ";little(bytes,16,4);
    little(bytes,3,2);little(bytes,1,2);little(bytes,rate,4);little(bytes,rate*4,4);little(bytes,4,2);little(bytes,32,2);
    bytes+="data";little(bytes,size,4);for(float v:samples)little(bytes,std::bit_cast<std::uint32_t>(v),4);
    auto path=d.path/name;std::ofstream f(path,std::ios::binary);f.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));CHECK(f);return path.string();
}
std::string makeIr(AssetsDirectory &d,std::string name="half.wav",unsigned rate=48000) {
    auto path=d.path/name;std::ofstream f(path,std::ios::binary);auto data=impulseBytes(rate);f.write(data.data(),data.size());CHECK(f);return path.string();
}
void waitLoader(BesselProcessor &p) {
    auto until=std::chrono::steady_clock::now()+std::chrono::seconds(25);
    while(p.readEditorState().assetLoading && std::chrono::steady_clock::now()<until)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(!p.readEditorState().assetLoading);
}
void audio(BesselProcessor &p,juce::AudioBuffer<float> &buffer,float input=.25f) {
    for(int c=0;c<buffer.getNumChannels();++c)std::fill_n(buffer.getWritePointer(c),buffer.getNumSamples(),input);
    juce::MidiBuffer midi;p.processBlock(buffer,midi);
}
void expect(const juce::AudioBuffer<float> &buffer,float value) {
    for(int c=0;c<buffer.getNumChannels();++c)for(int n=0;n<buffer.getNumSamples();++n)CHECK_NEAR(buffer.getSample(c,n),value,1e-6);
}
HostState saved(BesselProcessor &p) {
    juce::MemoryBlock bytes;p.getStateInformation(bytes);auto state=decodeHostState({static_cast<const char *>(bytes.getData()),bytes.getSize()});CHECK(state);return *state.value;
}
RigPreset simpleRig(std::string name="host-restored") {
    RigPreset p;p.graph={std::move(name),{{"in","utility.input",2},{"g","utility.gain",2},{"out","utility.output",2}},{{"in","out","g","in"},{"g","out","out","in"}}};
    p.controls.baseValues={{{"g","gain"},1}};p.controls.hostSlots={{0,{"g","gain"},.53125f}};return p;
}
void restore(BesselProcessor &p,const HostState &state) {
    auto bytes=encodeHostState(state);CHECK(bytes);p.setStateInformation(bytes.value->data(),static_cast<int>(bytes.value->size()));
}
}
BESSEL_TEST(editor_assets_configure_while_device_off_and_restore,"editor_assets") {
    AssetsDirectory d;auto ir=makeIr(d);BesselProcessor p;
    CHECK(p.readEditorState().assetEditingAvailable);
    CHECK(p.requestEditorAssets("",ir));waitLoader(p);CHECK(p.lastError().empty());
    auto state=p.readEditorState();CHECK(state.cabPath==ir);CHECK(!state.prepared);CHECK(!state.pending);CHECK(state.supportedGain);CHECK(p.readMeters().sequence==0);
    auto encoded=saved(p);BesselProcessor reopened;restore(reopened,encoded);CHECK(reopened.lastError().empty());
    CHECK(reopened.readEditorState().cabPath==ir);reopened.prepareToPlay(48000,128);CHECK(reopened.lastError().empty());
    juce::AudioBuffer<float> buffer(2,128);audio(reopened,buffer);audio(reopened,buffer);expect(buffer,.125f);
    CHECK(p.requestEditorAssets("",""));waitLoader(p);CHECK(p.readEditorState().cabPath.empty());CHECK(!p.readEditorState().prepared);
}
BESSEL_TEST(editor_assets_live_cab_migrates_gain_pending_and_bad_file_keeps_voice,"editor_assets") {
    AssetsDirectory d;auto ir=makeIr(d);BesselProcessor p;p.prepareToPlay(48000,128);p.getParameters()[0]->setValue(.5625f);
    juce::AudioBuffer<float> buffer(2,128);audio(p,buffer);audio(p,buffer);expect(buffer,.5f);
    CHECK(p.requestEditorAssets("",ir));CHECK(!p.requestEditorAssets("",""));waitLoader(p);CHECK(p.lastError().empty());
    CHECK(p.readEditorState().pending);CHECK(!p.readEditorState().supportedGain);
    audio(p,buffer);audio(p,buffer);expect(buffer,.25f);auto state=p.readEditorState();CHECK(state.cabPath==ir);CHECK(state.supportedGain);CHECK_NEAR(state.requestedGain,2,1e-6);
    auto before=p.readAppliedState()->applied.generation;
    CHECK(p.requestEditorAssets("",(d.path/"missing.wav").string()));waitLoader(p);CHECK(!p.lastError().empty());
    audio(p,buffer);expect(buffer,.25f);CHECK(p.readEditorState().cabPath==ir);CHECK(p.readAppliedState()->applied.generation==before);
    auto broken=(d.path/"broken.wav").string();{std::ofstream f(broken,std::ios::binary);f<<"not a wave file";}
    CHECK(p.requestEditorAssets("",broken));waitLoader(p);CHECK(!p.lastError().empty());audio(p,buffer);expect(buffer,.25f);
    // A response recorded at another rate is converted and keeps its level:
    // the same smooth bump recorded at 96 kHz and at 48 kHz gives the same
    // steady output (both are played at unit energy).
    const auto bumpAt=[](std::size_t length){std::vector<float> b(length);for(std::size_t n=0;n<length;++n)b[n]=static_cast<float>(1.0/length*(1-std::cos(2*3.14159265358979323846*(static_cast<double>(n)+.5)/static_cast<double>(length))));return b;};
    auto same=makeIrOf(d,"same-rate.wav",bumpAt(96),48000);CHECK(p.requestEditorAssets("",same));waitLoader(p);CHECK(p.lastError().empty());
    for(int i=0;i<4;++i)audio(p,buffer);
    const float steady=buffer.getSample(0,buffer.getNumSamples()-1);
    CHECK(steady>.25f); // A smooth bump: low frequencies louder at unit energy.
    auto other=makeIrOf(d,"other-rate.wav",bumpAt(192),96000);CHECK(p.requestEditorAssets("",other));waitLoader(p);CHECK(p.lastError().empty());
    for(int i=0;i<4;++i)audio(p,buffer);
    for(int n=0;n<buffer.getNumSamples();++n)CHECK_NEAR(buffer.getSample(0,n),steady,steady*2e-3f);
    CHECK(p.readEditorState().cabPath==other);
    CHECK(p.requestEditorAssets("",ir));waitLoader(p);for(int i=0;i<4;++i)audio(p,buffer);expect(buffer,.25f);
    CHECK(p.requestEditorAssets("",""));waitLoader(p);audio(p,buffer);audio(p,buffer);expect(buffer,.5f);CHECK(p.readEditorState().cabPath.empty());
}
// The editor follows the document: a rig with an extra module stays editable
// and keeps that module where it is. Only a foreign Host Slot map is refused.
BESSEL_TEST(editor_assets_keep_extra_modules_and_reject_other_host_slot,"editor_assets") {
    AssetsDirectory d;auto ir=makeIr(d);
    for(int variant:{1,2}) {
        auto rig=simpleRig();
        if(variant==1)rig.controls.hostSlots[0].address.parameterId="bypass";
        if(variant==2)rig.controls.hostSlots.push_back({1,{"g","bypass"},0});
        BesselProcessor p;restore(p,HostState{rig});CHECK(p.lastError().empty());CHECK(!p.readEditorState().assetEditingAvailable);CHECK(!p.requestEditorAssets("",ir));
        CHECK(!p.readEditorState().editToken);CHECK(p.readEditorState().nodes.empty()||!p.readEditorState().supportedGain);
    }
    auto rig=simpleRig();
    rig.graph.nodes.push_back({"h","utility.gain",2});rig.graph.nodes.back().gain=.5f;
    rig.graph.connections={{"in","out","g","in"},{"g","out","h","in"},{"h","out","out","in"}};
    BesselProcessor p;restore(p,HostState{rig});CHECK(p.lastError().empty());
    auto state=p.readEditorState();CHECK(state.assetEditingAvailable && state.editToken);
    CHECK(state.nodes.size()==2 && state.nodes[0].instanceId=="g" && state.nodes[1].instanceId=="h");
    CHECK(state.nodes[0].slot==-1 && state.nodes[1].slot==1); // The input level takes no cell.
    CHECK(p.requestEditorAssets("",ir));waitLoader(p);CHECK(p.lastError().empty());
    state=p.readEditorState();CHECK(state.cabPath==ir);
    CHECK(state.nodes.size()==3 && state.nodes[0].instanceId=="g" && state.nodes[1].instanceId=="cab" && state.nodes[2].instanceId=="h");
    CHECK(state.nodes[1].typeId=="cab.ir" && state.nodes[1].assetPath==ir);
    // The input level takes no cell, h keeps its own; the new module takes a free one.
    CHECK(state.nodes[0].slot==-1 && state.nodes[2].slot==1 && state.nodes[1].slot>=0 && state.nodes[1].slot!=1);
    p.prepareToPlay(48000,128);CHECK(p.lastError().empty());
    juce::AudioBuffer<float> buffer(2,128);audio(p,buffer);audio(p,buffer);
    expect(buffer,.25f*.5f*.5f); // Gain 1 x, half IR, then the retained 0.5 x module.
    CHECK(p.requestEditorAssets("",""));waitLoader(p);audio(p,buffer);audio(p,buffer);expect(buffer,.125f);
    state=p.readEditorState();CHECK(state.nodes.size()==2 && state.nodes[1].instanceId=="h");
}
BESSEL_TEST(editor_assets_picker_owned_layout_adapts_but_host_restored_rig_is_explicit,"editor_assets") {
    // The short file's three unit-energy taps followed by silence: plays like
    // it at 48 kHz, but is too long to convert to 96 kHz.
    std::vector<float> lengthy(40000);lengthy[0]=.5f;lengthy[1]=0.61237244f;lengthy[2]=-0.61237244f;
    AssetsDirectory d;auto ir=makeIrOf(d,"lengthy.wav",lengthy);BesselProcessor p;
    p.getParameters()[0]->setValue(.5625f);
    CHECK(p.requestEditorAssets("",ir));waitLoader(p);CHECK(p.lastError().empty());
    auto hostState=saved(p);
    for(auto channels:{std::pair{1,2},std::pair{1,1},std::pair{2,2}}) {
        auto layout=p.getBusesLayout();layout.inputBuses.set(0,juce::AudioChannelSet::canonicalChannelSet(channels.first));layout.outputBuses.set(0,juce::AudioChannelSet::canonicalChannelSet(channels.second));CHECK(p.setBusesLayout(layout));
        p.prepareToPlay(48000,128);CHECK(p.lastError().empty());
        juce::AudioBuffer<float> buffer(std::max(channels.first,channels.second),128);audio(p,buffer);audio(p,buffer);expect(buffer,.25f);
        CHECK(p.readEditorState().assetEditingAvailable);CHECK(p.readEditorState().cabPath==ir);p.releaseResources();
    }
    // A failed rate negotiation keeps picker ownership so the user can return
    // to a compatible format without being trapped in an uneditable graph.
    p.prepareToPlay(96000,128);CHECK(!p.lastError().empty());CHECK(p.readEditorState().assetEditingAvailable);
    p.prepareToPlay(48000,128);CHECK(p.lastError().empty());
    juce::AudioBuffer<float> recovered(2,128);audio(p,recovered);audio(p,recovered);expect(recovered,.25f);
    BesselProcessor explicitState;restore(explicitState,hostState);
    auto changed=explicitState.getBusesLayout();changed.inputBuses.set(0,juce::AudioChannelSet::mono());CHECK(explicitState.setBusesLayout(changed));explicitState.prepareToPlay(48000,128);CHECK(!explicitState.lastError().empty());
}
BESSEL_TEST(editor_assets_newer_preset_and_release_own_the_final_state,"editor_assets") {
    AssetsDirectory d;auto ir=makeIr(d);BesselProcessor p;p.prepareToPlay(48000,128);
    CHECK(p.requestEditorAssets("",ir));CHECK(p.loadPreset(simpleRig("external-latest")).outcome==RequestOutcome::accepted);
    juce::AudioBuffer<float> buffer(2,128);audio(p,buffer);audio(p,buffer);CHECK(p.readEditorState().rigName=="external-latest");CHECK(p.readEditorState().cabPath.empty());expect(buffer,.25f);
    CHECK(p.requestEditorAssets("",ir));p.releaseResources();CHECK(!p.readEditorState().assetLoading);CHECK(!p.readEditorState().prepared);CHECK(p.readEditorState().cabPath.empty());
    p.prepareToPlay(48000,128);CHECK(p.lastError().empty());audio(p,buffer);expect(buffer,.25f);
    for(int n=0;n<3;++n){auto closing=std::make_unique<BesselProcessor>();CHECK(closing->requestEditorAssets("",ir));closing.reset();}
}
BESSEL_TEST(editor_assets_external_pending_paths_describe_the_new_request,"editor_assets") {
    AssetsDirectory d;auto first=makeIr(d,"first.wav"),second=makeIr(d,"second.wav");BesselProcessor p;p.prepareToPlay(48000,128);
    CHECK(p.requestEditorAssets("",first));waitLoader(p);juce::AudioBuffer<float> buffer(2,128);audio(p,buffer);audio(p,buffer);
    auto incoming=saved(p);auto &rig=std::get<DawState>(incoming.core).committed;CHECK(rig.assets.size()==1);rig.assets[0].path=second;
    restore(p,incoming);CHECK(p.lastError().empty());CHECK(p.readEditorState().pending);
    // A restored project is shown at once, read only, while it waits for audio
    // (a stopped host may never send a block); the applied sound is still the first.
    CHECK(p.readEditorState().cabPath==second);CHECK(p.readEditorState().requestedCabPath==second);
    CHECK(!p.readEditorState().supportedGain&&!p.readEditorState().editToken);
    CHECK(std::get<DawState>(saved(p).core).committed.assets[0].path==second); // And saved as restored.
    audio(p,buffer);audio(p,buffer);CHECK(p.readEditorState().cabPath==second);
    rig.assets[0].path=first;CHECK(p.loadPreset(rig).outcome==RequestOutcome::accepted);CHECK(p.readEditorState().requestedCabPath==first);
}
BESSEL_TEST(editor_assets_special_paths_rejected_and_newer_restore_wins,"editor_assets") {
    AssetsDirectory d;auto fifo=d.path/"waiting.wav";CHECK(::mkfifo(fifo.c_str(),0600)==0);BesselProcessor p;
    CHECK(p.requestEditorAssets("",fifo.string()));waitLoader(p);CHECK(!p.lastError().empty());CHECK(p.readEditorState().cabPath.empty());
    auto ir=makeIr(d);CHECK(p.requestEditorAssets("",ir));
    auto t=std::chrono::steady_clock::now();auto state=p.readEditorState();
    CHECK(std::chrono::steady_clock::now()-t<std::chrono::milliseconds(200));
    restore(p,HostState{simpleRig()});
    CHECK(p.lastError().empty());CHECK(p.readEditorState().rigName=="host-restored");CHECK(p.readEditorState().cabPath.empty());CHECK(!p.readEditorState().assetLoading);
}
#if BESSEL_ENABLE_NAM
BESSEL_TEST(editor_assets_invalid_utf8_model_reports_error_and_keeps_live_voice,"editor_assets") {
    AssetsDirectory d;const auto cab=makeIr(d);auto invalid=d.path/"invalid.nam";
    {std::ofstream file(invalid,std::ios::binary);file.put(static_cast<char>(0x80));CHECK(file);}
    BesselProcessor p;p.prepareToPlay(48000,128);p.getParameters()[0]->setValue(.5625f);
    CHECK(p.requestEditorAssets("",cab));waitLoader(p);CHECK(p.lastError().empty());
    juce::AudioBuffer<float> buffer(2,128);audio(p,buffer);audio(p,buffer);expect(buffer,.25f);
    const auto before=p.readAppliedState()->applied.generation;
    CHECK(p.requestEditorAssets(invalid.string(),cab));waitLoader(p);
    CHECK(p.lastError().find("UTF-8")!=std::string::npos);
    const auto state=p.readEditorState();CHECK(state.ampPath.empty());CHECK(state.cabPath==cab);
    CHECK(state.supportedGain && !state.pending);CHECK(p.readAppliedState()->applied.generation==before);
    CHECK_NEAR(state.requestedGain,2,1e-6);audio(p,buffer);audio(p,buffer);expect(buffer,.25f);
}
#endif
#if BESSEL_TEST_EDITOR_USER_ASSETS
// Reported from Logic at 44.1 kHz: the model runs at 48 kHz through the rate
// converter, which changes the rig's latency while the host is running.
BESSEL_TEST(editor_assets_actual_user_model_loads_live_at_another_rate_and_reports_latency,"editor_assets") {
    for(const double rate:{44100.,96000.}) {
        BesselProcessor p;p.prepareToPlay(rate,512);CHECK(p.getLatencySamples()==0);
        juce::AudioBuffer<float> buffer(2,512);
        const auto settle=[&]{auto until=std::chrono::steady_clock::now()+std::chrono::seconds(25);
            while(p.readEditorState().assetLoading&&std::chrono::steady_clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(1));
            for(int i=0;i<8;++i)audio(p,buffer,.1f);};
        CHECK(p.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH,""));settle();
        CHECK(p.lastError().empty());
        auto state=p.readEditorState();
        CHECK(state.supportedGain&&state.ampPath==BESSEL_USER_NAM_FIXTURE_PATH&&state.nodes.size()==2);
        const int latency=p.getLatencySamples();
        CHECK(latency>0&&latency<rate*.004); // Told to the host; under 4 ms.
        double energy=0;for(int n=0;n<buffer.getNumSamples();++n)energy+=double(buffer.getSample(0,n))*buffer.getSample(0,n);
        CHECK(energy>0); // The model is producing sound.
        // The IR joins without a further latency change; removing the model returns to none.
        CHECK(p.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH,BESSEL_USER_IR_FIXTURE_PATH));settle();
        CHECK(p.lastError().empty());(void)p.readEditorState();CHECK(p.getLatencySamples()==latency);
        CHECK(p.requestEditorAssets("",BESSEL_USER_IR_FIXTURE_PATH));settle();
        CHECK(p.lastError().empty());state=p.readEditorState();
        CHECK(state.ampPath.empty()&&state.cabPath==BESSEL_USER_IR_FIXTURE_PATH&&p.getLatencySamples()==0);
        p.releaseResources();
    }
}
BESSEL_TEST(editor_assets_actual_user_model_and_ir_preserve_control_and_save,"editor_assets") {
    BesselProcessor p;CHECK(p.readEditorState().namAvailable);
    CHECK(p.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH,BESSEL_USER_IR_FIXTURE_PATH));
    auto until=std::chrono::steady_clock::now()+std::chrono::seconds(25);
    do {
        auto start=std::chrono::steady_clock::now();auto view=p.readEditorState();
        CHECK(std::chrono::steady_clock::now()-start<std::chrono::milliseconds(200));
        if(!view.assetLoading)break;
        CHECK(!view.supportedGain && !view.assetEditingAvailable);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(std::chrono::steady_clock::now()<until);
    waitLoader(p);CHECK(p.lastError().empty());
    CHECK(p.readEditorState().ampPath==BESSEL_USER_NAM_FIXTURE_PATH);CHECK(p.readEditorState().cabPath==BESSEL_USER_IR_FIXTURE_PATH);
    auto state=saved(p);p.prepareToPlay(48000,128);CHECK(p.lastError().empty());
    BesselProcessor restored;restore(restored,state);restored.prepareToPlay(48000,128);CHECK(restored.lastError().empty());
    juce::AudioBuffer<float> a(2,128),b(2,128);float maximum=0;
    for(int block=0;block<6;++block){audio(p,a,.02f);audio(restored,b,.02f);for(int c=0;c<2;++c)for(int n=0;n<128;++n){CHECK_NEAR(a.getSample(c,n),b.getSample(c,n),1e-5);maximum=std::max(maximum,std::abs(a.getSample(c,n)));}}
    CHECK(maximum>.001f);CHECK(p.readEditorState().supportedGain);
}
#endif
