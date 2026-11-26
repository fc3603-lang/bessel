#if BESSEL_ENABLE_NAM && BESSEL_USER_ASSETS_ENABLED
#include "bessel/modules/nam_wavenet.hpp"
#include "support/test_harness.hpp"
#include <fstream>
#include "json.hpp"
#include "support/allocation_probe.hpp"
#include <Eigen/Core>
#include <array>
#include <vector>
#include <algorithm>
#include <cmath>
#include <iterator>
using namespace bessel;
BESSEL_TEST(nam_wavenet_decodes_user_model,"nam_wavenet") {
    std::ifstream in(BESSEL_USER_NAM_FIXTURE_PATH, std::ios::binary);
    CHECK(bool(in));
    std::string data{std::istreambuf_iterator<char>(in),{}};
    auto model=decodeNamWaveNet(data);
    CHECK(model.sampleRate==48000);
}

namespace {
std::string fixture() { std::ifstream in(BESSEL_USER_NAM_FIXTURE_PATH,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}}; }
NodeSpec node(unsigned channels=1) {NodeSpec n;n.typeId="amp.nam.wavenet";n.instanceId="wave";n.channels=channels;return n;}
using Signal=std::vector<std::vector<float>>;
Signal render(Processor& p,const Signal& x,unsigned block) {Signal y(x.size(),std::vector<float>(x[0].size()));for(unsigned at=0;at<x[0].size();) {unsigned n=std::min<unsigned>(block,x[0].size()-at);std::array<const float*,2> ip{};std::array<float*,2> op{};for(unsigned c=0;c<x.size();++c){ip[c]=x[c].data()+at;op[c]=y[c].data()+at;}ConstAudioPort in{std::span(ip.data(),x.size())};AudioPort out{std::span(op.data(),x.size())};p.process({&in,1},{&out,1},n);at+=n;}return y;}
}
BESSEL_TEST(nam_wavenet_rejects_bad_weights_and_config,"nam_wavenet") {
 auto j=nlohmann::json::parse(fixture());auto& m=j["config"]["submodels"].back()["model"];
 m["weights"].erase(m["weights"].size()-1);bool rejected=false;try{auto x=decodeNamWaveNet(j.dump());}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);
 j=nlohmann::json::parse(fixture());j["config"]["submodels"].back()["model"]["config"]["layers"][0]["channels"]=9;rejected=false;try{auto x=decodeNamWaveNet(j.dump());}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);
}
BESSEL_TEST(nam_wavenet_process_reset_isolation_and_realtime,"nam_wavenet") {
 auto m=decodeNamWaveNet(fixture());auto a=makeNamWaveNetModule(node(2),{48000,127,8},m);auto b=makeNamWaveNetModule(node(2),{48000,127,8},m);
 CHECK(a.descriptor.latencyFrames==0);CHECK(a.descriptor.tailFrames==0);CHECK(a.descriptor.warmupFrames==6347);
 Signal x(2,std::vector<float>(1024));for(unsigned i=0;i<1024;++i)x[0][i]=float(int(i%31)-15)/50;
 auto first=render(*a.processor,x,127);CHECK(std::any_of(first[0].begin(),first[0].end(),[](float v){return std::abs(v)>1e-6f;}));
 a.processor->reset();CHECK(first==render(*a.processor,x,127));CHECK(first==render(*b.processor,x,127));
 auto varying=makeNamWaveNetModule(node(2),{48000,127,8},m);auto different=render(*varying.processor,x,31);for(unsigned c=0;c<2;++c)for(unsigned i=0;i<1024;++i)CHECK_NEAR(first[c][i],different[c][i],1e-5f);
 auto mono=makeNamWaveNetModule(node(),{48000,127,8},m);CHECK(first[1]==render(*mono.processor,{x[1]},127)[0]);
 std::array<float,512> l{},r{};std::array<const float*,2> ip{l.data(),r.data()};std::array<float*,2> op{l.data(),r.data()};ConstAudioPort in{ip};AudioPort out{op};std::size_t alloc,dealloc;
 {bessel::test::AllocationProbe probe;auto allowed=Eigen::internal::is_malloc_allowed();Eigen::internal::set_is_malloc_allowed(false);a.processor->reset();a.processor->process({&in,1},{&out,1},512);Eigen::internal::set_is_malloc_allowed(allowed);alloc=bessel::test::allocationCount;dealloc=bessel::test::deallocationCount;}CHECK(alloc==0);CHECK(dealloc==0);
}
BESSEL_TEST(nam_wavenet_accepts_any_trained_output_level_but_not_another_shape,"nam_wavenet") {
 // Captures of the validated network differ in head_scale (their output level).
 const auto accepts=[](const nlohmann::json& j){try{(void)decodeNamWaveNet(j.dump());return true;}catch(const std::invalid_argument&){return false;}};
 auto j=nlohmann::json::parse(fixture());auto& config=j["config"]["submodels"].back()["model"]["config"];
 const double original=config["head_scale"].get<double>();
 for(const double scale:{0.01,0.018886195778836462,0.5,2.0}){config["head_scale"]=scale;CHECK(accepts(j));}
 for(const double scale:{0.0,-0.01,1000.0}){config["head_scale"]=scale;CHECK(!accepts(j));}
 config["head_scale"]="0.01";CHECK(!accepts(j));
 config.erase("head_scale");CHECK(!accepts(j));
 config["head_scale"]=original;config["layers"][0]["kernel_sizes"][0]=5;CHECK(!accepts(j));
 // The field is descriptive only: the level the network applies is its last
 // weight, so two files differing only in the field sound identical.
 j=nlohmann::json::parse(fixture());auto& field=j["config"]["submodels"].back()["model"]["config"]["head_scale"];
 std::vector<float> x(2048);for(unsigned i=0;i<x.size();++i)x[i]=.2f*std::sin(.05f*i);
 auto base=makeNamWaveNetModule(node(),{48000,128,8},decodeNamWaveNet(j.dump()));
 field=field.get<double>()*2;
 auto other=makeNamWaveNetModule(node(),{48000,128,8},decodeNamWaveNet(j.dump()));
 const auto a=render(*base.processor,{x},128),b=render(*other.processor,{x},128);
 double energy=0;for(unsigned i=0;i<x.size();++i)energy+=double(a[0][i])*a[0][i];
 CHECK(a==b);CHECK(energy>1e-6);
 // The last weight is that level: doubling it doubles the output.
 auto& weights=j["config"]["submodels"].back()["model"]["weights"];
 weights[weights.size()-1]=weights[weights.size()-1].get<double>()*2;
 auto louder=makeNamWaveNetModule(node(),{48000,128,8},decodeNamWaveNet(j.dump()));
 const auto c=render(*louder.processor,{x},128);
 for(unsigned i=0;i<x.size();++i)CHECK_NEAR(c[0][i],2*a[0][i],1e-5f+1e-4f*std::abs(a[0][i]));
}
#include "bessel/engine/rate_adapter.hpp"
BESSEL_TEST(nam_wavenet_sounds_the_same_at_other_processing_rates,"nam_wavenet") {
 // The same 220 Hz note played into the model at its own 48 kHz and, through
 // the converter, at other processing rates: the first partials must agree.
 const auto m=decodeNamWaveNet(fixture());
 const auto partials=[&](double rate){
  ProcessSpec spec{rate,128,8};
  auto module=makeRateAdaptedModule(1,spec,m.sampleRate,[&](const ProcessSpec& inner){return makeNamWaveNetModule(node(),inner,m);});
  CHECK((module.descriptor.latencyFrames==0)==(rate==48000));
  const auto frames=static_cast<unsigned>(rate);std::vector<float> x(frames);
  for(unsigned i=0;i<frames;++i)x[i]=static_cast<float>(.25*std::sin(6.28318530717958647692*220*i/rate));
  const auto y=render(*module.processor,{x},128);
  std::array<double,6> level{};
  for(unsigned k=1;k<=6;++k){double re=0,im=0;
   for(unsigned i=frames/2;i<frames;++i){const double phase=6.28318530717958647692*220*k*i/rate;re+=y[0][i]*std::cos(phase);im+=y[0][i]*std::sin(phase);}
   level[k-1]=2*std::hypot(re,im)/(frames/2);}
  return level;};
 const auto native=partials(48000);
 CHECK(native[0]>1e-3);
 for(const double rate:{44100.,88200.,96000.}){
  const auto other=partials(rate);
  for(unsigned k=0;k<6;++k){
   // Within 0.1 dB for every partial that is not buried (above -60 dB re the fundamental).
   if(native[k]<native[0]*1e-3)continue;
   CHECK(std::abs(20*std::log10(other[k]/native[k]))<.1);}
 }
}
BESSEL_TEST(nam_wavenet_converted_process_and_reset_do_not_allocate,"nam_wavenet") {
 const auto m=decodeNamWaveNet(fixture());
 auto module=makeRateAdaptedModule(2,{44100,512,8},m.sampleRate,[&](const ProcessSpec& inner){return makeNamWaveNetModule(node(2),inner,m);});
 std::vector<float> left(2048,.1f),right(2048,-.1f);
 std::array<const float*,2> ip{left.data(),right.data()};std::array<float*,2> op{left.data(),right.data()};
 ConstAudioPort in{ip};AudioPort out{op};
 std::size_t allocations,deallocations;
 { bessel::test::AllocationProbe probe;module.processor->process({&in,1},{&out,1},2048);module.processor->reset();module.processor->process({&in,1},{&out,1},2048);
   allocations=bessel::test::allocationCount;deallocations=bessel::test::deallocationCount; }
 CHECK(allocations==0);CHECK(deallocations==0);
}
#endif
