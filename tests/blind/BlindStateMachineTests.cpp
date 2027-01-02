#include <cassert>
#include <cstdio>

#include "gameplay/blind/state/BlindStateMachine.h"

using namespace blind;
using namespace blind::model;
using namespace blind::state;

namespace {

BlindParams MakeParams()
{
    BlindParams params{};
    params.stunMs = 1500;
    params.glanceMs = 750;
    params.glanceMax = 2;
    params.glanceWindowMs = 300;
    params.exposureGapMs = 500;
    params.minIntervalMs = 200;
    params.losRecheckMs = 150;
    params.adaptAfterMs = 4000;
    params.adaptWindowMs = 1000;
    params.adaptEnabled = true;
    params.stackPct = 50.0f;
    params.faceCos = 0.5f;
    params.eyeRadiusM = 0.3f;
    params.falloffNearM = 2.0f;
    params.falloffFar = 0.4f;
    return params;
}

TargetObservation MakeObservation(uint32_t id, bool strobing, int now)
{
    TargetObservation obs{};
    obs.id = id;
    obs.isEnemy = true;
    obs.hitCount = 1;
    obs.hits[0] = {0, 0, 2.0f, 0.0f, 1.0f, false};
    (void)now;
    (void)strobing;
    return obs;
}

BlindLightSource MakeLight(uint32_t trooperId, bool strobing)
{
    BlindLightSource light{};
    light.trooperId = trooperId;
    light.from = {0.0f, 0.0f, -2.0f};
    light.direction = {0.0f, 0.0f, 1.0f};
    light.rangeM = 10.0f;
    light.halfWidthCos = 0.5f;
    light.eyeHalfWidthCos = 0.8f;
    light.colorFactor = 1.0f;
    light.strobing = strobing;
    return light;
}

BlindEffectResult AppliedResult()
{
    BlindEffectResult result{};
    result.hasServerHuman = true;
    result.applied = true;
    result.pinThisExposure = true;
    return result;
}

} // namespace

int main()
{
    BlindStateMachine machine{};
    const BlindParams params = MakeParams();
    BlindTargetState state{};
    BlindLightSource light = MakeLight(1, false);
    TargetObservation obs = MakeObservation(2, false, 0);

    BlindDecision decision = machine.Evaluate(state, obs, &light, params, 0, 0, 0);
    assert(decision.outcome == BlindOutcome::ApplyDazzle);
    assert(decision.newExposure);
    assert(decision.boostedMs == 1500);
    assert(state.phase == BlindPhase::Exposed);
    assert(state.timers.lastLitMs == 0);

    machine.CommitEffect(state, decision, AppliedResult(), 0);
    assert(state.timers.lastStunMs == 0);
    assert(state.timers.lastStunEndMs == 1500);

    light.strobing = true;
    decision = machine.Evaluate(state, obs, &light, params, 100, 0, 100);
    assert(decision.outcome == BlindOutcome::RefreshOnly);
    assert(state.phase == BlindPhase::Strobing);
    assert(state.timers.lastLitMs == 100);

    decision = machine.Evaluate(state, obs, &light, params, 4000, 0, 4000);
    assert(decision.outcome == BlindOutcome::TriggerAdaptation);
    assert(state.phase == BlindPhase::Adapting);
    assert(state.strobe.adaptUntilMs == 5000);

    decision = machine.Evaluate(state, obs, &light, params, 4500, 0, 4500);
    assert(decision.outcome == BlindOutcome::Adapting);
    assert(state.timers.lastLitMs == 4500);

    decision = machine.Evaluate(state, obs, &light, params, 5000, 0, 5000);
    assert(decision.outcome == BlindOutcome::ApplyDazzle);

    BlindTargetState rewindState{};
    decision = machine.Evaluate(rewindState, obs, &light, params, 1000, 0, 1000);
    assert(decision.outcome == BlindOutcome::ApplyDazzle);
    machine.CommitEffect(rewindState, decision, AppliedResult(), 1000);
    assert(rewindState.lights[0].trooperId == 1);
    decision = machine.Evaluate(rewindState, obs, &light, params, 500, 0, 500);
    assert(decision.timeRewind);
    assert(decision.newExposure);
    assert(rewindState.lights[0].trooperId == 1);
    assert(rewindState.timers.lastLitMs == 500);

    BlindParams dayParams = MakeParams();
    dayParams.realisticEnabled = true;
    dayParams.realisticDay = true;
    BlindLightSource dayLight = MakeLight(1, false);
    TargetObservation glanceObs = MakeObservation(2, false, 0);
    glanceObs.hits[0].distance = 1.0f;
    glanceObs.hits[0].lateral2 = 0.1f;
    glanceObs.hits[0].glance = true;
    BlindTargetState normalGlanceState{};
    decision = machine.Evaluate(normalGlanceState, glanceObs, &dayLight, dayParams, 0, 0, 0);
    assert(decision.outcome == BlindOutcome::Skip);
    assert(decision.skipReason == BlindSkipReason::NoValidHits);
    glanceObs.isVip = true;
    BlindTargetState vipGlanceState{};
    decision = machine.Evaluate(vipGlanceState, glanceObs, &dayLight, dayParams, 0, 2, 0);
    assert(decision.outcome == BlindOutcome::ApplyDazzle);
    assert(decision.isVip);
    assert(decision.glance);
    assert(decision.boostedMs > 0);

    TargetObservation directObs = glanceObs;
    directObs.isVip = false;
    directObs.hits[0].distance = 3.0f;
    directObs.hits[0].lateral2 = 0.0f;
    directObs.hits[0].glance = false;
    BlindTargetState normalDirectState{};
    decision = machine.Evaluate(normalDirectState, directObs, &dayLight, dayParams, 0, 0, 0);
    assert(decision.outcome == BlindOutcome::Skip);
    directObs.isVip = true;
    BlindTargetState vipDirectState{};
    decision = machine.Evaluate(vipDirectState, directObs, &dayLight, dayParams, 0, 0, 0);
    assert(decision.outcome == BlindOutcome::ApplyDazzle);

    std::puts("blind state machine tests passed");
    return 0;
}
