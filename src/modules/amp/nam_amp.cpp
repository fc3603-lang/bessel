#include "bessel/modules/nam_amp.hpp"
#include "lstm.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace bessel {
namespace {
static_assert(std::is_same_v<NAM_SAMPLE,float>,"BESSEL NAM and every consumer require NAM_SAMPLE_FLOAT");
[[noreturn]] void invalid(const char* message) { throw std::invalid_argument(message); }
bool validRate(double rate) {
    return std::isfinite(rate)&&rate>=1&&rate<=768000&&std::floor(rate)==rate;
}
std::size_t weightCount(unsigned layers,unsigned h) {
    // Each cell: row-major 4h*(input+h), bias 4h, serialized h0/c0 2h.
    return 4*h*(1+h)+6*h+(layers-1)*(8*h*h+6*h)+h+1;
}
void validate(const NamLstmModel&m) {
    if(!validRate(m.sampleRate))invalid("NAM LSTM requires a known integral sample rate in [1,768000]");
    if(m.numLayers<1||m.numLayers>4||m.hiddenSize<1||m.hiddenSize>64)
        invalid("NAM LSTM supports layers 1..4 and hidden_size 1..64");
    if(m.weights.size()!=weightCount(m.numLayers,m.hiddenSize))invalid("NAM LSTM weight count mismatch");
    for(const auto w:m.weights)if(!std::isfinite(w))invalid("NAM LSTM weights must be finite");
}
unsigned dimension(const nlohmann::json&value,unsigned low,unsigned high) {
    if(!value.is_number_integer())invalid("NAM LSTM dimension must be an integer");
    if(value.is_number_unsigned()) {
        const auto n=value.get<std::uint64_t>();if(n<low||n>high)invalid("NAM LSTM dimension outside supported range");return static_cast<unsigned>(n);
    }
    const auto n=value.get<std::int64_t>();if(n<low||n>high)invalid("NAM LSTM dimension outside supported range");return static_cast<unsigned>(n);
}
bool supportedVersion(std::string_view version) {
    std::array<unsigned,3> parts{};
    for(unsigned i=0;i<3;++i) {
        const auto dot=version.find('.');const auto part=version.substr(0,dot);
        if(part.empty()||(part.size()>1&&part[0]=='0'))return false;
        auto [end,ec]=std::from_chars(part.data(),part.data()+part.size(),parts[i]);
        if(ec!=std::errc{}||end!=part.data()+part.size())return false;
        if(i<2){if(dot==std::string_view::npos)return false;version.remove_prefix(dot+1);}
        else if(dot!=std::string_view::npos)return false;
    }
    return parts[0]==0&&parts[1]>=5&&parts[1]<=7&&(parts[1]!=7||parts[2]==0);
}
class NamProcessor final:public Processor {
public:
    NamProcessor(unsigned channels,const ProcessSpec&spec,const NamLstmModel&data)
        : channels_(channels),block_(spec.maxBlockFrames),input_(channels*static_cast<std::size_t>(block_)),output_(channels*static_cast<std::size_t>(block_)) {
        nam::ScopedPrewarmOnResetDefault noPrewarm(false);
        std::vector<float> weights=data.weights;
        models_.reserve(channels);
        for(unsigned c=0;c<channels;++c) {
            models_.push_back(std::make_unique<nam::lstm::LSTM>(1,1,static_cast<int>(data.numLayers),1,static_cast<int>(data.hiddenSize),weights,data.sampleRate));
            auto&model=*models_.back();
            model.Reset(spec.sampleRate,static_cast<int>(block_));
            float*ip=input_.data()+c*block_;float*op=output_.data()+c*block_;
            auto remaining=static_cast<std::uint32_t>(data.sampleRate)/2;
            while(remaining) {
                const auto n=std::min(block_,remaining);model.process(&ip,&op,static_cast<int>(n));remaining-=n;
            }
            model.BesselCaptureResetState();
        }
        std::fill(output_.begin(),output_.end(),0.f);
    }
    void process(std::span<const ConstAudioPort> inputs,std::span<const AudioPort> outputs,std::uint32_t frames) noexcept override {
        if(frames==0||outputs.empty())return;
        for(std::uint32_t at=0;at<frames;) {
            const auto n=std::min(block_,frames-at);
            // Stage every channel before writes, including exact in-place channel permutations.
            for(unsigned c=0;c<channels_;++c) {
                auto*buffer=input_.data()+c*block_;
                const auto*source=inputs.empty()||c>=inputs[0].channels.size()?nullptr:inputs[0].channels[c];
                if(source)std::copy_n(source+at,n,buffer);else std::fill_n(buffer,n,0.f);
            }
            for(unsigned c=0;c<channels_;++c) {
                float*ip=input_.data()+c*block_;float*op=output_.data()+c*block_;
                models_[c]->process(&ip,&op,static_cast<int>(n));
            }
            for(unsigned c=0;c<channels_;++c)std::copy_n(output_.data()+c*block_,n,outputs[0].channels[c]+at);
            at+=n;
        }
    }
    void reset() noexcept override {
        for(auto&m:models_)m->BesselResetState();
        std::fill(input_.begin(),input_.end(),0.f);std::fill(output_.begin(),output_.end(),0.f);
    }
private:
    unsigned channels_;std::uint32_t block_;
    std::vector<float> input_,output_;
    std::vector<std::unique_ptr<nam::lstm::LSTM>>models_;
};
} // namespace
NamLstmModel decodeNamLstm(std::string_view bytes) {
    if(bytes.empty()||bytes.size()>16*1024*1024)invalid("NAM LSTM file must contain 1..16MiB bytes");
    try {
        const auto j=nlohmann::json::parse(bytes.begin(),bytes.end());
        if(!j.is_object()||!j.at("version").is_string()||!supportedVersion(j.at("version").get<std::string>()))
            invalid("unsupported NAM file version: expected 0.5.0 through 0.7.0");
        if(j.at("architecture")!="LSTM")invalid("unsupported NAM architecture: only LSTM is supported");
        const auto&cfg=j.at("config");
        if(!cfg.is_object())invalid("NAM LSTM config must be an object");
        dimension(cfg.at("input_size"),1,1);
        for(const auto key:{"in_channels","out_channels"})if(cfg.contains(key))dimension(cfg.at(key),1,1);
        NamLstmModel result;
        result.numLayers=dimension(cfg.at("num_layers"),1,4);result.hiddenSize=dimension(cfg.at("hidden_size"),1,64);
        if(!j.at("sample_rate").is_number())invalid("NAM LSTM sample rate must be numeric");
        result.sampleRate=j.at("sample_rate").get<double>();
        const auto&weights=j.at("weights");
        if(!weights.is_array()||weights.size()!=weightCount(result.numLayers,result.hiddenSize))invalid("NAM LSTM weight count mismatch");
        result.weights.reserve(weights.size());
        for(const auto&w:weights) {
            if(!w.is_number())invalid("NAM LSTM weights must be numbers");
            const auto value=w.get<double>();
            if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())invalid("NAM LSTM weights must be finite float values");
            result.weights.push_back(static_cast<float>(value));
        }
        validate(result);return result;
    }catch(const nlohmann::json::exception&){invalid("invalid NAM LSTM JSON or required field type");}
}
ModuleDefinition makeNamLstmModule(const NodeSpec&node,const ProcessSpec&spec,const NamLstmModel&model) {
    validate(model);
    if(!validRate(spec.sampleRate)||spec.sampleRate!=model.sampleRate)invalid("NAM LSTM process/model sample rate mismatch");
    if(spec.maxBlockFrames==0||spec.maxBlockFrames>1048576||spec.maxChannels==0||spec.maxChannels>64)
        invalid("invalid NAM LSTM process capacity");
    if((node.channels!=1&&node.channels!=2)||node.channels>spec.maxChannels)invalid("NAM LSTM requires one or two channels within process capacity");
    ModuleDescriptor descriptor;
    descriptor.inputs={{"in",node.channels,PortKind::audio}};descriptor.outputs={{"out",node.channels,PortKind::audio}};
    descriptor.warmupFrames=static_cast<std::uint32_t>(model.sampleRate)/2;
    return {std::move(descriptor),std::make_unique<NamProcessor>(node.channels,spec,model)};
}
} // namespace bessel
