// Per-trooper tactical-light switch-on delay: lower Assault Shooting means a slower light, higher skill and rank a
// faster one. The delay is resolved once per trooper and cached by entity id; later switches only check a cached
// integer/timer, never the ability again.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

#include "Lasers.h"
#include "game/Game.h"

namespace {

struct State {
    int delayMs = -1; // -1: not computed yet
    int activateAtMs = 0;
    int lastNowMs = 0;
    bool pending = false;
    bool ready = false;
    bool hasLastNow = false;
};

std::unordered_map<uint32_t, State> g_states;
bool g_loggedMissing = false;

// The server-side Human_Server carries the deployed innate ability list AND the rank completion ratio the game's own
// Human_ApplyInnateAbilities uses. The client Human_Client copy has only the innate list, so read the server entity by
// the same entity id. All bindings are optional: if anything is missing the feature fails open (delay 0).
dk2ml::Global<void*> g_pGameServer{"g_pGameServer", dk2ml::Optional};
dk2ml::Fn<void*(void*, uint32_t)> GameServer_GetEntityHuman{
    "??$GetEntity@VHuman_Server@@@GameServer@@QEAAPEAVHuman_Server@@I@Z", dk2ml::Optional};
dk2ml::Field<uint8_t> Human_Server_m_innateAbilities{"Human_Server", "m_innateAbilities", dk2ml::Optional};
dk2ml::Field<float> Human_Server_m_rankCompletionRatio{"Human_Server", "m_rankCompletionRatio", dk2ml::Optional};
// Address of Human_GetInnateAbilityBonus; its first string argument is the modifier TARGET (minAimTime/maxAimTime),
// not the ability name ("AssaultShooting").
dk2ml::Fn<float(const char*, const void*, float, float)> Human_GetInnateAbilityBonus{
    "?Human_GetInnateAbilityBonus@@YAMPEBDAEBV?$List@UsHumanInnateAbility@@@@MM@Z", dk2ml::Optional};

bool SkillBindingsReady()
{
    return Human_Server_m_innateAbilities.Resolved() && Human_Server_m_rankCompletionRatio.Resolved() &&
           g_pGameServer && GameServer_GetEntityHuman && Human_GetInnateAbilityBonus;
}

int ComputeDelayMs(void* human, uint32_t id)
{
    const int slowMs = static_cast<int>(
        std::lround(std::clamp(g_settings.lightDelaySlowS, kLightDelayRange.min, kLightDelayRange.max) * 1000.0f));
    const int fastMs = static_cast<int>(
        std::lround(std::clamp(g_settings.lightDelayFastS, kLightDelayRange.min, kLightDelayRange.max) * 1000.0f));

    if (!g_settings.lightDelayBySkill) {
        return 0;
    }
    if (!SkillBindingsReady()) {
        if (!g_loggedMissing) {
            g_loggedMissing = true;
            game::api->Log("light delay: InnateAbilities/Rank bindings missing; lights switch on immediately");
        }
        return 0; // optional feature fails open: never delay or block the base light
    }
    void* server = *g_pGameServer;
    void* serverHuman = server ? GameServer_GetEntityHuman(server, id) : nullptr;
    if (!serverHuman) {
        return 0; // server entity not ready: fail open
    }

    const void* abilities = &dk2ml::At<uint8_t>(serverHuman, Human_Server_m_innateAbilities.Offset());
    const float rankRatio = std::clamp(Human_Server_m_rankCompletionRatio(serverHuman), 0.0f, 1.0f);
    // Human_GetInnateAbilityBonus(name, abilities, rankCompletionRatio, fatigueModifier). The game passes rank as the
    // third argument; AssaultShooting defines minAimTime/maxAimTime with the same +15 (untrained) to -15 (trained)
    // range. Passing 0 for fatigue keeps the delay independent of fatigue.
    const float bonus = Human_GetInnateAbilityBonus("minAimTime", abilities, rankRatio, 0.0f);
    const float skill01 = std::clamp((15.0f - bonus) / 30.0f, 0.0f, 1.0f);
    const int delayMs = static_cast<int>(std::lround(slowMs + (fastMs - slowMs) * skill01));
    DebugLog("light delay: trooper %u rank %.2f AssaultShooting %.2f -> %d ms", id, rankRatio, bonus, delayMs);
    return delayMs;
}

} // namespace

// Returns whether the light is allowed to show after the per-trooper start-up delay. requested is the logical
// "light should be active" state, not the strobe phase; a strobe keeps one activation and is not delayed per flash.
bool LightDelay_Gate(void* human, bool requested, int nowMs)
{
    if (!human || !g_settings.lightDelayBySkill) {
        return human && requested;
    }
    const uint32_t id = game::Entity_Common_m_id(human);
    auto found = g_states.find(id);
    if (!requested) {
        if (found != g_states.end()) {
            found->second.pending = false;
            found->second.ready = false;
            found->second.hasLastNow = false;
        }
        return false;
    }

    State& state = found != g_states.end() ? found->second : g_states[id];
    if (state.delayMs < 0) {
        state.delayMs = ComputeDelayMs(human, id);
        // The mission's initial light state is already on; don't delay lights that start enabled.
        if (!state.hasLastNow && g_settings.lightAtStart) {
            state.ready = true;
        }
    }
    if (state.hasLastNow && nowMs < state.lastNowMs) {
        state.pending = false;
        state.ready = false;
    }
    state.lastNowMs = nowMs;
    state.hasLastNow = true;

    if (state.ready) {
        return true;
    }
    if (!state.pending) {
        state.pending = true;
        state.activateAtMs = nowMs + state.delayMs;
        if (state.delayMs <= 0) {
            state.pending = false;
            state.ready = true;
            return true;
        }
        return false;
    }
    if (nowMs >= state.activateAtMs) {
        state.pending = false;
        state.ready = true;
        return true;
    }
    return false;
}

void LightDelay_Forget(void* human)
{
    if (human) {
        g_states.erase(game::Entity_Common_m_id(human));
    }
}

void LightDelay_MissionStart()
{
    g_states.clear();
}
