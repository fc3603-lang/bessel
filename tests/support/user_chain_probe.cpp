#include "bessel/application/rig_service.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/allocation_probe.hpp"
#include "wav.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <unistd.h>

using namespace bessel;
namespace {
void require(bool condition, const char *message) { if (!condition) throw std::runtime_error(message); }
std::string read(const std::filesystem::path &p) {
    std::ifstream f(p, std::ios::binary); require(bool(f), "cannot open file");
    std::string bytes{std::istreambuf_iterator<char>(f), {}}; require(!f.bad(), "cannot read file"); return bytes;
}
void saveExclusive(const std::filesystem::path &path, std::string_view bytes) {
    const int fd=::open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    require(fd>=0,"cannot exclusively create state");
    std::size_t offset=0;
    while (offset<bytes.size()) {
        const auto count=::write(fd,bytes.data()+offset,bytes.size()-offset);
        if (count<0 && errno==EINTR) continue;
        if (count<=0) { close(fd); throw std::runtime_error("state write failed"); }
        offset+=static_cast<std::size_t>(count);
    }
    require(close(fd)==0,"state close failed");
}
NodeSpec node(std::string id, std::string type) { NodeSpec n; n.instanceId=std::move(id); n.typeId=std::move(type); return n; }
Connection wire(std::string a, std::string b, std::string out="out", std::string in="in") {
    return {std::move(a),std::move(out),std::move(b),std::move(in),PortKind::audio};
}
RigPreset makePreset(const std::filesystem::path &nam, const std::filesystem::path &ir) {
    RigPreset p;
    auto gain=node("gain","utility.gain"); gain.gain=.5f;
    p.graph={"user-chain",{node("input","utility.input"),node("split","utility.split"),
        node("amp-a","amp.nam.wavenet"),node("cab-a","cab.ir"),gain,
        node("amp-b","amp.nam.wavenet"),node("cab-b","cab.ir"),
        node("merge","utility.merge"),node("output","utility.output")},
        {wire("input","split"),wire("split","amp-a","a"),wire("amp-a","cab-a"),
         wire("cab-a","merge","out","a"),wire("split","gain","b"),
         wire("gain","amp-b"),wire("amp-b","cab-b"),wire("cab-b","merge","out","b"),
         wire("merge","output")}};
    auto nh=sha256(read(nam)), ih=sha256(read(ir));
    p.assets={{"amp-a",nam.string(),nh},{"amp-b",nam.string(),nh},
              {"cab-a",ir.string(),ih},{"cab-b",ir.string(),ih}};
    return p;
}
void accepted(RigService &service, BeginResult result) {
    require(result.outcome==RequestOutcome::accepted, "request not accepted");
    auto receipt=service.readRequest(result.ticket);
    if (receipt.state!=RequestState::commitQueued) {
        for (const auto &d:receipt.diagnostics) std::cerr << d.code << ": " << d.nodeId << ": " << d.message << '\n';
        throw std::runtime_error("request not queued");
    }
}
std::vector<float> run(RealtimeEngine &engine, const std::vector<float> &input, bool variable,
                       std::size_t &allocations, std::size_t &frees) {
    std::vector<float> output(input.size());
    constexpr std::array<unsigned,7> sizes{1,127,13,64,128,7,89};
    for (std::size_t offset=0, block=0;offset<input.size();++block) {
        auto n=std::min<std::size_t>(variable?sizes[block%sizes.size()]:128,input.size()-offset);
        const float *in[]={input.data()+offset}; float *out[]={output.data()+offset};
        { bessel::test::AllocationProbe probe; engine.process({in,out,static_cast<std::uint32_t>(n)});
          allocations+=bessel::test::allocationCount; frees+=bessel::test::deallocationCount; }
        offset+=n;
    }
    return output;
}
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        auto name=(std::filesystem::temp_directory_path()/"bessel-chain-state-XXXXXX").string();
        std::vector<char> buffer(name.begin(),name.end()); buffer.push_back('\0');
        int fd=mkstemp(buffer.data()); require(fd>=0,"cannot create temporary state"); close(fd); path=buffer.data();
    }
    ~Temporary() { std::error_code ec; std::filesystem::remove(path,ec); }
};
void restoreProcess(const std::filesystem::path &statePath, const std::filesystem::path &input,
                    const std::filesystem::path &output) {
    require(!std::filesystem::exists(output),"output already exists");
    auto wav=offline::readWav(input);
    require(wav.channels==1 && wav.sampleRate==48000 && !wav.samples.empty(),"input must be nonempty mono 48 kHz WAV");
    const auto stateBytes=read(statePath);
    auto decoded=decodeDawState(stateBytes); require(bool(decoded),"state decode failed");
    RealtimeEngine engine; RigService service(engine,[](auto task){task();});
    accepted(service,service.beginRestore(*decoded.value,{},1));
    std::size_t allocations=0,frees=0;
    auto restored=run(engine,wav.samples,true,allocations,frees);
    require(allocations==0 && frees==0,"audio processing allocated or freed memory");
    require(std::all_of(restored.begin(),restored.end(),[](float x){return std::isfinite(x);}),"nonfinite output");
    // This support executable is used only in test-owned temporary directories.
    const int fd=::open(output.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    require(fd>=0,"cannot exclusively create output"); close(fd);
    offline::writeWav(output,{48000,1,std::move(restored)});
    std::cout << "{\"frames\":" << wav.frames() << ",\"crossProcessRestored\":true,\"processId\":"
              << getpid() << ",\"stateSha256\":\"" << sha256(stateBytes) << "\",\"allocations\":"
              << allocations << ",\"frees\":" << frees << "}\n";
}
}
int main(int argc,char **argv) {
    try {
        if (argc==5 && std::string_view(argv[1])=="--restore") {
            restoreProcess(argv[2],argv[3],argv[4]); return 0;
        }
        require(argc==6 || argc==7,"usage: probe NAM_PATH IR_PATH INPUT_WAV OUTPUT_WAV REOPENED_WAV [STATE] | --restore STATE INPUT_WAV OUTPUT_WAV");
        std::filesystem::path output=argv[4], reopenedPath=argv[5];
        require(!std::filesystem::exists(output) && !std::filesystem::exists(reopenedPath),"output already exists");
        require(std::filesystem::absolute(output).lexically_normal()!=std::filesystem::absolute(reopenedPath).lexically_normal(),"output paths must differ");
        auto wav=offline::readWav(argv[3]);
        require(wav.channels==1 && wav.sampleRate==48000 && !wav.samples.empty(),"input must be nonempty mono 48 kHz WAV");
        auto preset=makePreset(std::filesystem::absolute(argv[1]),std::filesystem::absolute(argv[2]));
        RealtimeEngine original; RigService service(original,[](auto task){task();});
        auto request=service.beginPreset(preset,{},1); accepted(service,request);
        std::size_t allocations=0,frees=0;
        auto first=run(original,wav.samples,false,allocations,frees);
        auto before=original.readApplied(); require(before.ticket==request.ticket,"initial graph not applied");
        auto state=original.readDawState(); require(bool(state),"state unavailable");
        auto encoded=encodeDawState(*state); require(bool(encoded),"state encode failed");
        Temporary temp;
        const auto statePath=argc==7?std::filesystem::path(argv[6]):temp.path;
        if (argc==7) saveExclusive(statePath,*encoded.value);
        else { std::ofstream f(statePath,std::ios::binary|std::ios::trunc); f.write(encoded.value->data(),static_cast<std::streamsize>(encoded.value->size())); require(bool(f),"state write failed"); }
        auto decoded=decodeDawState(read(statePath)); require(bool(decoded),"state decode failed");
        RealtimeEngine reopened; RigService reopenedService(reopened,[](auto task){task();});
        accepted(reopenedService,reopenedService.beginRestore(*decoded.value,{},1));
        auto restored=run(reopened,wav.samples,true,allocations,frees);
        float restoredError=0;
        for (std::size_t n=0;n<first.size();++n) restoredError=std::max(restoredError,std::abs(first[n]-restored[n]));
        // This comparison intentionally changes callback block partitioning;
        // use the WaveNet float/GEMM block-invariance contract, not bit equality.
        require(restoredError<=1e-5f,"restored/variable-block output differs");
        RealtimeEngine twin; RigService twinService(twin,[](auto task){task();});
        accepted(twinService,twinService.beginRestore(*decoded.value,{},1));
        auto twinFirst=run(twin,wav.samples,false,allocations,frees);
        require(first==twinFirst,"control history differs");
        auto bad=preset; bad.assets[0].sha256.assign(64,'0');
        auto failed=service.beginPreset(bad,{},2); require(failed.outcome==RequestOutcome::accepted,"bad request not accepted for validation");
        require(service.readRequest(failed.ticket).state==RequestState::rejected,"bad asset was not rejected");
        auto after=original.readApplied(); require(after.generation==before.generation && after.rigId==before.rigId && after.ticket==before.ticket,"applied graph changed");
        auto subsequent=run(original,wav.samples,false,allocations,frees);
        auto control=run(twin,wav.samples,false,allocations,frees);
        require(subsequent==control,"rejected request changed subsequent audio");
        after=original.readApplied(); require(after.generation==before.generation && after.rigId==before.rigId && after.ticket==before.ticket,"applied graph changed after audio");
        require(allocations==0 && frees==0,"audio processing allocated or freed memory");
        require(std::all_of(first.begin(),first.end(),[](float x){return std::isfinite(x);}),"nonfinite output");
        int firstFd=::open(output.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
        require(firstFd>=0,"cannot exclusively create output"); close(firstFd);
        int secondFd=::open(reopenedPath.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
        if (secondFd<0) { std::error_code ec; std::filesystem::remove(output,ec); throw std::runtime_error("cannot exclusively create reopened output"); }
        close(secondFd);
        try {
            offline::writeWav(output,{48000,1,std::move(first)});
            offline::writeWav(reopenedPath,{48000,1,std::move(restored)});
        } catch (...) { std::error_code ec; std::filesystem::remove(output,ec); std::filesystem::remove(reopenedPath,ec); throw; }
        std::cout << "{\"frames\":" << wav.frames() << ",\"processId\":" << getpid() << ",\"restored_equal\":true,\"restoredMaxAbsError\":" << restoredError << ",\"rejected_preserved\":true,\"allocations\":" << allocations << ",\"frees\":" << frees << "}\n";
        return 0;
    } catch(const std::exception &e) { std::cerr << "user-chain probe: " << e.what() << '\n'; return 1; }
}
