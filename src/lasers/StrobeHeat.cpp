#include <algorithm>
#include <cstdint>

#include "Lasers.h"

namespace {

constexpr int kMaxHeatStates = 32;
constexpr float kResumeHeat = 0.35f;

struct HeatState {
    void* human = nullptr;
    float heat = 0.0f;
    bool strobingPrev = false;
    bool overheated = false;
    bool started = false;
    int lastMs = 0;
};

HeatState g_heat[kMaxHeatStates];
bool g_enabledPrev = false;
bool g_loggedFull = false;

HeatState* Find(void* human)
{
    for (HeatState& state : g_heat) {
        if (state.human == human) {
            return &state;
        }
    }
    return nullptr;
}

void ClearState(HeatState& state)
{
    state = HeatState{};
}

void ResetAll()
{
    for (HeatState& state : g_heat) {
        ClearState(state);
    }
    g_enabledPrev = false;
    g_loggedFull = false;
}

} // namespace

bool StrobeHeat_Update(void* human, bool wantStrobe, int nowMs, bool* overheated)
{
    if (overheated) {
        *overheated = false;
    }
    if (!g_settings.strobeHeatEnabled) {
        if (g_enabledPrev) {
            ResetAll();
        }
        return true;
    }
    g_enabledPrev = true;
    if (!human) {
        return true;
    }

    HeatState* state = Find(human);
    if (!state) {
        for (HeatState& candidate : g_heat) {
            if (!candidate.human) {
                candidate = HeatState{human, 0.0f, wantStrobe, false, true, nowMs};
                return true;
            }
        }
        if (!g_loggedFull) {
            g_loggedFull = true;
            DebugLog("strobe heat: list full; extra troopers keep unlimited strobing");
        }
        return true;
    }

    if (!state->started) {
        state->started = true;
        state->lastMs = nowMs;
        state->heat = 0.0f;
        state->overheated = false;
        state->strobingPrev = wantStrobe;
        return true;
    }
    if (nowMs < state->lastMs) {
        state->heat = 0.0f;
        state->overheated = false;
        state->lastMs = nowMs;
        state->strobingPrev = wantStrobe;
        return true;
    }

    const float dtS = std::clamp(static_cast<float>(nowMs - state->lastMs), 0.0f, 1000.0f) / 1000.0f;
    state->lastMs = nowMs;
    if (state->strobingPrev) {
        const float maxS = std::clamp(g_settings.strobeHeatMaxS, kStrobeHeatRange.min, kStrobeHeatRange.max);
        state->heat = std::min(1.0f, state->heat + dtS / maxS);
    } else {
        const float coolS = std::clamp(g_settings.strobeCoolS, kStrobeCoolRange.min, kStrobeCoolRange.max);
        state->heat = std::max(0.0f, state->heat - dtS / coolS);
    }

    if (state->overheated && state->heat <= kResumeHeat) {
        state->overheated = false;
    }
    if (state->heat >= 1.0f) {
        state->overheated = true;
    }

    const bool allowed = !state->overheated;
    state->strobingPrev = wantStrobe && allowed;
    if (overheated) {
        *overheated = state->overheated;
    }
    return allowed;
}

void StrobeHeat_Forget(void* human)
{
    if (!human) {
        return;
    }
    if (HeatState* state = Find(human)) {
        ClearState(*state);
    }
}

void StrobeHeat_MissionStart()
{
    ResetAll();
}
