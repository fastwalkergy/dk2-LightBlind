#include <cassert>
#include <cmath>
#include <cstdio>

#include "gameplay/blind/rule/BlindRules.h"

using namespace blind::model;
using namespace blind::rule;

namespace {

bool Near(float a, float b)
{
    return std::fabs(a - b) < 1e-4f;
}

} // namespace

int main()
{
    BlindParams params{};
    params.stunMs = 1500;
    params.glanceMs = 750;
    params.falloffNearM = 2.0f;
    params.falloffFar = 0.4f;
    params.faceCos = 0.5f;

    assert(Near(DistanceFalloff(params, 1.0f, 10.0f), 1.0f));
    assert(Near(DistanceFalloff(params, 2.0f, 10.0f), 1.0f));
    assert(Near(DistanceFalloff(params, 6.0f, 10.0f), 0.7f));
    assert(Near(DistanceFalloff(params, 10.0f, 10.0f), 0.4f));
    assert(Near(DistanceFalloff(params, 20.0f, 10.0f), 0.4f));

    assert(Near(GazeFactor(0.5f, 0.5f), 0.9f));
    assert(Near(GazeFactor(1.0f, 0.5f), 1.05f));
    assert(Near(RealisticColorFactor(255, 255), 1.0f));
    assert(RealisticColorFactor(0, 0) < RealisticColorFactor(255, 255));

    params.realisticEnabled = true;
    assert(Near(DarkAdaptMul(params, true, true, false, 5000, 1000), 1.15f));
    assert(Near(DarkAdaptMul(params, true, true, false, 4999, 1000), 1.0f));
    assert(Near(DarkAdaptMul(params, false, true, false, 5000, 1000), 1.0f));
    assert(Near(DarkAdaptMul(params, true, false, false, 5000, 1000), 1.0f));

    assert(Near(SurrenderChance(4.0f, false), 4.0f));
    assert(Near(SurrenderChance(4.0f, true), 8.0f));
    assert(Near(SurrenderChance(80.0f, true), 100.0f));
    assert(Near(SurrenderChance(-5.0f, false), 0.0f));

    BlindTargetState state{};
    state.timers.lastLitMs = 1000;
    assert(IsTimeRewind(state, 999));
    assert(!IsTimeRewind(state, 1000));
    assert(IsNewExposure(state, params, 1501));
    assert(!IsNewExposure(state, params, 1500));

    params.realisticDay = true;
    params.eyeRadiusM = 0.3f;
    TargetHit hit{};
    hit.lightIndex = 0;
    hit.distance = 2.0f;
    hit.faceCosine = 1.0f;
    BlindLightSource light{};
    light.colorFactor = 1.0f;
    const float factor = OutdoorDayFactor(&hit, 1, &light, 0.5f, 0.3f);
    assert(factor > 0.0f && factor < 0.5f);
    hit.glance = true;
    assert(Near(OutdoorDayFactor(&hit, 1, &light, 0.5f, 0.3f), 0.0f));
    assert(OutdoorDayFactor(&hit, 1, &light, 0.5f, 0.3f, true) > 0.0f);

    std::puts("blind rules tests passed");
    return 0;
}
