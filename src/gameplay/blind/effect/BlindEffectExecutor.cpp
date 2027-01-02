#include "BlindEffectExecutor.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "BlindModules.h"
#include "gameplay/blind/adapter/BlindGame.h"
#include "Lasers.h"
#include "game/Game.h"

namespace blind::effect {

using blind::adapter::BlindGame;

namespace {
constexpr float kDirectPinPct = 50.0f;
std::mt19937 g_rng{std::random_device{}()};
} // namespace

std::mt19937& Rng()
{
    return g_rng;
}

bool RollChance(float percent)
{
    if (percent <= 0.0f) {
        return false;
    }
    if (percent >= 100.0f) {
        return true;
    }
    return static_cast<float>(Rng()() % 10000) / 10000.0f < percent * 0.01f;
}

bool InCooldown(int now, int lastMs, int cooldownMs)
{
    return now >= lastMs && now - lastMs < cooldownMs;
}

void BlindEffectExecutor::ProcessBackAlerts(void* server, const model::TargetObservation& obs,
                                            model::BlindTargetState& state, int now)
{
    for (int i = 0; i < obs.backAlertCount; ++i) {
        AlertBack(server, obs.backAlerts[i], now, state.lastBackMs, state.voice.lastVoiceMs);
    }
}

model::BlindEffectResult BlindEffectExecutor::ApplyDazzle(void* server, const model::TargetObservation& obs,
                                                          const model::BlindDecision& decision,
                                                          model::BlindTargetState& state, int now)
{
    model::BlindEffectResult result{};
    void* serverHuman = BlindGame::GetEntityHuman(server, decision.id);
    if (!serverHuman) {
        DebugLog("blind: target %u has no server human; dazzle skipped (now=%d)", decision.id, now);
        return result;
    }
    result.hasServerHuman = true;
    result.applied = true;

    bool dropWeapon = false;
    bool shouted = false;
    if (decision.newExposure) {
        const bool alreadyStunned = now < state.timers.lastStunEndMs;
        if (decision.isEnemy && !alreadyStunned && g_settings.blindDropWeapon) {
            bool tried[model::kMaxBlindLights] = {};
            for (;;) {
                int candidate = -1;
                for (int i = 0; i < decision.candidateCount; ++i) {
                    if (!tried[i] &&
                        (candidate < 0 || decision.candidates[i].distance < decision.candidates[candidate].distance)) {
                        candidate = i;
                    }
                }
                if (candidate < 0) {
                    break;
                }
                tried[candidate] = true;
                const model::DecisionCandidate& hit = decision.candidates[candidate];
                if (DropWeaponCommand(state.voice.lastVoiceMs, hit.trooperId, hit.distance, now)) {
                    dropWeapon = true;
                    break;
                }
            }
        }
        if (!dropWeapon) {
            shouted = RollChance(g_settings.blindShout) &&
                      PlayVoice(BlindVoicePool::Cries, state.voice.lastVoiceMs, now, decision.id);
        }
    }

    bool pin = decision.pinThisExposure;
    if (decision.newExposure) {
        pin = !decision.isEnemy || (!decision.glance && RollChance(kDirectPinPct));
    }

    BlindGame::CmdStun(serverHuman, decision.boostedMs);
    bool retreating = false;
    if (decision.isEnemy) {
        SurrenderAfterDazzle(obs.enemy, serverHuman, decision.id, decision.newExposure, dropWeapon);
        retreating = RetreatAfterDazzle(serverHuman, decision.id, decision.newExposure, decision.boostedMs, now);
    }
    if (BlindGame::CmdPinned && pin && !retreating) {
        BlindGame::CmdPinned(serverHuman);
    }

    if (decision.newExposure) {
        const char* cover =
            decision.roofState == 1 ? ", day indoor" : decision.roofState == 0 ? ", day outdoor" : "";
        const char* voice = dropWeapon ? ", drop weapon" : shouted ? ", shouted" : "";
        DebugLog("blind: trooper %u stunned %s %u for %.2f s (%.1f m, %s; eye offset %.2f m, %s%s%s%s; %d lights "
                 "x%.2f; retreat=%d, now=%d)",
                 decision.bestTrooperId, decision.isEnemy ? "enemy" : "teammate", decision.id,
                 decision.boostedMs / 1000.0f, decision.bestDistance, decision.bestStrobing ? "strobe" : "steady",
                 std::sqrt(std::max(decision.bestLateral2, 0.0f)), decision.glance ? "glance" : "eye", voice,
                 BlindGame::CmdPinned && pin ? ", pinned" : "", cover, decision.activeLights, decision.stackMul,
                 retreating ? 1 : 0, now);
    }

    result.pinThisExposure = pin;
    result.retreating = retreating;
    result.dropWeapon = dropWeapon;
    result.shouted = shouted;
    result.loggedStack = decision.logStack;
    return result;
}

void BlindEffectExecutor::TriggerAdaptation(void* server, const model::BlindDecision& decision,
                                            const model::BlindTargetState& state, int now)
{
    void* serverHuman = BlindGame::GetEntityHuman(server, decision.id);
    if (decision.isEnemy && serverHuman) {
        const int remainingStunMs = std::max(state.timers.lastStunEndMs - now, 0);
        RetreatAfterDazzle(serverHuman, decision.id, true, remainingStunMs, now);
    }
    DebugLog("blind: %u adapted after %.2f s continuous strobe; recovery %.2f s", decision.id,
             decision.continuousMs / 1000.0f,
             (decision.adaptUntilMs - std::max(now, state.timers.lastStunEndMs)) / 1000.0f);
}

} // namespace blind::effect
