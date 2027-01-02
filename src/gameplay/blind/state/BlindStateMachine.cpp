#include "BlindStateMachine.h"

#include <algorithm>
#include <cmath>

#include "gameplay/blind/rule/BlindRules.h"

namespace blind::state {

namespace {
constexpr float kPi = 3.14159265f;
constexpr float kEyeConeScale = 0.6f;
constexpr float kCrossfireSpreadStart = 0.05f;
constexpr float kCrossfireSpreadRange = 0.35f;
constexpr float kCrossfireBonus = 0.25f;
constexpr float kRealisticDayIndoorMul = 0.6f;
constexpr float kAfterimageRangeM = 2.0f;
constexpr int kAfterimageMs = 250;
constexpr int kStrobeContinuityGapMs = 500;
constexpr int kNoTime = -1000000;
} // namespace

bool BlindStateMachine::PrepareTime(model::BlindTargetState& state, const model::BlindParams& params, int now,
                                    bool& timeRewind, bool& newExposure)
{
    timeRewind = rule::IsTimeRewind(state, now);
    newExposure = rule::IsNewExposure(state, params, now);
    if (timeRewind) {
        state.strobe.continuousSinceMs = now;
        state.strobe.lastStrobeMs = kNoTime;
        state.timers.lastStunEndMs = kNoTime;
        state.strobe.adaptUntilMs = kNoTime;
        util::ClearLightHits(state.lights);
        state.capture.debugLoggedRefresh = false;
        state.phase = model::BlindPhase::Idle;
    }
    return newExposure;
}

model::BlindDecision BlindStateMachine::Evaluate(model::BlindTargetState& state, const model::TargetObservation& obs,
                                                 const model::BlindLightSource* lights,
                                                 const model::BlindParams& params, int now, int glanceUsed, int frame)
{
    bool timeRewind = false;
    bool newExposure = false;
    PrepareTime(state, params, now, timeRewind, newExposure);
    return Evaluate(state, obs, lights, params, now, glanceUsed, frame, timeRewind, newExposure);
}

model::BlindDecision BlindStateMachine::Evaluate(model::BlindTargetState& state, const model::TargetObservation& obs,
                                                 const model::BlindLightSource* lights,
                                                 const model::BlindParams& params, int now, int glanceUsed, int frame,
                                                 bool timeRewind, bool newExposure)
{
    model::BlindDecision decision{};
    decision.id = obs.id;
    decision.isEnemy = obs.isEnemy;
    decision.isFriend = obs.isFriend;
    decision.isVip = obs.isVip;
    decision.timeRewind = timeRewind;
    decision.newExposure = newExposure;

    if (obs.hitCount <= 0) {
        decision.outcome = model::BlindOutcome::Skip;
        decision.skipReason = model::BlindSkipReason::NoRawHits;
        return decision;
    }

    if (params.realisticDay && obs.roofFresh) {
        state.roof.x = obs.eye.x;
        state.roof.z = obs.eye.z;
        state.roof.underRoof = obs.underRoof;
        state.roof.known = true;
    }
    const bool underRoof = params.realisticDay && obs.underRoof;
    decision.roofState = obs.roofState;

    const float darkMul = rule::DarkAdaptMul(params, newExposure, !params.realisticDay || underRoof, timeRewind, now,
                                             state.timers.lastLitMs);
    const float outdoorDayFactor =
        params.realisticDay && !underRoof
            ? rule::OutdoorDayFactor(obs.hits, obs.hitCount, lights, params.faceCos, params.eyeRadiusM, obs.isVip)
            : 0.0f;

    model::TargetHit hits[model::kMaxBlindLights];
    int hitCount = 0;
    for (int i = 0; i < obs.hitCount; ++i) {
        model::TargetHit hit = obs.hits[i];
        const model::BlindLightSource& light = lights[hit.lightIndex];
        if (params.realisticDay && !underRoof && hit.glance && !obs.isVip) {
            continue;
        }
        const float baseMs = (hit.glance ? params.glanceMs : params.stunMs) *
                             rule::DistanceFalloff(params, hit.distance, light.rangeM);
        int appliedMs = 0;
        if (params.realisticEnabled) {
            float mult = 0.0f;
            if (params.realisticDay) {
                if (underRoof) {
                    mult = kRealisticDayIndoorMul * light.colorFactor * rule::GazeFactor(hit.faceCosine, params.faceCos) *
                           darkMul;
                } else {
                    mult = outdoorDayFactor;
                }
            } else {
                mult = light.colorFactor * rule::GazeFactor(hit.faceCosine, params.faceCos) * darkMul;
            }
            appliedMs = static_cast<int>(baseMs * mult);
            const int minMs = obs.isVip ? model::kHvtMinStunMs : model::kMinStunMs;
            if (appliedMs <= minMs) {
                continue;
            }
            if (newExposure && !hit.glance && hit.distance <= kAfterimageRangeM) {
                appliedMs += kAfterimageMs;
            }
        } else {
            appliedMs = static_cast<int>(baseMs);
            if (appliedMs <= model::kMinStunMs) {
                appliedMs = model::kMinStunMs + 1;
            }
        }
        if (obs.isFriend && params.blindGoggles) {
            if (hit.glance) {
                continue;
            }
            appliedMs = std::max(appliedMs / 2, model::kMinStunMs + 1);
        }
        hit.appliedMs = appliedMs;
        hits[hitCount++] = hit;
    }
    if (hitCount == 0) {
        decision.outcome = model::BlindOutcome::Skip;
        decision.skipReason = model::BlindSkipReason::NoValidHits;
        return decision;
    }

    bool anyDirect = false;
    bool anyStrobe = false;
    for (int i = 0; i < hitCount; ++i) {
        if (!hits[i].glance) {
            anyDirect = true;
        }
        if (lights[hits[i].lightIndex].strobing) {
            anyStrobe = true;
        }
    }
    const bool glance = !anyDirect;
    if (glance && !obs.isVip && params.glanceMax > 0 && glanceUsed >= params.glanceMax) {
        decision.outcome = model::BlindOutcome::Skip;
        decision.skipReason = model::BlindSkipReason::GlanceBudget;
        return decision;
    }

    int best = 0;
    for (int i = 1; i < hitCount; ++i) {
        const bool betterType = !hits[i].glance && hits[best].glance;
        if (betterType || (hits[i].glance == hits[best].glance && hits[i].appliedMs > hits[best].appliedMs)) {
            best = i;
        }
    }

    float crossfireMul = 1.0f;
    if (params.stackPct > 0.0f && hitCount >= 2) {
        float sumX = 0.0f;
        float sumZ = 0.0f;
        int directions = 0;
        for (int i = 0; i < hitCount; ++i) {
            const model::BlindLightSource& light = lights[hits[i].lightIndex];
            const float dx = light.from.x - obs.eye.x;
            const float dz = light.from.z - obs.eye.z;
            const float length = std::sqrt(dx * dx + dz * dz);
            if (length < 1e-3f) {
                continue;
            }
            sumX += dx / length;
            sumZ += dz / length;
            ++directions;
        }
        if (directions >= 2) {
            const float spread =
                1.0f - std::min(1.0f, std::sqrt(sumX * sumX + sumZ * sumZ) / static_cast<float>(directions));
            const float t = std::clamp((spread - kCrossfireSpreadStart) / kCrossfireSpreadRange, 0.0f, 1.0f);
            crossfireMul = 1.0f + kCrossfireBonus * t;
        }
    }

    int activeLights = 0;
    for (int i = 0; i < hitCount; ++i) {
        activeLights =
            util::RecordLightHit(state.lights, util::kLightHitSlots, lights[hits[i].lightIndex].trooperId, frame);
    }
    const float stackMul = util::LightStackMultiplier(activeLights, params.stackPct, crossfireMul,
                                                      params.realisticDay && !underRoof);
    const int boostedMs = static_cast<int>(hits[best].appliedMs * stackMul);
    const int appliedRefreshMs = std::max(boostedMs / 2, params.minIntervalMs);
    const bool inRefresh =
        anyStrobe && now >= state.timers.lastStunMs && now - state.timers.lastStunMs < appliedRefreshMs;
    const bool adapted = !anyStrobe && !newExposure;

    if (anyStrobe) {
        if (timeRewind || state.strobe.continuousSinceMs < 0 || state.strobe.lastStrobeMs < 0 ||
            now < state.strobe.lastStrobeMs || now - state.strobe.lastStrobeMs > kStrobeContinuityGapMs) {
            state.strobe.continuousSinceMs = now;
        }
        state.strobe.lastStrobeMs = now;
    } else if (newExposure || state.strobe.continuousSinceMs < 0) {
        state.strobe.continuousSinceMs = now;
    }
    if (!params.adaptEnabled && state.strobe.adaptUntilMs != kNoTime) {
        state.strobe.adaptUntilMs = kNoTime;
    }
    if (params.adaptEnabled && state.strobe.adaptUntilMs != kNoTime) {
        if (now < state.strobe.adaptUntilMs) {
            state.timers.lastLitMs = now;
            state.phase = model::BlindPhase::Adapting;
            decision.outcome = model::BlindOutcome::Adapting;
            return decision;
        }
        state.strobe.adaptUntilMs = kNoTime;
        state.strobe.continuousSinceMs = now;
        state.phase = model::BlindPhase::Recovering;
    }
    if (inRefresh || adapted) {
        state.timers.lastLitMs = now;
        state.phase = anyStrobe ? model::BlindPhase::Strobing : model::BlindPhase::Exposed;
        decision.outcome = model::BlindOutcome::RefreshOnly;
        decision.anyStrobe = anyStrobe;
        decision.glance = glance;
        decision.boostedMs = boostedMs;
        decision.activeLights = activeLights;
        decision.stackMul = stackMul;
        decision.appliedRefreshMs = appliedRefreshMs;
        decision.bestDistance = hits[best].distance;
        decision.bestLateral2 = hits[best].lateral2;
        decision.bestTrooperId = lights[hits[best].lightIndex].trooperId;
        decision.logRefresh = !state.capture.debugLoggedRefresh;
        state.capture.debugLoggedRefresh = true;
        return decision;
    }
    if (params.adaptEnabled && anyStrobe && state.strobe.continuousSinceMs >= 0 && now >= state.strobe.continuousSinceMs &&
        now - state.strobe.continuousSinceMs >= params.adaptAfterMs) {
        const int continuousMs = now - state.strobe.continuousSinceMs;
        state.strobe.adaptUntilMs = std::max(now, state.timers.lastStunEndMs) + params.adaptWindowMs;
        state.strobe.continuousSinceMs = now;
        state.timers.lastLitMs = now;
        state.phase = model::BlindPhase::Adapting;
        decision.outcome = model::BlindOutcome::TriggerAdaptation;
        decision.continuousMs = continuousMs;
        decision.adaptWindowMs = params.adaptWindowMs;
        decision.adaptUntilMs = state.strobe.adaptUntilMs;
        return decision;
    }

    state.timers.lastLitMs = now;
    state.phase = anyStrobe ? model::BlindPhase::Strobing : model::BlindPhase::Exposed;
    decision.outcome = model::BlindOutcome::ApplyDazzle;
    decision.anyStrobe = anyStrobe;
    decision.glance = glance;
    decision.boostedMs = boostedMs;
    decision.activeLights = activeLights;
    decision.stackMul = stackMul;
    decision.appliedRefreshMs = appliedRefreshMs;
    decision.bestDistance = hits[best].distance;
    decision.bestLateral2 = hits[best].lateral2;
    decision.bestTrooperId = lights[hits[best].lightIndex].trooperId;
    decision.bestStrobing = lights[hits[best].lightIndex].strobing;
    decision.pinThisExposure = state.capture.pinThisExposure;
    decision.candidateCount = hitCount;
    for (int i = 0; i < hitCount; ++i) {
        decision.candidates[i] = {lights[hits[i].lightIndex].trooperId, hits[i].distance};
    }
    decision.logStack = activeLights > 1 &&
                        (now < state.capture.lastStackLogMs || now - state.capture.lastStackLogMs > params.exposureGapMs);
    return decision;
}

void BlindStateMachine::CommitEffect(model::BlindTargetState& state, const model::BlindDecision& decision,
                                     const model::BlindEffectResult& result, int now)
{
    if (decision.outcome != model::BlindOutcome::ApplyDazzle || !result.hasServerHuman) {
        return;
    }
    state.capture.debugLoggedRefresh = false;
    state.capture.pinThisExposure = result.pinThisExposure;
    state.timers.lastStunEndMs = now + decision.boostedMs;
    state.timers.lastStunMs = now;
    if (result.loggedStack) {
        state.capture.lastStackLogMs = now;
    }
}

} // namespace blind::state
