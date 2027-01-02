#include "BlindController.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "gameplay/blind/adapter/BlindGame.h"
#include "gameplay/blind/effect/BlindModules.h"
#include "gameplay/blind/rule/BlindRules.h"
#include "game/Game.h"

namespace blind::runtime {

using blind::adapter::BlindGame;

namespace {
constexpr float kPi = 3.14159265f;
constexpr float kEyeConeScale = 0.6f;
constexpr int kDebugSkipLogGapMs = 1000;

const char* SkipReasonName(model::BlindSkipReason reason)
{
    switch (reason) {
    case model::BlindSkipReason::None:
        return "none";
    case model::BlindSkipReason::NoRawHits:
        return "no-raw-hits";
    case model::BlindSkipReason::NoValidHits:
        return "no-valid-hits";
    case model::BlindSkipReason::GlanceBudget:
        return "glance-budget";
    }
    return "?";
}

void LogHitDetails(uint32_t id, const model::TargetObservation& obs, const model::BlindLightSource* lights)
{
    for (int i = 0; i < obs.hitCount && i < model::kMaxBlindLights; ++i) {
        const model::TargetHit& hit = obs.hits[i];
        const model::BlindLightSource& light = lights[hit.lightIndex];
        DebugLog("blind: target %u hit[%d] trooper=%u dist=%.2f lat=%.2f face=%.2f glance=%d strobe=%d focused=%d",
                 id, i, light.trooperId, hit.distance, std::sqrt(std::max(hit.lateral2, 0.0f)), hit.faceCosine,
                 hit.glance ? 1 : 0, light.strobing ? 1 : 0, light.focused ? 1 : 0);
    }
}

bool IsVip(void* enemy)
{
    void* tmpl = game::Entity_Common_m_pTemplate(enemy);
    return tmpl && BlindGame::Human_Template_isVIP.Resolved() && BlindGame::Human_Template_isVIP(tmpl);
}

int TemplateType(void* enemy)
{
    void* tmpl = game::Entity_Common_m_pTemplate(enemy);
    return tmpl ? game::Human_Template_type(tmpl) : -1;
}
} // namespace

bool BlindController::NoteDebugState(uint32_t id, int reason, int now)
{
    for (int i = 0; i < debugStateCount_; ++i) {
        if (debugStates_[i].id != id) {
            continue;
        }
        if (reason == 0) {
            debugStates_[i].reason = 0;
            return false;
        }
        if (debugStates_[i].reason == reason) {
            return false;
        }
        if (now >= debugStates_[i].lastLogMs && now - debugStates_[i].lastLogMs < kDebugSkipLogGapMs) {
            return false;
        }
        debugStates_[i].reason = reason;
        debugStates_[i].lastLogMs = now;
        return true;
    }
    if (reason == 0 || debugStateCount_ >= static_cast<int>(std::size(debugStates_))) {
        return false;
    }
    debugStates_[debugStateCount_++] = {id, reason, now};
    return true;
}

void BlindEventBus::Publish(const model::BlindEvent& event)
{
    if (count_ < static_cast<int>(std::size(events_))) {
        events_[count_++] = event;
    }
}

void BlindController::AddLight(void* human, const game::Vector3& from, const game::Vector3& aim,
                               const LightStyle& style, bool strobing, bool focused)
{
    if (!human || game::Entity_Common_m_health(human) <= 0) {
        return;
    }
    const int stunMs = static_cast<int>(g_settings.blindS * 1000.0f);
    if (stunMs <= model::kMinStunMs || !BlindGame::CanStun()) {
        return;
    }
    const float aimLength = std::sqrt(aim.x * aim.x + aim.y * aim.y + aim.z * aim.z);
    if (aimLength < 1e-4f) {
        return;
    }

    model::BlindLightSource light{};
    light.trooperId = game::Entity_Common_m_id(human);
    light.from = {from.x, from.y, from.z};
    light.direction = {aim.x / aimLength, aim.y / aimLength, aim.z / aimLength};
    light.rangeM = style.rangeM;
    const float halfWidthDeg = std::clamp(style.widthDeg, 1.0f, 179.0f) * 0.5f;
    light.halfWidthCos = std::cos(halfWidthDeg * kPi / 180.0f);
    light.eyeHalfWidthCos = std::cos(halfWidthDeg * kEyeConeScale * kPi / 180.0f);
    int green = style.green;
    int blue = style.blue;
    if (style.color >= 0 && style.color < kCustomColor) {
        green = kColorPresets[style.color].green;
        blue = kColorPresets[style.color].blue;
    }
    light.colorFactor = rule::RealisticColorFactor(green, blue);
    light.strobing = strobing;
    light.focused = focused;
    lights_.AddOrUpdate(light);
}

model::BlindParams BlindController::BuildParams(int now) const
{
    (void)now;
    model::BlindParams params{};
    params.stunMs = static_cast<int>(g_settings.blindS * 1000.0f);
    const float glanceFactor = std::clamp(g_settings.blindGlancePct, 0.0f, 100.0f) / 100.0f;
    params.glanceMs = static_cast<int>(params.stunMs * glanceFactor);
    params.glanceMax = g_settings.blindGlanceMax;
    params.glanceWindowMs = static_cast<int>(std::clamp(g_settings.blindGlanceWindowS, 0.0f, 10.0f) * 1000.0f);
    params.exposureGapMs = static_cast<int>(std::clamp(g_settings.blindSteadyGapS, 0.0f, 10.0f) * 1000.0f);
    params.minIntervalMs = static_cast<int>(std::clamp(g_settings.blindMinIntervalS, 0.0f, 10.0f) * 1000.0f);
    params.losRecheckMs = std::clamp(params.exposureGapMs / 2, 20, 150);
    params.adaptAfterMs =
        static_cast<int>(std::clamp(g_settings.blindAdaptAfterS, kAdaptAfterRange.min, kAdaptAfterRange.max) * 1000.0f);
    params.adaptWindowMs =
        static_cast<int>(std::clamp(g_settings.blindAdaptWindowS, kAdaptWindowRange.min, kAdaptWindowRange.max) * 1000.0f);
    params.adaptEnabled = params.adaptAfterMs > 0 && params.adaptWindowMs > 0;
    params.stackPct = std::clamp(g_settings.blindStackPct, 0.0f, 100.0f);
    params.faceCos = std::cos(std::clamp(g_settings.blindFaceConeDeg, 1.0f, 180.0f) * kPi / 180.0f);
    params.eyeHeightM = std::clamp(g_settings.blindEyeHeightM, 0.0f, 5.0f);
    params.bodyHeightM = std::clamp(g_settings.blindBodyHeightM, 0.0f, 5.0f);
    params.eyeRadiusM = std::clamp(g_settings.blindEyeRadiusM, 0.0f, 5.0f);
    params.prefilterMarginM = 5.0f + params.eyeRadiusM;
    params.falloffNearM = g_settings.blindFalloffNearM;
    params.falloffFar = std::clamp(g_settings.blindFalloffFarPct, 0.0f, 100.0f) / 100.0f;
    const bool* night = game::NightFlag();
    params.realisticEnabled =
        g_settings.blindAlgorithm == kBlindRealistic && night && BlindGame::CanCheckRoof();
    params.realisticDay = params.realisticEnabled && !*night;
    params.blindTeammates = g_settings.blindTeammates;
    params.blindGoggles = g_settings.blindGoggles;
    params.blindBackAlert = g_settings.blindBackAlert;
    params.blindDropWeapon = g_settings.blindDropWeapon;
    params.blindShoutPct = g_settings.blindShout;
    params.blindBackShoutPct = g_settings.blindBackShout;
    params.surrenderPct = g_settings.blindAiSurrenderPct;
    params.retreatPct = g_settings.blindRetreatPct;
    params.retreatS = g_settings.blindRetreatS;
    return params;
}

void BlindController::FlushFrame()
{
    ++frame_;
    model::BlindLightSource lights[model::kMaxBlindLights];
    const int lightCount = std::min(lights_.Count(), model::kMaxBlindLights);
    for (int i = 0; i < lightCount; ++i) {
        lights[i] = lights_.Data()[i];
    }
    lights_.BeginFrame();
    if (lightCount == 0 || !game::MissionRunning()) {
        return;
    }
    const int stunMs = static_cast<int>(g_settings.blindS * 1000.0f);
    if (stunMs <= model::kMinStunMs || !BlindGame::CanStun()) {
        return;
    }
    void* server = *BlindGame::g_pGameServer;
    void* client = *game::g_pGameClient;
    if (!server || !client || game::Editing()) {
        return;
    }

    const int now = game::GameCommon_m_gameTime(client);
    const model::BlindParams params = BuildParams(now);
    if (now < glanceWindowMs_ || now - glanceWindowMs_ >= params.glanceWindowMs) {
        glanceWindowMs_ = now;
        glanceUsed_ = 0;
    }
    const uint32_t visionBlock = static_cast<uint32_t>(game::COL_VISION_BLOCK.Get());
    events_.Clear();

    game::EachHuman([&](void* enemy) {
        const uint32_t id = game::Entity_Common_m_id(enemy);
        const bool vip = IsVip(enemy);
        const BlindObservationCollector::TargetKind kind = collector_.Classify(enemy);
        const bool isEnemy = kind == BlindObservationCollector::TargetKind::Enemy;
        const bool isFriend = kind == BlindObservationCollector::TargetKind::Friend;
        if (!isEnemy && !isFriend) {
            if (NoteDebugState(id, 1, now)) {
                DebugLog("blind: target %u skipped: unhandled type=%d vip=%d health=%.0f", id, TemplateType(enemy),
                         vip ? 1 : 0, game::Entity_Common_m_health(enemy));
            }
            return true;
        }
        if (game::Entity_Common_m_health(enemy) <= 0) {
            states_.Erase(id);
            if (NoteDebugState(id, 2, now)) {
                DebugLog("blind: target %u skipped: dead (vip=%d)", id, vip ? 1 : 0);
            }
            return true;
        }
        if (game::Human_Client_m_isSurrendered(enemy)) {
            if (NoteDebugState(id, 3, now)) {
                DebugLog("blind: target %u skipped: already surrendered (vip=%d type=%d health=%.0f)", id, vip ? 1 : 0,
                         TemplateType(enemy), game::Entity_Common_m_health(enemy));
            }
            return true;
        }
        if (isFriend && !params.blindTeammates) {
            if (NoteDebugState(id, 4, now)) {
                DebugLog("blind: target %u skipped: teammate (teammates off)", id);
            }
            return true;
        }

        model::TargetObservation obs;
        collector_.Collect(enemy, id, isEnemy, isFriend, params, lights, lightCount, obs);
        obs.isVip = vip;

        if (obs.backAlertCount > 0 && BlindGame::CanAlertBack()) {
            model::BlindTargetState& alertState = states_.GetOrCreate(id);
            executor_.ProcessBackAlerts(server, obs, alertState, now);
            events_.Publish({model::BlindEventType::BackAlert, id, obs.backAlerts[0].trooperId, now});
        }
        if (obs.hitCount == 0) {
            if (vip) {
                const int reason = obs.mayBeHit ? 5 : 6;
                if (NoteDebugState(id, reason, now)) {
                    DebugLog("blind: VIP target %u no hit (mayBeHit=%d backAlerts=%d type=%d health=%.0f)", id,
                             obs.mayBeHit ? 1 : 0, obs.backAlertCount, TemplateType(enemy),
                             game::Entity_Common_m_health(enemy));
                }
            }
            return true;
        }
        NoteDebugState(id, 0, now);

        model::BlindTargetState& state = states_.GetOrCreate(id);
        bool timeRewind = false;
        bool newExposure = false;
        const int oldLastLitMs = state.timers.lastLitMs;
        machine_.PrepareTime(state, params, now, timeRewind, newExposure);
        if (timeRewind) {
            DebugLog("blind: target %u time rewind (now=%d lastLit=%d): state reset", id, now, oldLastLitMs);
        }

        const bool useCachedLos = !newExposure && now >= state.timers.lastLosCheckMs &&
                                  now - state.timers.lastLosCheckMs < params.losRecheckMs;
        if (!useCachedLos) {
            const int rawHitCount = obs.hitCount;
            collector_.FilterLineOfSight(obs, lights, enemy, visionBlock);
            if (obs.hitCount == 0) {
                if (vip && NoteDebugState(id, 7, now)) {
                    DebugLog("blind: VIP target %u all hits blocked by LOS (rawHits=%d type=%d)", id, rawHitCount,
                             TemplateType(enemy));
                }
                return true;
            }
            state.timers.lastLosCheckMs = now;
        }
        collector_.ResolveRoof(obs, &state, params);
        const model::BlindDecision decision =
            machine_.Evaluate(state, obs, lights, params, now, glanceUsed_, frame_, timeRewind, newExposure);
        if (decision.outcome == model::BlindOutcome::ApplyDazzle && decision.newExposure && decision.isVip) {
            LogHitDetails(id, obs, lights);
        }
        if (decision.outcome == model::BlindOutcome::Skip) {
            const int lastSkipLog = state.capture.debugLastSkipLogMs;
            if (now < lastSkipLog || now - lastSkipLog >= kDebugSkipLogGapMs) {
                state.capture.debugLastSkipLogMs = now;
                DebugLog("blind: target %u skipped reason=%s rawHits=%d newExposure=%d timeRewind=%d realistic=%d "
                         "realisticDay=%d underRoof=%d glanceUsed=%d now=%d",
                         id, SkipReasonName(decision.skipReason), obs.hitCount, decision.newExposure ? 1 : 0,
                         decision.timeRewind ? 1 : 0, params.realisticEnabled ? 1 : 0, params.realisticDay ? 1 : 0,
                         obs.underRoof ? 1 : 0, glanceUsed_, now);
                LogHitDetails(id, obs, lights);
            }
        }
        switch (decision.outcome) {
        case model::BlindOutcome::Skip:
        case model::BlindOutcome::RefreshOnly:
        case model::BlindOutcome::Adapting:
            break;
        case model::BlindOutcome::TriggerAdaptation:
            executor_.TriggerAdaptation(server, decision, state, now);
            events_.Publish({model::BlindEventType::AdaptationTriggered, id, decision.bestTrooperId, now});
            break;
        case model::BlindOutcome::ApplyDazzle: {
            const model::BlindEffectResult result = executor_.ApplyDazzle(server, obs, decision, state, now);
            machine_.CommitEffect(state, decision, result, now);
            if (result.hasServerHuman && decision.glance && !decision.isVip) {
                ++glanceUsed_;
            }
            events_.Publish({model::BlindEventType::Dazzled, id, decision.bestTrooperId, now});
            break;
        }
        }
        return true;
    });
}

void BlindController::Forget(void* human)
{
    if (human) {
        const uint32_t id = game::Entity_Common_m_id(human);
        states_.Erase(id);
        effect::RetreatForget(id);
    }
}

void BlindController::MissionStart()
{
    states_.Clear();
    lights_.BeginFrame();
    glanceWindowMs_ = 0;
    glanceUsed_ = 0;
    frame_ = 0;
    debugStateCount_ = 0;
    effect::RetreatMissionStart();
    effect::VoiceMissionStart();
    DebugLog("blind: mission start (blind state cleared)");
}

void BlindController::LogStatus()
{
    if (!BlindGame::CanStun()) {
        game::api->Log("blind: off (server names missing: see the missing names above)");
        return;
    }
    const float stackPct = std::clamp(g_settings.blindStackPct, 0.0f, 100.0f);
    const char* realistic = "off";
    if (g_settings.blindAlgorithm == kBlindRealistic) {
        realistic = BlindGame::CanCheckRoof() ? "on (day/night + roof)"
                                              : "on (roof lookup missing: standard fallback)";
    }
    const float glancePct = std::clamp(g_settings.blindGlancePct, 0.0f, 100.0f);
    DebugLog("blind: ready (Light blinds %.2f s; eye hit full, strobe light in view %.0f%% as a glance; steady light "
             "dazzles once per exposure, strobe keeps re-dazzling%s; back alert %s; teammates %s%s; extra light "
             "+%.0f%%; realistic %s)",
             g_settings.blindS, glancePct, BlindGame::GetEyePos ? "" : ", no GetEyePos: eye height estimated",
             BlindGame::CanAlertBack() ? "ready" : "unavailable", g_settings.blindTeammates ? "blinded" : "not blinded",
             g_settings.blindTeammates && g_settings.blindGoggles ? " (wear goggles)" : "", stackPct, realistic);
    DebugLog("blind: settings stun=%.2f s glance=%.0f%% (max=%d window=%.2f s) gap=%.2f s minInterval=%.2f s "
             "falloff=%.1f m/%.0f%% faceCone=%.0f deg eyeH=%.2f bodyH=%.2f radius=%.2f adaptAfter=%.2f s "
             "adaptWindow=%.2f s stack=%.0f%% dropWeapon=%d shout=%.0f%% backShout=%.0f%% surrender=%.0f%% "
             "retreat=%.0f%%/%.1f s backAlert=%d algorithm=%d",
             g_settings.blindS, g_settings.blindGlancePct, g_settings.blindGlanceMax, g_settings.blindGlanceWindowS,
             g_settings.blindSteadyGapS, g_settings.blindMinIntervalS, g_settings.blindFalloffNearM,
             g_settings.blindFalloffFarPct, g_settings.blindFaceConeDeg, g_settings.blindEyeHeightM,
             g_settings.blindBodyHeightM, g_settings.blindEyeRadiusM, g_settings.blindAdaptAfterS,
             g_settings.blindAdaptWindowS, stackPct, g_settings.blindDropWeapon ? 1 : 0, g_settings.blindShout,
             g_settings.blindBackShout, g_settings.blindAiSurrenderPct, g_settings.blindRetreatPct,
             g_settings.blindRetreatS, g_settings.blindBackAlert ? 1 : 0, g_settings.blindAlgorithm);
}

} // namespace blind::runtime
