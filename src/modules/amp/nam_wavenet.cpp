#include "bessel/modules/nam_wavenet.hpp"
#include "wavenet/model.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>
namespace bessel { namespace {
using J=nlohmann::json;
[[noreturn]] void fail() { throw std::invalid_argument("unsupported or invalid NAM WaveNet model"); }
const J& supported() { static const J j=J::parse(R"CONFIG({"layers":[{"input_size":1,"condition_size":1,"head":{"out_channels":1,"kernel_size":16,"bias":true},"channels":8,"kernel_sizes":[6,6,6,6,6,6,6,6,6,6,6,6,6,6,15,15,6,6,6,6,6,6,6],"dilations":[1,3,7,17,41,101,239,1,3,7,17,41,101,239,1,13,1,3,7,17,41,101,239],"activation":[{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01},{"type":"LeakyReLU","negative_slope":0.01}],"bottleneck":8,"head1x1":{"active":false,"out_channels":1,"groups":1},"layer1x1":{"active":true,"groups":1},"groups_input":1,"groups_input_mixin":1,"conv_pre_film":{"active":false,"shift":true,"groups":1},"conv_post_film":{"active":false,"shift":true,"groups":1},"input_mixin_pre_film":{"active":false,"shift":true,"groups":1},"input_mixin_post_film":{"active":false,"shift":true,"groups":1},"activation_pre_film":{"active":false,"shift":true,"groups":1},"activation_post_film":{"active":false,"shift":true,"groups":1},"layer1x1_post_film":{"active":false,"shift":true,"groups":1},"head1x1_post_film":{"active":false,"shift":true,"groups":1},"gating_mode":["none","none","none","none","none","none","none","none","none","none","none","none","none","none","none","none","none","none","none","none","none","none","none"],"secondary_activation":[null,null,null,null,null,null,null,null,null,null,null,null,null,null,null,null,null,null,null,null,null,null,null],"slimmable":null}],"head":null,"head_scale":0.01})CONFIG"); return j; }
bool version(const J& j) { if(!j.is_string())return false; auto s=j.get<std::string>(); if(s=="0.7.0")return true; if(s.size()<5||(s.substr(0,4)!="0.5."&&s.substr(0,4)!="0.6."))return false; auto t=s.substr(4);return !t.empty()&&(t.size()==1||t[0]!='0')&&std::all_of(t.begin(),t.end(),[](char c){return c>='0'&&c<='9';}); }
struct Parsed { J model; double rate; };
Parsed parse(std::string_view bytes) {
 if(bytes.empty()||bytes.size()>16*1024*1024)fail();
 try {
  auto root=J::parse(bytes.begin(),bytes.end());
  if(!version(root.at("version")))fail();
  if(!root.at("sample_rate").is_number())fail();
  auto rate=root.at("sample_rate").get<double>();
  if(!std::isfinite(rate)||rate<1||rate>768000||std::floor(rate)!=rate)fail();
  J m=root;
  if(root.at("architecture")=="SlimmableContainer") {
   auto& sub=root.at("config").at("submodels");
   if(!sub.is_array()||sub.empty()||sub.size()>8||sub.back().at("max_value")!=1.0)fail();
   double previous=0;
   for(const auto& entry:sub) {
    if(!entry.is_object()||!entry.at("max_value").is_number())fail();
    const auto threshold=entry.at("max_value").get<double>();
    if(!std::isfinite(threshold)||threshold<=previous)fail();
    previous=threshold;
   }
   m=sub.back().at("model");
  }
  if(m.at("architecture")!="WaveNet"||!version(m.at("version"))||!m.at("sample_rate").is_number()||m.at("sample_rate").get<double>()!=rate)fail();
  // The validated network shape is fixed. The head_scale field differs per
  // capture and is descriptive only (the network takes its output level from
  // the last weight), so any sane finite value is accepted.
  { J shape=m.at("config"); if(!shape.is_object()||!shape.contains("head_scale")||!shape["head_scale"].is_number())fail();
    const auto scale=shape["head_scale"].get<double>(); if(!std::isfinite(scale)||scale<=0||scale>100)fail();
    shape["head_scale"]=supported().at("head_scale"); if(shape!=supported())fail(); }
  auto& w=m.at("weights"); if(!w.is_array()||w.size()!=12146)fail();
  for(auto& x:w) { if(!x.is_number())fail();double v=x.get<double>();if(!std::isfinite(v)||std::abs(v)>std::numeric_limits<float>::max())fail(); }
  return {std::move(m),rate};
 } catch(const J::exception&) { fail(); }
}
class WaveProcessor final:public Processor {
 unsigned channels_; unsigned block_; std::vector<float> input_,output_; std::vector<std::unique_ptr<nam::DSP>> models_;
public:
 WaveProcessor(unsigned channels,const ProcessSpec& spec,const Parsed& p):channels_(channels),block_(std::min(spec.maxBlockFrames,128u)),input_(channels*block_),output_(channels*block_) {
  auto weights=p.model.at("weights").get<std::vector<float>>();
  for(unsigned c=0;c<channels;++c) { auto config=nam::wavenet::parse_config_json(p.model.at("config"),p.rate); auto m=config.create(weights,p.rate); m->SetPrewarmOnReset(true);m->Reset(spec.sampleRate,block_);m->prewarm();models_.push_back(std::move(m)); }
 }
 unsigned warmup() {return static_cast<unsigned>(models_[0]->GetPrewarmSamples());}
 void process(std::span<const ConstAudioPort> inputs,std::span<const AudioPort> outputs,std::uint32_t frames) noexcept override {
  if(outputs.empty())return;
  for(unsigned at=0;at<frames;) {unsigned n=std::min(block_,frames-at);
   for(unsigned c=0;c<channels_;++c) {auto dst=input_.data()+c*block_;auto src=inputs.empty()||c>=inputs[0].channels.size()?nullptr:inputs[0].channels[c];if(src)std::copy_n(src+at,n,dst);else std::fill_n(dst,n,0.f);}
   for(unsigned c=0;c<channels_;++c) {float* in=input_.data()+c*block_;float* out=output_.data()+c*block_;models_[c]->process(&in,&out,n);}
   for(unsigned c=0;c<channels_;++c)std::copy_n(output_.data()+c*block_,n,outputs[0].channels[c]+at);at+=n;
  }
 }
 void reset() noexcept override {for(auto& m:models_)m->prewarm();std::fill(input_.begin(),input_.end(),0.f);std::fill(output_.begin(),output_.end(),0.f);}
};
}
NamWaveNetModel decodeNamWaveNet(std::string_view bytes) {auto p=parse(bytes);return {std::string(bytes),p.rate};}
ModuleDefinition makeNamWaveNetModule(const NodeSpec& node,const ProcessSpec& spec,const NamWaveNetModel& model) {
 auto p=parse(model.json);if(model.sampleRate!=p.rate||spec.sampleRate!=p.rate||spec.maxBlockFrames==0||spec.maxBlockFrames>1048576||spec.maxChannels==0||spec.maxChannels>64||(node.channels!=1&&node.channels!=2)||node.channels>spec.maxChannels)fail();
 auto proc=std::make_unique<WaveProcessor>(node.channels,spec,p);ModuleDescriptor d;d.inputs={{"in",node.channels,PortKind::audio}};d.outputs={{"out",node.channels,PortKind::audio}};d.warmupFrames=proc->warmup();return {std::move(d),std::move(proc)};
}
}
