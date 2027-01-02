#pragma once

#include <cstdint>

namespace blind::util {

struct LightHit {
    uint32_t trooperId = 0;
    int frame = 0;
};

constexpr int kLightHitSlots = 4;

inline void ClearLightHits(LightHit* lights, int count = kLightHitSlots)
{
    for (int i = 0; i < count; ++i) {
        lights[i] = {};
    }
}

// Active hits are tracked by frame number, not game time: sources recorded in
// the current or previous frame still count, independent of time speed, pause
// or lag. Callers pass a counter that increments once per frame.
inline int RecordLightHit(LightHit* lights, int count, uint32_t trooperId, int frame)
{
    int slot = -1;
    int oldest = 0;
    for (int i = 0; i < count; ++i) {
        LightHit& hit = lights[i];
        if (hit.trooperId == trooperId) {
            hit.frame = frame;
            slot = i;
        }
        if (hit.trooperId == 0 || frame < hit.frame || frame - hit.frame > 1) {
            if (slot < 0) {
                slot = i;
            }
        } else if (hit.frame < lights[oldest].frame) {
            oldest = i;
        }
    }
    if (slot < 0) {
        slot = oldest;
    }
    lights[slot] = {trooperId, frame};
    int active = 0;
    for (int i = 0; i < count; ++i) {
        const LightHit& hit = lights[i];
        if (hit.trooperId != 0 && frame >= hit.frame && frame - hit.frame <= 1) {
            ++active;
        }
    }
    return active;
}

inline float LightStackMultiplier(int activeLights, float stackPct, float crossfireMul, bool illuminanceOnly)
{
    float baseStack = 1.0f + static_cast<float>(activeLights - 1) * stackPct / 100.0f;
    if (baseStack < 1.0f) {
        baseStack = 1.0f;
    }
    if (baseStack > 3.0f) {
        baseStack = 3.0f;
    }
    if (illuminanceOnly) {
        return crossfireMul;
    }
    const float combined = baseStack * crossfireMul;
    return combined > 3.0f ? 3.0f : combined;
}

} // namespace blind::util
