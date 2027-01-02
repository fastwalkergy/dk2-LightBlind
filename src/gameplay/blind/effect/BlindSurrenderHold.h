// Turns a blinded enemy into a passive, stationary arrest target by switching its AI to the game's own "Hostage"
// behavior (IDLE_HOSTAGE: hands up, no movement, no combat reactions). A surrender flag alone does not stop a regular
// enemy's combat activity (Activity_Engage even clears it), and repeatedly stunning the human freezes the wrong pose.
// All game names are resolved through BlindGame (no fixed offsets); the behavior definition table is searched by name.
#pragma once

#include <cstdint>

namespace blind::effect {

class SurrenderHold {
  public:
    // Switches the human's BrainNPC to the passive Hostage behavior. Returns false (and logs once) if a binding is
    // missing, so the caller can still set the surrender flag as a fallback.
    bool TakeOver(void* serverHuman, uint32_t id);
};

extern SurrenderHold g_surrenderHold;

// Looks up a behavior definition by name in AI::g_behaviors. Requires BlindGame::CanSwitchBehavior().
void* FindBehavior(const char* wanted);

} // namespace blind::effect
