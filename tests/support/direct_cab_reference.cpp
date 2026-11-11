// Independent direct convolution, no BESSEL core/convolver linkage.
#include "wav.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>
int main(int argc, char **argv) {
    try {
        if (argc != 4) throw std::runtime_error("usage: direct_cab_reference input.wav ir.wav output.wav");
        const auto input = offline::readWav(argv[1]), ir = offline::readWav(argv[2]);
        if (input.sampleRate != ir.sampleRate || (ir.channels != 1 && ir.channels != input.channels))
            throw std::runtime_error("reference channel/rate mismatch");
        auto output = input;
        for (unsigned c = 0; c < input.channels; ++c)
            for (std::size_t n = 0; n < input.frames(); ++n) {
                double value = 0;
                for (std::size_t k = 0; k < std::min(n + 1, static_cast<std::size_t>(ir.frames())); ++k)
                    value += double(input.samples[(n - k) * input.channels + c]) *
                             ir.samples[k * ir.channels + (ir.channels == 1 ? 0 : c)];
                output.samples[n * input.channels + c] = static_cast<float>(value);
            }
        offline::writeWav(argv[3], output);
        return 0;
    } catch (const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
