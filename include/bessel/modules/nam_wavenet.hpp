#pragma once
#include "bessel/engine/engine.hpp"
#include <string>
#include <string_view>
namespace bessel {
struct NamWaveNetModel { std::string json; double sampleRate{}; };
[[nodiscard]] NamWaveNetModel decodeNamWaveNet(std::string_view);
[[nodiscard]] ModuleDefinition makeNamWaveNetModule(const NodeSpec&,const ProcessSpec&,const NamWaveNetModel&);
}
