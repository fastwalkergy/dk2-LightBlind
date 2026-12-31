#pragma once

#include <cstdint>

// Temporary flee after a dazzle: switch a regular enemy's BrainNPC to the game's "Civilian Combat" behavior for a
// short time, then restore its original behavior slots. All game names are resolved through BlindGame (no fixed
// offsets); a missing binding or behavior definition disables only this feature.
bool Blind_RetreatAfterDazzle(void* serverHuman, uint32_t id, bool newExposure, int stunMs, int now);
void Blind_RetreatFrame();
void Blind_RetreatForget(uint32_t id);
void Blind_RetreatMissionStart();
