#pragma once

#include <cstdint>

namespace blind::effect {

// Temporary flee after a dazzle: switch a regular enemy's BrainNPC to the game's "Civilian Combat" behavior for a
// short time, then restore its original behavior slots. All game names are resolved through BlindGame (no fixed
// offsets); a missing binding or behavior definition disables only this feature.
bool RetreatAfterDazzle(void* serverHuman, uint32_t id, bool newExposure, int stunMs, int now);
void RetreatFrame();
void RetreatForget(uint32_t id);
void RetreatMissionStart();

} // namespace blind::effect
