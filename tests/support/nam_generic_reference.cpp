// Independent executable: only pristine upstream NAM and shared WAV I/O tools.
#include "get_dsp.h"
#include "wav.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

int main(int argc, char **argv) {
    try {
        if (argc != 5) throw std::runtime_error("usage: nam_generic_reference model input output block");
        const auto block = std::stoul(argv[4]);
        if (!block || block > 128) throw std::runtime_error("reference block must be 1..128");
        const auto audio = offline::readWav(argv[2]);
        if (audio.channels != 1 && audio.channels != 2) throw std::runtime_error("mono/stereo only");
        auto result = audio;
        std::vector<std::unique_ptr<nam::DSP>> models;
        for (unsigned c = 0; c < audio.channels; ++c) {
            auto model = nam::get_dsp(std::filesystem::path(argv[1]));
            if (model->GetExpectedSampleRate() != audio.sampleRate || model->NumInputChannels() != 1 || model->NumOutputChannels() != 1)
                throw std::runtime_error("reference model/audio format mismatch");
            model->Reset(audio.sampleRate, static_cast<int>(block));
            model->prewarm(); // second pass uses the pristine upstream prepared cache
            models.push_back(std::move(model));
        }
        std::vector<float> input(block), output(block);
        float *ip = input.data(), *op = output.data();
        for (std::size_t at = 0; at < audio.frames(); at += block) {
            const auto n = std::min<std::size_t>(block, audio.frames() - at);
            for (unsigned c = 0; c < audio.channels; ++c) {
                for (unsigned f = 0; f < n; ++f) input[f] = audio.samples[(at + f) * audio.channels + c];
                models[c]->process(&ip, &op, static_cast<int>(n));
                for (unsigned f = 0; f < n; ++f) result.samples[(at + f) * audio.channels + c] = output[f];
            }
        }
        offline::writeWav(argv[3], result);
        return 0;
    } catch (const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
