#pragma once

#include "waves/sim/Waves.h"

#include "mealkit/core/Composition.h"

// The registered system (sim/WavesSystem.cpp, docs/index.md "Designer surface"): one for the match, its waves are the project's
// assets/waves/*.waves. Rules and view code read them with runner.fileData<waves::Book>("waves")
namespace waves {

inline const Waves* wavesOf(const mealkit::systems::ComponentStore& parts) { return parts.find<Waves>(mealkit::systems::kMatchKind, 0, "waves"); }

// For the game's code that makes the enemies (spawns, putBack, defeated)
inline Waves* editWaves(mealkit::systems::ComponentStore& parts) { return parts.edit<Waves>(mealkit::systems::kMatchKind, 0, "waves"); }

} // namespace waves
