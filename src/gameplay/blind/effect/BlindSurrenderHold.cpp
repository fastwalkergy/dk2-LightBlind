// See BlindSurrenderHold.h. Mirrors how Human_Server::ProcessCmdArrest switches an arrested human's BrainNPC to the
// "BeingControlled" behavior: stop the active activity, point the brain's behavior slots at the named behavior
// definition, then let BrainNPC::Think enter IDLE_HOSTAGE. Its Update returns false forever, so it holds the human in
// place without any per-frame mod work.
#include "BlindSurrenderHold.h"

#include <cstring>

#include "gameplay/blind/adapter/BlindGame.h"
#include "Lasers.h"
#include "game/Game.h"

namespace blind::effect {

using blind::adapter::BlindGame;

SurrenderHold g_surrenderHold;

namespace {

bool g_loggedMissing = false;

} // namespace

void* FindBehavior(const char* wanted)
{
    if (!BlindGame::CanSwitchBehavior()) {
        return nullptr;
    }
    uint8_t* base = BlindGame::g_behaviors.Address();
    const int count = *BlindGame::g_numBehaviors;
    const int stride = static_cast<int>(BlindGame::BehaviorDefinitionSize.Get());
    if (!base || count <= 0 || stride <= 0) {
        return nullptr;
    }
    for (int i = 0; i < count && i < 32; ++i) {
        uint8_t* definition = base + i * stride;
        const void* name = &BlindGame::BehaviorDefinition_name(definition);
        const char* text = game::HashedString_m_pString(name);
        if (text && std::strcmp(text, wanted) == 0) {
            return definition;
        }
    }
    return nullptr;
}

bool SurrenderHold::TakeOver(void* serverHuman, uint32_t id)
{
    if (!serverHuman) {
        return false;
    }
    void* brain = BlindGame::Human_m_pBrain(serverHuman);
    if (!brain) {
        return false;
    }
    if (!BlindGame::CanSwitchBehavior()) {
        if (!g_loggedMissing) {
            g_loggedMissing = true;
            game::api->Log("blind: hostage behavior bindings missing (see missing names above); surrender won't hold");
        }
        return false;
    }
    void* hostage = FindBehavior("Hostage");
    if (!hostage) {
        if (!g_loggedMissing) {
            g_loggedMissing = true;
            game::api->Log("blind: Hostage behavior not found; enemy %u stays on its combat behavior", id);
        }
        return false;
    }
    // Stop the current combat/FleeVIP activity first: its CleanUp may clear the surrender flag, and the caller sets
    // the flag again right after this returns.
    BlindGame::BrainStopActiveActivity(brain, true);
    BlindGame::Brain_m_defaultBehavior(brain) = hostage;
    BlindGame::Brain_m_combatBehavior(brain) = hostage;
    BlindGame::Brain_m_currentBehavior(brain) = hostage;
    return true;
}

} // namespace blind::effect
