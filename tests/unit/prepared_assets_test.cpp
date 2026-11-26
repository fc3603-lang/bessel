#include <cmath>
#include "bessel/assets/prepared_assets.hpp"
#include "support/test_modules.hpp"
#include <bit>
#include <chrono>
#include <filesystem>
#include <fstream>
using namespace bessel;
using namespace bessel::test;
namespace {
void le(std::string &s, std::uint32_t v, unsigned width) { for (unsigned i=0;i<width;++i) s += char((v>>(8*i))&255); }
void set(std::string &s, std::size_t p, std::uint32_t v, unsigned width) { for(unsigned i=0;i<width;++i) s[p+i]=char((v>>(8*i))&255); }
std::string chunk(std::string id, const std::string &payload) { le(id,static_cast<unsigned>(payload.size()),4); id+=payload; if(payload.size()%2) id+='\0'; return id; }
std::string wave(unsigned format,unsigned bits,unsigned channels,const std::string &data) {
    std::string fmt; le(fmt,format,2); le(fmt,channels,2); le(fmt,48000,4); le(fmt,48000*channels*(bits/8),4); le(fmt,channels*(bits/8),2); le(fmt,bits,2);
    std::string s="WAVE"; s+=chunk("JUNK","abc"); s+=chunk("fmt ",fmt); s+=chunk("data",data);
    std::string out="RIFF"; le(out,static_cast<unsigned>(s.size()),4); return out+s;
}
std::string floatWave() { std::string samples; le(samples,0x3f000000,4); le(samples,0xbe800000,4); return wave(3,32,1,samples); }
void badWav(std::string bytes) { bool threw=false; try { auto ignored=decodeCabWav(bytes); } catch(const std::invalid_argument &) { threw=true; } CHECK(threw); }
struct File {
    std::filesystem::path path;
    explicit File(std::string_view bytes) {
        static unsigned serial=0;
        path=std::filesystem::temp_directory_path()/("bessel-m5-assets-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(serial++)+".wav");
        write(bytes);
    }
    void write(std::string_view bytes) { std::ofstream f(path,std::ios::binary|std::ios::trunc); f.write(bytes.data(),static_cast<std::streamsize>(bytes.size())); CHECK(bool(f)); }
    ~File() { std::error_code e; std::filesystem::remove(path,e); }
};
RigPreset preset(const File &f,std::string_view bytes) {
    RigPreset p; p.graph=identity(); NodeSpec c=node("cab","gain"); c.typeId="cab.ir";
    p.graph.nodes.insert(p.graph.nodes.begin()+1,c); p.graph.connections={wire("i","cab"),wire("cab","o")};
    p.assets={{"cab",f.path.string(),sha256(bytes)}}; return p;
}
}
BESSEL_TEST(assets_wav_pcm_and_float_literal_values, "assets") {
    for (unsigned bits : {16u,24u,32u}) {
        std::string data;
        for(auto v : {0u, 1u<<(bits-2), 1u<<(bits-1), (1u<<(bits-1))-1}) le(data,v,bits/8);
        auto h=decodeCabWav(wave(1,bits,2,data)); CHECK(h.sampleRate==48000); CHECK(h.channels.size()==2);
        CHECK(h.channels[0].size()==2); CHECK_NEAR(h.channels[0][0],0,0); CHECK_NEAR(h.channels[1][0],.5,0); CHECK_NEAR(h.channels[0][1],-1,0);
        CHECK_NEAR(h.channels[1][1],1.-1./double(std::uint64_t{1}<<(bits-1)),1e-7);
    }
    auto f=decodeCabWav(floatWave()); CHECK(f.channels.size()==1); CHECK(f.channels[0]==std::vector<float>({.5f,-.25f}));
}
BESSEL_TEST(assets_wav_rejects_malformed_chunks_and_formats, "assets") {
    auto good=floatWave(); badWav(""); badWav(good.substr(0,good.size()-1));
    auto b=good; b[0]='X'; badWav(b); b=good; set(b,4,1,4); badWav(b);
    b=good; set(b,16,0xffffffffu,4); badWav(b);
    // JUNK occupies 12 bytes; fmt starts at 24, body at 32; data begins at 48.
    for(auto change : {std::pair{32u,0xfffeu}, {34u,3u}, {44u,3u}, {46u,24u}}) { b=good; set(b,change.first,change.second,2); badWav(b); }
    b=good; set(b,36,0,4); badWav(b); b=good; set(b,40,123,4); badWav(b);
    b=good; set(b,52,3,4); b.resize(60); set(b,4,52,4); badWav(b);
    b=good; b+=good.substr(24,24); set(b,4,static_cast<unsigned>(b.size()-8),4); badWav(b);
    b=good; b+=good.substr(48); set(b,4,static_cast<unsigned>(b.size()-8),4); badWav(b);
    b=good; b.resize(56); set(b,52,0,4); set(b,4,48,4); badWav(b);
    std::string data; le(data,0x7fc00000,4); badWav(wave(3,32,1,data)); data.clear(); le(data,0x7f800000,4); badWav(wave(3,32,1,data));
    badWav(wave(1,16,1,std::string(65537*2,'\0')));
    b=good; b.erase(23,1); set(b,4,static_cast<unsigned>(b.size()-8),4); badWav(b);
}
BESSEL_TEST(assets_hash_owned_factories_and_failed_recompile_preserve_engine, "assets") {
    auto bytes=floatWave(); File file(bytes); auto p=preset(file,bytes);
    auto prepared=preparePresetRegistry(p); CHECK(prepared);
    CHECK(compilePreset(p,{},{}));
    std::filesystem::remove(file.path);
    Engine e; e.prepare({}); CHECK(e.loadRig(p.graph,{},*prepared.value).empty());
    // The IR {0.5, -0.25} is played at unit energy: divided by sqrt(0.3125).
    const float g=1/std::sqrt(.3125f);
    checkSignal(run(e,{{1,0,0}})[0],{.5f*g,-.25f*g,0});
    auto failed=compilePreset(p,{},{}); CHECK(!failed); CHECK(!failed.diagnostics.empty()); CHECK(failed.diagnostics[0].nodeId=="cab");
    e.reset(); checkSignal(run(e,{{1,0,0}})[0],{.5f*g,-.25f*g,0});
    file.write("changed bytes"); auto mismatch=preparePresetRegistry(p); CHECK(!mismatch); CHECK(mismatch.diagnostics[0].nodeId=="cab");
    p.assets[0].sha256=sha256("changed bytes"); CHECK(!preparePresetRegistry(p));
}
BESSEL_TEST(assets_manifest_missing_multiple_and_utility_compatibility, "assets") {
    auto bytes=floatWave(); File file(bytes),second(bytes); auto p=preset(file,bytes);
    auto missing=p; missing.assets.clear(); auto r=preparePresetRegistry(missing); CHECK(!r); CHECK(r.diagnostics[0].nodeId=="cab");
    p.assets.push_back({"cab",second.path.string(),sha256(bytes)}); CHECK(!preparePresetRegistry(p));
    RigPreset utility; utility.graph=identity(); utility.assets={{"i",file.path.string(),sha256(bytes)}}; CHECK(preparePresetRegistry(utility));
    utility.assets[0].sha256=std::string(64,'0'); CHECK(!preparePresetRegistry(utility));
    utility.assets[0].sha256=sha256(bytes); utility.schemaVersion=99; CHECK(!preparePresetRegistry(utility));
}
BESSEL_TEST(assets_rates_channel_layout_and_file_budget_are_rejected, "assets") {
    auto bytes=floatWave(); File file(bytes); auto p=preset(file,bytes);
    CHECK(compilePreset(p,{},ProcessSpec{44100,128,8})); // Converted to the processing rate.
    std::string stereo; le(stereo,0,4); le(stereo,0,4); bytes=wave(3,32,2,stereo); file.write(bytes); p.assets[0].sha256=sha256(bytes);
    CHECK(!compilePreset(p,{},{}));
    file.write(std::string(16*1024*1024+1,'x')); p.assets[0].sha256=std::string(64,'0');
    auto r=preparePresetRegistry(p); CHECK(!r); CHECK(r.diagnostics[0].nodeId=="cab");
}

BESSEL_TEST(assets_total_budget_counts_every_manifest_file, "assets") {
    std::string bytes(14*1024*1024,'x'); File file(bytes);
    RigPreset p; p.graph=identity(); const auto digest=sha256(bytes);
    for(unsigned i=0;i<5;++i) {
        const auto id="utility"+std::to_string(i);
        p.graph.nodes.push_back(node(id,"gain"));
        p.assets.push_back({id,file.path.string(),digest});
    }
    auto result=preparePresetRegistry(p); CHECK(!result);
    CHECK(result.diagnostics[0].nodeId=="utility4");
    CHECK(result.diagnostics[0].message.find("64 MiB")!=std::string::npos);
}
#if !BESSEL_ENABLE_NAM
BESSEL_TEST(assets_disabled_nam_is_explicit_and_cab_still_prepares, "assets") {
    auto bytes=floatWave(); File file(bytes); auto p=preset(file,bytes);
    CHECK(preparePresetRegistry(p));
    p.graph.nodes[1].typeId="amp.nam.lstm";
    auto result=preparePresetRegistry(p); CHECK(!result);
    CHECK(result.diagnostics[0].nodeId=="cab");
    CHECK(result.diagnostics[0].message.find("NAM backend is disabled")!=std::string::npos);
}
#endif

BESSEL_TEST(assets_large_cab_state_obeys_device_budget, "assets") {
    std::string samples(65536 * 4, '\0');
    auto bytes=wave(3,32,1,samples); File file(bytes); auto p=preset(file,bytes);
    DeviceProfile profile; profile.maxBufferSamples=100000;
    auto result=compilePreset(p,profile,{});
    CHECK(!result); CHECK(!result.diagnostics.empty()); CHECK(result.diagnostics[0].code=="buffer_budget");
}

BESSEL_TEST(assets_state_budget_precedes_all_factories_and_checks_overflow, "assets") {
    auto rig=identity(); rig.nodes[1].typeId="costly";
    auto registry=makeBuiltinRegistry(); unsigned calls=0;
    registry.add("costly", [&calls](const NodeSpec &, const ProcessSpec &) -> ModuleDefinition {
        ++calls; throw std::runtime_error("factory called");
    }, [](const NodeSpec &, const ProcessSpec &) { return UINT64_MAX; });
    auto result=compileRig(rig,{}, {},registry);
    CHECK(!result); CHECK(result.diagnostics[0].code=="buffer_budget"); CHECK(calls==0);
    registry.add("costly", [&calls](const NodeSpec &, const ProcessSpec &) -> ModuleDefinition {
        ++calls; throw std::runtime_error("factory called");
    }, [](const NodeSpec &, const ProcessSpec &) { return std::uint64_t{600}; });
    rig.nodes.push_back(rig.nodes[1]); rig.nodes.back().instanceId="other";
    DeviceProfile profile; profile.maxBufferSamples=1500;
    result=compileRig(rig,profile,{},registry);
    CHECK(!result); CHECK(result.diagnostics[0].code=="buffer_budget"); CHECK(calls==0);
}

BESSEL_TEST(assets_two_cabs_fit_sufficient_budget, "assets") {
    auto bytes=floatWave(); File file(bytes); auto p=preset(file,bytes);
    auto second=p.graph.nodes[1]; second.instanceId="cab2";
    p.graph.nodes.insert(p.graph.nodes.begin()+2,second);
    p.graph.connections={wire("i","cab"),wire("cab","cab2"),wire("cab2","o")};
    p.assets.push_back({"cab2",file.path.string(),sha256(bytes)});
    CHECK(compilePreset(p,{},{}));
}

#if BESSEL_ENABLE_NAM
// A prepared NAM model carries its panel (23): the panel's parameters and bypass, defaults that
// leave the model as it was, and Level exactly in dB after the model.
BESSEL_TEST(assets_nam_model_has_its_panel, "assets") {
    const std::string json = "{\"version\":\"0.5.0\",\"architecture\":\"LSTM\",\"sample_rate\":48000,\"config\":"
                             "{\"input_size\":1,\"hidden_size\":1,\"num_layers\":1},\"weights\":"
                             "[0.2,0.3,-0.1,0.4,0.7,-0.2,0.5,0.1,0.1,0.2,-0.1,0.3,0.4,-0.6,0.8,0.05]}";
    File file(json);
    RigPreset p; p.graph=identity(); NodeSpec a=node("amp","gain"); a.typeId="amp.nam.lstm";
    p.graph.nodes.insert(p.graph.nodes.begin()+1,a); p.graph.connections={wire("i","amp"),wire("amp","o")};
    p.assets={{"amp",file.path.string(),sha256(json)}};
    auto prepared=preparePresetRegistry(p); CHECK(prepared);
    const ProcessSpec spec{48000,128,2};
    const auto render=[&](std::vector<std::pair<const char*,float>> set) {
        auto module=prepared.value->create(p.graph.nodes[1],spec);
        std::vector<std::string> ids; for(const auto&d:module.descriptor.parameters) ids.push_back(d.id);
        CHECK((ids==std::vector<std::string>{"input","gain","tight","bass","mid","treble","presence","level","bypass"}));
        for(auto [id,value]:set) CHECK(module.processor->setParameter(id,value));
        std::vector<float> x(4800),y(4800);
        for(std::size_t n=0;n<x.size();++n) x[n]=.3f*static_cast<float>(std::sin(2*3.14159265*220*double(n)/48000));
        for(std::size_t at=0;at<x.size();at+=128) {
            const auto n=static_cast<std::uint32_t>(std::min<std::size_t>(128,x.size()-at));
            const float*in[1]{x.data()+at}; float*out[1]{y.data()+at};
            const ConstAudioPort ip{std::span<const float*const>(in,1)}; const AudioPort op{std::span<float*const>(out,1)};
            module.processor->process({&ip,1},{&op,1},n);
        }
        return y;
    };
    const auto plain=render({}), quieter=render({{"level",-6.0206f}}), driven=render({{"gain",12}});
    double peak=0;
    for(std::size_t n=0;n<plain.size();++n) { CHECK_NEAR(quieter[n],plain[n]*.5f,1e-5); peak=std::max(peak,double(std::abs(plain[n]))); }
    CHECK(peak>1e-3);
    double moved=0; for(std::size_t n=0;n<plain.size();++n) moved=std::max(moved,double(std::abs(driven[n]-plain[n])));
    CHECK(moved>1e-3); // Gain goes into the model.
}
#endif

// Schema 6: a Cab takes a microphone B file (role "b"). The same file may serve both
// microphones; one file per role; only "" and "b"; only a Cab takes a B file. Prepared, Dual
// with B at 0 dB plays both (twice A here, the same IR).
BESSEL_TEST(assets_cab_microphone_b_role, "assets") {
    auto bytes=floatWave(); File file(bytes); auto p=preset(file,bytes);
    p.assets.push_back({"cab",file.path.string(),sha256(bytes),"b"});
    CHECK(validatePreset(p));
    auto decoded=decodePreset(*encodePreset(p).value); CHECK(decoded);
    CHECK(decoded.value->assets.size()==2 && decoded.value->assets[1].role=="b");
    auto twice=p; twice.assets.push_back({"cab",file.path.string(),sha256(bytes),"b"}); CHECK(!validatePreset(twice));
    auto odd=p; odd.assets[1].role="c"; CHECK(!validatePreset(odd));
    auto prepared=preparePresetRegistry(p); CHECK(prepared);
    const ProcessSpec spec{48000,128,1};
    auto render=[&](std::vector<std::pair<const char*,float>> set) {
        auto module=prepared.value->create(p.graph.nodes[1],spec);
        for(auto [id,v]:set) CHECK(module.processor->setParameter(id,v));
        std::vector<float> x(256,0.f),y(256); x[0]=1;
        const float*in[1]{x.data()}; float*out[1]{y.data()};
        const ConstAudioPort ip{std::span<const float*const>(in,1)}; const AudioPort op{std::span<float*const>(out,1)};
        module.processor->process({&ip,1},{&op,1},128);
        module.processor->process({&ip,1},{&op,1},0);
        return y;
    };
    const auto single=render({}), dual=render({{"mode",1},{"b_level",0}});
    for(std::size_t n=0;n<4;++n) CHECK_NEAR(dual[n],2*single[n],1e-6);
    CHECK(std::abs(single[0])>.1f);
    auto player=p; player.graph.nodes[1].typeId="ir.player"; CHECK(!preparePresetRegistry(player));
    // An older schema has no role: a B file cannot be written there.
    CHECK(!encodePresetAsSchema(p,5));
    // Reset clears B's ringing too: after a reset mid-tail, silence stays silence.
    auto module=prepared.value->create(p.graph.nodes[1],spec);
    CHECK(module.processor->setParameter("mode",1)); CHECK(module.processor->setParameter("b_level",0));
    CHECK(module.processor->setParameter("a_level",-60)); CHECK(module.processor->setParameter("b_delay",3));
    std::vector<float> x(128,0.f),y(128); x[0]=1;
    const float*in[1]{x.data()}; float*out[1]{y.data()};
    const ConstAudioPort ip{std::span<const float*const>(in,1)}; const AudioPort op{std::span<float*const>(out,1)};
    module.processor->process({&ip,1},{&op,1},128); // B's delayed response (3 ms) is still to come.
    module.processor->reset();
    x[0]=0;
    for(int block=0;block<4;++block) { module.processor->process({&ip,1},{&op,1},128); for(const float v:y) CHECK(v==0); }
}
