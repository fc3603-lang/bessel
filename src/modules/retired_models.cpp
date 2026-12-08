#include "bessel/modules/retired_models.hpp"

namespace bessel {

std::string_view retiredModelReplacement(std::string_view typeId) {
    if (typeId.find(".m") == std::string_view::npos) return {};
    for (const auto set : {retiredHeadModels(), retiredDriveModels(), retiredEffectModels()})
        for (const auto &m : set)
            if (m.typeId == typeId) return m.replacement;
    return {};
}

} // namespace bessel
