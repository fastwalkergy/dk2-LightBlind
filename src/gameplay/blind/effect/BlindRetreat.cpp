#include "BlindRetreat.h"

#include <algorithm>

#include "BlindModules.h"
#include "BlindSurrenderHold.h"
#include "gameplay/blind/adapter/BlindGame.h"
#include "Lasers.h"
#include "game/Game.h"

namespace blind::effect {

using blind::adapter::BlindGame;

namespace {

constexpr int kMaxRetreats = 32;

struct RetreatState {
    uint32_t id = 0;
    void* defaultBehavior = nullptr;
    void* combatBehavior = nullptr;
    void* currentBehavior = nullptr;
    int startedMs = 0;
    int untilMs = 0;
};

RetreatState g_retreats[kMaxRetreats];
int g_retreatCount = 0;
void* g_fleeBehavior = nullptr;
bool g_fleeLookupTried = false;
bool g_loggedBindings = false;
bool g_loggedBehaviorMissing = false;

bool CanRetreat()
{
    return BlindGame::CanSwitchBehavior() && BlindGame::Human_m_isSurrendered.Resolved() &&
           BlindGame::Human_m_isArrested.Resolved() && BlindGame::Human_Template_isVIP.Resolved();
}

void* FleeBehavior()
{
    if (g_fleeBehavior) {
        return g_fleeBehavior;
    }
    if (g_fleeLookupTried) {
        return nullptr;
    }
    g_fleeLookupTried = true;
    if (!CanRetreat()) {
        if (!g_loggedBindings) {
            g_loggedBindings = true;
            game::api->Log("blind: retreat disabled (behavior bindings missing)");
        }
        return nullptr;
    }
    g_fleeBehavior = FindBehavior("Civilian Combat");
    if (!g_fleeBehavior && !g_loggedBehaviorMissing) {
        g_loggedBehaviorMissing = true;
        game::api->Log("blind: Civilian Combat behavior not found; dazzle retreat disabled");
    }
    return g_fleeBehavior;
}

int FindState(uint32_t id)
{
    for (int i = 0; i < g_retreatCount; ++i) {
        if (g_retreats[i].id == id) {
            return i;
        }
    }
    return -1;
}

void RemoveAt(int index)
{
    g_retreats[index] = g_retreats[--g_retreatCount];
    g_retreats[g_retreatCount] = {};
}

} // namespace

bool RetreatAfterDazzle(void* serverHuman, uint32_t id, bool newExposure, int stunMs, int now)
{
    if (!serverHuman) {
        return false;
    }
    if (!CanRetreat()) {
        if (!g_loggedBindings) {
            g_loggedBindings = true;
            game::api->Log("blind: retreat disabled (behavior bindings missing)");
        }
        return false;
    }
    if (g_settings.blindRetreatPct <= 0.0f || g_settings.blindRetreatS <= 0.0f) {
        return false;
    }
    if (BlindGame::Human_m_isSurrendered(serverHuman) || BlindGame::Human_m_isArrested(serverHuman)) {
        return false;
    }
    void* tmpl = game::Entity_Common_m_pTemplate(serverHuman);
    if (!tmpl || BlindGame::Human_Template_isVIP(tmpl)) {
        return false;
    }
    void* flee = FleeBehavior();
    if (!flee) {
        return false;
    }

    const int retreatMs = std::max(1, static_cast<int>(g_settings.blindRetreatS * 1000.0f));
    const int untilMs = now + std::max(stunMs, 0) + retreatMs;
    int existing = FindState(id);
    if (existing >= 0) {
        void* brain = BlindGame::Human_m_pBrain(serverHuman);
        if (brain && BlindGame::Brain_m_currentBehavior(brain) == flee) {
            RetreatState& state = g_retreats[existing];
            if (now >= state.startedMs && untilMs > state.untilMs) {
                state.untilMs = untilMs;
            }
            return true;
        }
        RemoveAt(existing);
        return false;
    }
    if (!newExposure) {
        return false;
    }
    if (!RollChance(g_settings.blindRetreatPct)) {
        return false;
    }
    if (g_retreatCount >= kMaxRetreats) {
        DebugLog("blind: retreat list full; enemy %u keeps normal behavior", id);
        return false;
    }
    void* brain = BlindGame::Human_m_pBrain(serverHuman);
    if (!brain) {
        return false;
    }
    void* oldDefault = BlindGame::Brain_m_defaultBehavior(brain);
    void* oldCombat = BlindGame::Brain_m_combatBehavior(brain);
    void* oldCurrent = BlindGame::Brain_m_currentBehavior(brain);
    if (!oldDefault || !oldCombat) {
        return false;
    }

    BlindGame::BrainStopActiveActivity(brain, true);
    BlindGame::Brain_m_defaultBehavior(brain) = flee;
    BlindGame::Brain_m_combatBehavior(brain) = flee;
    BlindGame::Brain_m_currentBehavior(brain) = flee;
    g_retreats[g_retreatCount++] = {id, oldDefault, oldCombat, oldCurrent, now, untilMs};
    DebugLog("blind: enemy %u retreating for %.2f s", id, (untilMs - now) / 1000.0f);
    return true;
}

void RetreatFrame()
{
    if (g_retreatCount == 0) {
        return;
    }
    void* server = *BlindGame::g_pGameServer;
    void* client = *game::g_pGameClient;
    if (!server || !client || game::Editing() || !game::MissionRunning()) {
        return;
    }
    const int now = game::GameCommon_m_gameTime(client);
    for (int i = 0; i < g_retreatCount;) {
        RetreatState& state = g_retreats[i];
        if (now < state.startedMs) {
            RemoveAt(i);
            continue;
        }
        if (now < state.untilMs) {
            ++i;
            continue;
        }

        void* serverHuman = BlindGame::GetEntityHuman(server, state.id);
        void* brain = serverHuman ? BlindGame::Human_m_pBrain(serverHuman) : nullptr;
        if (brain && game::Entity_Common_m_health(serverHuman) > 0.0f && !BlindGame::Human_m_isSurrendered(serverHuman) &&
            !BlindGame::Human_m_isArrested(serverHuman) && BlindGame::Brain_m_currentBehavior(brain) == g_fleeBehavior) {
            BlindGame::BrainStopActiveActivity(brain, true);
            BlindGame::Brain_m_defaultBehavior(brain) = state.defaultBehavior;
            BlindGame::Brain_m_combatBehavior(brain) = state.combatBehavior;
            BlindGame::Brain_m_currentBehavior(brain) = state.currentBehavior;
            DebugLog("blind: enemy %u retreat ended", state.id);
        }
        RemoveAt(i);
    }
}

void RetreatForget(uint32_t id)
{
    int index = FindState(id);
    if (index >= 0) {
        RemoveAt(index);
    }
}

void RetreatMissionStart()
{
    g_retreatCount = 0;
    g_fleeBehavior = nullptr;
    g_fleeLookupTried = false;
}

} // namespace blind::effect
