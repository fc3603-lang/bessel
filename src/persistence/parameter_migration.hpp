#pragma once
#include "bessel/domain/control_document.hpp"

namespace bessel {
// Convert a decoded preset or DAW state from an older currentPresetSchema so it sounds the same.
// Each returns whether anything was converted; schemas above current are left alone for the
// validator to reject.
bool migratePreset(RigPreset &);
bool migrateDawState(DawState &);
} // namespace bessel
