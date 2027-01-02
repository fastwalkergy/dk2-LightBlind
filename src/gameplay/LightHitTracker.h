#pragma once

#include <cstdint>

struct LightHit {
    uint32_t trooperId = 0;
    int ms = -1000000;
};

constexpr int kLightHitSlots = 4;

inline void ClearLightHits(LightHit* lights, int count = kLightHitSlots)
{
    for (int i = 0; i < count; ++i) {
        lights[i] = {};
    }
}

inline int RecordLightHit(LightHit* lights, int count, uint32_t trooperId, int now)
{
    int slot = -1;
    int oldest = 0;
    for (int i = 0; i < count; ++i) {
        LightHit& hit = lights[i];
        if (hit.trooperId == trooperId) {
            hit.ms = now;
            slot = i;
        }
        if (hit.trooperId == 0 || now < hit.ms || now - hit.ms > 2) {
            if (slot < 0) {
                slot = i;
            }
        } else if (hit.ms < lights[oldest].ms) {
            oldest = i;
        }
    }
    if (slot < 0) {
        slot = oldest;
    }
    lights[slot] = {trooperId, now};
    int active = 0;
    for (int i = 0; i < count; ++i) {
        const LightHit& hit = lights[i];
        if (hit.trooperId != 0 && now >= hit.ms && now - hit.ms <= 2) {
            ++active;
        }
    }
    return active;
}

inline float LightStackMultiplier(int activeLights, float stackPct, float crossfireMul, bool illuminanceOnly)
{
    const float baseStack = [&]() {
        float value = 1.0f + static_cast<float>(activeLights - 1) * stackPct / 100.0f;
        return value < 1.0f ? 1.0f : value > 3.0f ? 3.0f : value;
    }();
    if (illuminanceOnly) {
        return crossfireMul;
    }
    const float combined = baseStack * crossfireMul;
    return combined > 3.0f ? 3.0f : combined;
}
