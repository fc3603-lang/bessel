// Separate executable linked only to pristine NAM (not bessel_core or its patch).
// Engineering differential reference; this tool does not establish capture rights.
#include "lstm.h"
#include "wav.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

int main(int argc,char**argv) {
    try {
        if(argc!=5)throw std::invalid_argument("usage: nam_reference model.nam input.wav output.wav maxBlockFrames");
        const auto block=std::stoul(argv[4]);
        if(block==0||block>1048576)throw std::invalid_argument("invalid block size");
        std::ifstream stream(argv[1]);nlohmann::json data;stream>>data;
        if(data.at("architecture")!="LSTM")throw std::invalid_argument("reference supports LSTM only");
        const auto&cfg=data.at("config");
        const auto rate=data.at("sample_rate").get<double>();
        auto audio=offline::readWav(argv[2]);
        if(rate!=audio.sampleRate||audio.channels<1||audio.channels>2||!std::isfinite(rate)||rate<1||rate>768000||std::floor(rate)!=rate)
            throw std::invalid_argument("reference WAV/model spec mismatch");
        std::vector<float> weights=data.at("weights").get<std::vector<float>>();
        std::vector<std::unique_ptr<nam::lstm::LSTM>> models;
        std::vector<float> zero(block),scratch(block);
        float*zeroPointer=zero.data();float*scratchPointer=scratch.data();
        nam::ScopedPrewarmOnResetDefault noPrewarm(false);
        for(unsigned c=0;c<audio.channels;++c) {
            models.push_back(std::make_unique<nam::lstm::LSTM>(1,1,cfg.at("num_layers").get<int>(),cfg.at("input_size").get<int>(),cfg.at("hidden_size").get<int>(),weights,rate));
            models.back()->Reset(rate,static_cast<int>(block));
            auto remain=static_cast<unsigned>(rate)/2;
            while(remain){const auto n=std::min<unsigned>(remain,block);models.back()->process(&zeroPointer,&scratchPointer,n);remain-=n;}
        }
        auto result=audio;
        std::vector<float> input(block),output(block);
        float*ip=input.data();float*op=output.data();
        for(std::size_t at=0;at<audio.frames();at+=block) {
            const auto n=std::min<std::size_t>(block,audio.frames()-at);
            for(unsigned c=0;c<audio.channels;++c) {
                for(unsigned f=0;f<n;++f)input[f]=audio.samples[(at+f)*audio.channels+c];
                models[c]->process(&ip,&op,static_cast<int>(n));
                for(unsigned f=0;f<n;++f)result.samples[(at+f)*audio.channels+c]=output[f];
            }
        }
        offline::writeWav(argv[3],result);
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
