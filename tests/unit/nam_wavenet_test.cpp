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
#endif
