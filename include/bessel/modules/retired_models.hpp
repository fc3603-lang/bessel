#pragma once

#include <span>
#include <string_view>

namespace bessel {

// Catalogue models taken out of the catalogue (2026-12-01: the selection kept 208 of 761). Their
// type IDs are never reused. A saved preset or DAW state that names one opens with the kept model
// listed here, which takes the same parameters, so every stored value and binding carries over;
// the voicing is the kept model's. The replacement: same module and, for choruses and flangers
// (one structure), the same kind of voicing; the same group or style when one is kept, else any;
// nearest catalogue number. A chorus-catalogue flanger voicing with no kept counterpart opens as a
// kept flanger. controls: a kept model with the controls the dropped one had (choruses and
// flangers, whose controls follow the kind); empty where every model of the module has the
// module's one set.
struct RetiredModel {
    std::string_view typeId, replacement, controls;
};
[[nodiscard]] std::span<const RetiredModel> retiredHeadModels();
[[nodiscard]] std::span<const RetiredModel> retiredDriveModels();
[[nodiscard]] std::span<const RetiredModel> retiredEffectModels();
// The kept type a retired one opens as, or empty when typeId is not retired.
[[nodiscard]] std::string_view retiredModelReplacement(std::string_view typeId);

} // namespace bessel
