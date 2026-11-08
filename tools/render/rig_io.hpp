#pragma once
#include "bessel/domain/rig_document.hpp"
#include <filesystem>
namespace offline {
struct Rig {
    bessel::RigDocument document;
    bessel::DeviceProfile profile;
};
Rig readRig(const std::filesystem::path &);
} // namespace offline
