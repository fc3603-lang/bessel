#pragma once
#include "bessel/engine/engine.hpp"
#include <stdexcept>
namespace offline {
class Square final : public bessel::Processor {
  public:
    void reset() noexcept override {}
    void process(std::span<const bessel::ConstAudioPort> in, std::span<const bessel::AudioPort> out,
                 std::uint32_t frames) noexcept override {
        for (std::size_t c = 0; c < out[0].channels.size(); ++c)
            for (std::uint32_t f = 0; f < frames; ++f) {
                auto x = in[0].channels[c][f];
                out[0].channels[c][f] = x * x;
            }
    }
};
inline void addTestModules(bessel::ModuleRegistry &registry) {
    registry.add("test.square", [](const bessel::NodeSpec &n, const bessel::ProcessSpec &) {
        if (n.channels < 1 || n.channels > 8)
            throw std::invalid_argument("square channels");
        return bessel::ModuleDefinition{{{{"in", n.channels, bessel::PortKind::audio}},
                                         {{"out", n.channels, bessel::PortKind::audio}},
                                         0,
                                         0,
                                         0,
                                         false,
                                         false,
                                         1,
                                         1,
                                         {}},
                                        std::make_unique<Square>()};
    });
}
} // namespace offline
