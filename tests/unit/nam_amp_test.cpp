#if BESSEL_ENABLE_NAM
#include "bessel/modules/nam_amp.hpp"
#include <Eigen/Core>
#include "json.hpp"
#include "support/test_harness.hpp"
#include "support/allocation_probe.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <sstream>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace bessel;
using namespace bessel::test;
namespace {
// Internal engineering fixture only: one recurrent cell, nonzero serialized h/c.
// Gate matrix [input,hidden] in IFGO order, bias IFGO, h0, c0, head w/b.
NamLstmModel fixture() {
    return {48000,1,1,{.2f,.3f, -.1f,.4f, .7f,-.2f, .5f,.1f,
                       .1f,.2f,-.1f,.3f, .4f,-.6f, .8f,.05f}};
}
std::string jsonFixture(std::string version="0.5.0", std::string architecture="LSTM") {
    std::ostringstream out;
    out << "{\"version\":\"" << version << "\",\"architecture\":\"" << architecture
        << "\",\"sample_rate\":48000,\"config\":{\"input_size\":1,\"hidden_size\":1,\"num_layers\":1},\"weights\":[";
    const auto m=fixture();
    for(std::size_t i=0;i<m.weights.size();++i) out << (i?",":"") << m.weights[i];
    return out.str()+"]}";
}
NodeSpec ampNode(unsigned channels=1) { NodeSpec n; n.instanceId="amp";n.typeId="amp.nam.lstm";n.channels=channels;return n; }
using Signal=std::vector<std::vector<float>>;
Signal render(Processor &p,const Signal &input,const std::vector<unsigned>&blocks) {
    Signal result(input.size(),std::vector<float>(input[0].size()));
    std::size_t offset=0,call=0;
    do {
        const auto n=std::min<std::size_t>(blocks[call++%blocks.size()],input[0].size()-offset);
        std::array<const float*,2> ip{};std::array<float*,2>op{};
        for(std::size_t c=0;c<input.size();++c){ip[c]=input[c].data()+offset;op[c]=result[c].data()+offset;}
        ConstAudioPort in{std::span(ip.data(),input.size())};AudioPort out{std::span(op.data(),input.size())};
        p.process({&in,1},{&out,1},static_cast<unsigned>(n));offset+=n;
    }while(offset<input[0].size());
    return result;
}
void rejectModel(const NamLstmModel&m,const ProcessSpec&s={},const NodeSpec&n=ampNode()) {
    bool rejected=false;try{auto ignored=makeNamLstmModule(n,s,m);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);
}
void rejectJson(const std::string &j) {
    bool rejected=false;try{auto ignored=decodeNamLstm(j);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);
}
struct ReferenceFiles {
    std::filesystem::path dir=std::filesystem::temp_directory_path()/("bessel-nam-reference-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ReferenceFiles(){if(!std::filesystem::create_directory(dir))throw std::runtime_error("reference directory collision");}
    ~ReferenceFiles(){std::error_code ec;std::filesystem::remove_all(dir,ec);}
};
std::string shellQuote(const std::filesystem::path&p) {
    std::string q="'";for(char c:p.string())q+=c=='\''?"'\\''":std::string(1,c);return q+"'";
}
void put(std::ostream&out,std::uint32_t v,unsigned n) {for(unsigned b=0;b<n;++b)out.put(static_cast<char>((v>>(8*b))&255));}
std::uint32_t get(std::istream&in,unsigned n) {
    std::uint32_t value=0;for(unsigned b=0;b<n;++b){const int c=in.get();if(c==EOF)throw std::runtime_error("truncated reference output");value|=std::uint32_t(c)<<(8*b);}return value;
}
void referenceWav(const std::filesystem::path&path,const Signal&x,unsigned rate) {
    std::ofstream out(path,std::ios::binary);const auto channels=static_cast<unsigned>(x.size()),bytes=static_cast<unsigned>(x[0].size()*channels*4);
    out.write("RIFF",4);put(out,36+bytes,4);out.write("WAVEfmt ",8);put(out,16,4);put(out,3,2);put(out,channels,2);put(out,rate,4);put(out,rate*channels*4,4);put(out,channels*4,2);put(out,32,2);out.write("data",4);put(out,bytes,4);
    for(std::size_t f=0;f<x[0].size();++f)for(unsigned c=0;c<channels;++c)put(out,std::bit_cast<std::uint32_t>(x[c][f]),4);
    if(!out)throw std::runtime_error("cannot write reference input");
}
Signal upstreamReference(const std::string&json,const Signal&input,unsigned rate,unsigned block) {
    ReferenceFiles files;
    {std::ofstream out(files.dir/"model.nam");out<<json;CHECK(bool(out));}
    referenceWav(files.dir/"input.wav",input,rate);
    const auto command=shellQuote(BESSEL_NAM_REFERENCE_PATH)+" "+shellQuote(files.dir/"model.nam")+" "+shellQuote(files.dir/"input.wav")+" "+shellQuote(files.dir/"output.wav")+" "+std::to_string(block);
    CHECK(std::system(command.c_str())==0);
    std::ifstream output(files.dir/"output.wav",std::ios::binary);CHECK(bool(output));
    CHECK(std::filesystem::file_size(files.dir/"output.wav")==44+input.size()*input[0].size()*4);
    output.seekg(22);CHECK(get(output,2)==input.size());CHECK(get(output,4)==rate);
    output.seekg(44);Signal result(input.size(),std::vector<float>(input[0].size()));
    for(std::size_t f=0;f<input[0].size();++f)for(std::size_t c=0;c<input.size();++c)result[c][f]=std::bit_cast<float>(get(output,4));
    return result;
}
}
BESSEL_TEST(nam_lstm_decode_accepts_supported_versions_and_preserves_weights,"nam_amp") {
    for(const auto version:{"0.5.0","0.5.4","0.6.0","0.7.0"}) {
        const auto m=decodeNamLstm(jsonFixture(version));
        CHECK(m.sampleRate==48000);CHECK(m.numLayers==1);CHECK(m.hiddenSize==1);CHECK(m.weights==fixture().weights);
    }
}
BESSEL_TEST(nam_lstm_decode_rejects_invalid_format_version_dimensions_and_weights,"nam_amp") {
    for(const auto version:{"0.4.0","0.7.1","0.8.0","1.0.0","0.5","0.5.0extra","-1.5.0"}) rejectJson(jsonFixture(version));
    rejectJson(jsonFixture("0.5.0","WaveNet"));rejectJson("{}");rejectJson("null");rejectJson("{");
    const auto good=jsonFixture();
    for(const auto replacement:{"0","2","-1","1.5","\"1\""}) {
        auto bad=good;const auto at=bad.find("\"input_size\":1");bad.replace(at,14,std::string("\"input_size\":")+replacement);rejectJson(bad);
    }
    auto tooLarge=std::string(16*1024*1024+1,' ');rejectJson(tooLarge);
    for(const auto key:{"in_channels","out_channels"})for(const auto value:{0,2}) {
        auto bad=nlohmann::json::parse(good);bad["config"][key]=value;rejectJson(bad.dump());
    }
    for(const auto key:{"num_layers","hidden_size"})for(const auto value:{0,-1,999}) {
        auto bad=nlohmann::json::parse(good);bad["config"][key]=value;rejectJson(bad.dump());
    }
    for(const auto key:{"sample_rate","weights"}){auto bad=nlohmann::json::parse(good);bad.erase(key);rejectJson(bad.dump());}
    for(const auto value:{"null","true","\"0.5\"","1e300"}) {
        auto bad=nlohmann::json::parse(good);bad["weights"][0]=nlohmann::json::parse(value);rejectJson(bad.dump());
    }
    auto missing=fixture();missing.weights.pop_back();rejectModel(missing);
    auto extra=fixture();extra.weights.push_back(0);rejectModel(extra);
    for(float bad:{std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}) {
        auto m=fixture();m.weights[0]=bad;rejectModel(m);
    }
    for(unsigned layers:{0u,5u}){auto m=fixture();m.numLayers=layers;rejectModel(m);}
    for(unsigned hidden:{0u,65u}){auto m=fixture();m.hiddenSize=hidden;rejectModel(m);}
}
BESSEL_TEST(nam_lstm_pristine_upstream_reference_fixture_and_multilayer,"nam_amp") {
    std::ifstream official(BESSEL_NAM_FIXTURE_PATH);CHECK(bool(official));
    const std::string officialJson((std::istreambuf_iterator<char>(official)),{});
    auto multi=nlohmann::json::parse(jsonFixture());
    multi["sample_rate"]=8002;multi["config"]["hidden_size"]=3;multi["config"]["num_layers"]=2;
    // Independent count for h=3: first layer 48+12+6, second 72+12+6, head 3+1.
    std::vector<float>w(160);for(unsigned k=0;k<w.size();++k)w[k]=float(int(k%13)-6)/20;multi["weights"]=w;
    for(const auto&json:{officialJson,multi.dump()}) {
        auto model=decodeNamLstm(json);auto module=makeNamLstmModule(ampNode(2),{model.sampleRate,127,8},model);
        Signal x(2,std::vector<float>(513));for(unsigned f=0;f<513;++f){x[0][f]=float(int(f%19)-9)/20;x[1][f]=float(int(f%23)-11)/20;}
        const auto reference=upstreamReference(json,x,static_cast<unsigned>(model.sampleRate),127);
        CHECK(reference==render(*module.processor,x,{0,1,31,127,257}));
        render(*module.processor,Signal(2,std::vector<float>(700,.8f)),{257});module.processor->reset();
        CHECK(reference==render(*module.processor,x,{64}));
        auto other=makeNamLstmModule(ampNode(2),{model.sampleRate,31,8},model);
        CHECK(reference==render(*other.processor,x,{31}));
    }
}
BESSEL_TEST(nam_lstm_prepare_rejects_invalid_process_contract,"nam_amp") {
    for(double bad:{0.,-1.,48000.5,768001.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
        auto m=fixture();m.sampleRate=bad;rejectModel(m,{bad,128,8});
    }
    rejectModel(fixture(),{44100,128,8});rejectModel(fixture(),{48000,0,8});
    rejectModel(fixture(),{48000,1048577,8});rejectModel(fixture(),{48000,128,65});
    rejectModel(fixture(),{},ampNode(0));rejectModel(fixture(),{},ampNode(3));rejectModel(fixture(),{48000,128,1},ampNode(2));
}
BESSEL_TEST(nam_lstm_descriptor_and_exact_warmup_reset_variable_blocks,"nam_amp") {
    auto a=makeNamLstmModule(ampNode(2),{48000,127,8},fixture());
    CHECK(a.descriptor.latencyFrames==0);CHECK(a.descriptor.tailFrames==0);CHECK(a.descriptor.warmupFrames==24000);
    CHECK(a.descriptor.algorithmVersion==1);CHECK(a.descriptor.parameterSchemaVersion==1);
    CHECK(a.descriptor.inputs[0].channels==2);CHECK(a.descriptor.outputs[0].channels==2);
    CHECK(a.descriptor.parameters.empty());CHECK(!a.processor->setParameter("gain",1));
    Signal x(2,std::vector<float>(4097));for(unsigned f=0;f<4097;++f){x[0][f]=float(int(f%31)-15)/50;x[1][f]=float(int(f%17)-8)/30;}
    const auto first=render(*a.processor,x,{0,1,31,127,257,4097});
    a.processor->reset();CHECK(first==render(*a.processor,x,{64}));
    auto fresh=makeNamLstmModule(ampNode(2),{48000,127,8},fixture());CHECK(first==render(*fresh.processor,x,{127}));
    // Changing caller-owned capture storage cannot alter prepared coefficients.
    auto changed=fixture();auto owned=makeNamLstmModule(ampNode(),{},changed);changed.weights.assign(changed.weights.size(),0);
    auto freshMono=makeNamLstmModule(ampNode(),{},fixture());
    CHECK(render(*owned.processor,{x[0]},{31})==render(*freshMono.processor,{x[0]},{31}));
}
BESSEL_TEST(nam_lstm_matches_independent_scalar_reference_and_nonzero_initial_state,"nam_amp") {
    // Independently apply the one-cell LSTM equations; removing prewarm or ignoring
    // serialized states produces a different first sample at this low training rate.
    auto m=fixture();m.sampleRate=2;
    auto module=makeNamLstmModule(ampNode(),{2,7,8},m);
    const auto y=render(*module.processor,{{.25f,-.5f,1.f,0.f}},{1,3});
    float h=.4f,c=-.6f;
    auto step=[&](float x){auto sig=[](float z){return 1.f/(1.f+std::exp(-z));};
        const float i=sig(.2f*x+.3f*h+.1f), f=sig(-.1f*x+.4f*h+.2f),g=std::tanh(.7f*x-.2f*h-.1f),o=sig(.5f*x+.1f*h+.3f);
        c=f*c+i*g;h=o*std::tanh(c);return .8f*h+.05f;};
    step(0); // Exactly sampleRate/2=1 warmup frame, not a rounded 7-frame block.
    for(unsigned f=0;f<4;++f)CHECK_NEAR(y[0][f],step(std::array{.25f,-.5f,1.f,0.f}[f]),1e-6);
}
BESSEL_TEST(nam_lstm_channels_instances_and_process_reset_have_no_heap_activity,"nam_amp") {
    auto a=makeNamLstmModule(ampNode(2),{48000,31,8},fixture()),b=makeNamLstmModule(ampNode(),{48000,31,8},fixture());
    Signal input(2,std::vector<float>(512));input[0][0]=1;input[0][30]=-.8f;
    auto result=render(*a.processor,input,{31});auto mono=render(*b.processor,{input[1]},{31});CHECK(result[1]==mono[0]);
    std::array<float,4097> left{},right{};left[0]=1;
    std::array<const float*,2>ip{left.data(),right.data()};std::array<float*,2>op{left.data(),right.data()};
    ConstAudioPort in{ip};AudioPort out{op};std::size_t allocations,deallocations;
    {AllocationProbe probe;
        const auto allowed=Eigen::internal::is_malloc_allowed();Eigen::internal::set_is_malloc_allowed(false);
        a.processor->process({&in,1},{&out,1},0);a.processor->process({&in,1},{&out,1},4097);a.processor->reset();a.processor->process({&in,1},{&out,1},4097);
        Eigen::internal::set_is_malloc_allowed(allowed);allocations=allocationCount;deallocations=deallocationCount;}
    CHECK(allocations==0);CHECK(deallocations==0);
}
#endif
