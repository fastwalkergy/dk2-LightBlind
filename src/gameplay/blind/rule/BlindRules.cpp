#include "BlindRules.h"

#include <algorithm>
#include <cmath>

namespace blind::rule {

namespace {
constexpr float kPi = 3.14159265f;
constexpr float kRealisticDayIndoorMul = 0.6f;
constexpr float kRealisticDayOutdoorMul = 0.5f;
constexpr float kRealisticDayOutdoorFullM = 1.8f;
constexpr float kRealisticHotspotMinM = 0.05f;
constexpr float kFocusCandelaMul = 1.4f;
constexpr int kDarkAdaptGapMs = 4000;
constexpr float kDarkAdaptBonusMul = 1.15f;
constexpr float kGazeEdgeMul = 0.9f;
constexpr float kGazeSwing = 0.15f;
} // namespace

float GlanceFactor(const model::BlindParams& params)
{
    return params.glanceMs / static_cast<float>(std::max(params.stunMs, 1));
}

float DistanceFalloff(const model::BlindParams& params, float distance, float range)
{
    if (distance <= params.falloffNearM || range <= params.falloffNearM) {
        return 1.0f;
    }
    const float t = std::min((distance - params.falloffNearM) / (range - params.falloffNearM), 1.0f);
    return 1.0f - t * (1.0f - params.falloffFar);
}

float GazeFactor(float cosine, float faceCos)
{
    const float span = std::max(1.0f - faceCos, 1e-4f);
    const float t = std::clamp((cosine - faceCos) / span, 0.0f, 1.0f);
    return kGazeEdgeMul + kGazeSwing * t;
}

float RealisticColorFactor(int green, int blue)
{
    const float gf = static_cast<float>(std::clamp(green, 0, 255)) / 255.0f;
    const float bf = static_cast<float>(std::clamp(blue, 0, 255)) / 255.0f;
    return (0.85f + 0.09f * gf + 0.14f * bf) / 1.08f;
}

float DarkAdaptMul(const model::BlindParams& params, bool newExposure, bool inDark, bool timeRewind, int now,
                   int lastLitMs)
{
    if (!params.realisticEnabled || !newExposure || !inDark) {
        return 1.0f;
    }
    return (timeRewind || now - lastLitMs >= kDarkAdaptGapMs) ? kDarkAdaptBonusMul : 1.0f;
}

float OutdoorDayFactor(const model::TargetHit* hits, int hitCount, const model::BlindLightSource* lights,
                       float faceCos, float eyeRadiusM, bool includeGlance)
{
    const float hotspot = std::max(eyeRadiusM, kRealisticHotspotMinM);
    const float hotspot2 = hotspot * hotspot;
    float sum = 0.0f;
    for (int i = 0; i < hitCount; ++i) {
        const model::TargetHit& hit = hits[i];
        if (hit.glance && !includeGlance) {
            continue;
        }
        const model::BlindLightSource& light = lights[hit.lightIndex];
        const float ratio = kRealisticDayOutdoorFullM / std::max(hit.distance, 0.01f);
        const float center = 1.0f / (1.0f + std::max(hit.lateral2, 0.0f) / hotspot2);
        float contribution = ratio * ratio * center * light.colorFactor * GazeFactor(hit.faceCosine, faceCos);
        if (light.focused) {
            contribution *= kFocusCandelaMul;
        }
        sum = std::min(1.0f, sum + contribution);
    }
    return kRealisticDayOutdoorMul * sum * sum;
}

float SurrenderChance(float basePct, bool dropWeapon)
{
    const float chance = basePct * (dropWeapon ? 2.0f : 1.0f);
    return std::clamp(chance, 0.0f, 100.0f);
}

bool IsTimeRewind(const model::BlindTargetState& state, int now)
{
    return now < state.timers.lastLitMs;
}

bool IsNewExposure(const model::BlindTargetState& state, const model::BlindParams& params, int now)
{
    return IsTimeRewind(state, now) || now - state.timers.lastLitMs > params.exposureGapMs;
}

bool NeedsLosCheck(const model::BlindTargetState& state, const model::BlindParams& params, int now)
{
    if (IsNewExposure(state, params, now)) {
        return true;
    }
    return !(now >= state.timers.lastLosCheckMs && now - state.timers.lastLosCheckMs < params.losRecheckMs);
}

} // namespace blind::rule
