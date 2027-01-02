#include "BlindObservation.h"

#include <cmath>

#include "gameplay/blind/adapter/BlindGame.h"
#include "Lasers.h"
#include "game/Game.h"

namespace blind::runtime {

using blind::adapter::BlindGame;

namespace {
constexpr float kRoofCacheMoveM = 0.35f;
} // namespace

void BlindLightRegistry::BeginFrame()
{
    int nowMs = -1;
    if (game::g_pGameClient && *game::g_pGameClient) {
        nowMs = game::GameCommon_m_gameTime(*game::g_pGameClient);
    }
    constexpr int kStrobeOffLogMs = 400;
    for (int i = 0; i < loggedCount_; ++i) {
        LoggedLight& logged = logged_[i];
        if (!logged.active) {
            continue;
        }
        if (logged.lastFrame == frame_) {
            logged.lastSeenMs = nowMs;
            continue;
        }
        if (logged.strobing && nowMs >= 0 && logged.lastSeenMs >= 0 && nowMs >= logged.lastSeenMs &&
            nowMs - logged.lastSeenMs <= kStrobeOffLogMs) {
            continue;
        }
        logged.active = false;
        DebugLog("blind: light trooper %u off (strobe=%d)", logged.trooperId, logged.strobing ? 1 : 0);
    }
    ++frame_;
    count_ = 0;
}

void BlindLightRegistry::AddOrUpdate(const model::BlindLightSource& light)
{
    bool found = false;
    for (int i = 0; i < count_; ++i) {
        if (lights_[i].trooperId == light.trooperId) {
            lights_[i] = light;
            found = true;
            break;
        }
    }
    if (!found) {
        if (count_ < model::kMaxBlindLights) {
            lights_[count_++] = light;
        } else {
            DebugLog("blind: light trooper %u ignored (limit %d)", light.trooperId, model::kMaxBlindLights);
            return;
        }
    }

    LoggedLight* logged = nullptr;
    for (int i = 0; i < loggedCount_; ++i) {
        if (logged_[i].trooperId == light.trooperId) {
            logged = &logged_[i];
            break;
        }
    }
    if (!logged) {
        if (loggedCount_ >= model::kMaxBlindLights) {
            return;
        }
        logged = &logged_[loggedCount_++];
        *logged = {};
        logged->trooperId = light.trooperId;
    }
    const bool changed =
        !logged->active || logged->strobing != light.strobing || logged->focused != light.focused ||
        std::fabs(logged->rangeM - light.rangeM) > 1e-3f ||
        std::fabs(logged->halfWidthCos - light.halfWidthCos) > 1e-4f ||
        std::fabs(logged->eyeHalfWidthCos - light.eyeHalfWidthCos) > 1e-4f ||
        std::fabs(logged->colorFactor - light.colorFactor) > 1e-3f;
    logged->active = true;
    logged->lastFrame = frame_;
    if (changed) {
        logged->rangeM = light.rangeM;
        logged->halfWidthCos = light.halfWidthCos;
        logged->eyeHalfWidthCos = light.eyeHalfWidthCos;
        logged->colorFactor = light.colorFactor;
        logged->strobing = light.strobing;
        logged->focused = light.focused;
        DebugLog("blind: light trooper %u on strobe=%d focused=%d range=%.1f widthCos=%.3f color=%.2f",
                 light.trooperId, light.strobing ? 1 : 0, light.focused ? 1 : 0, light.rangeM, light.halfWidthCos,
                 light.colorFactor);
    }
}

BlindObservationCollector::TargetKind BlindObservationCollector::Classify(void* enemy) const
{
    void* tmpl = game::Entity_Common_m_pTemplate(enemy);
    if (!tmpl) {
        return TargetKind::None;
    }
    const int type = game::Human_Template_type(tmpl);
    if (type == game::HUMAN_BADGUY.Get()) {
        return TargetKind::Enemy;
    }
    if (type == game::HUMAN_GOODGUY.Get()) {
        return TargetKind::Friend;
    }
    return TargetKind::None;
}

float BlindObservationCollector::FaceCosine(void* enemy, float toLightX, float toLightZ)
{
    const game::Vector3& aim = game::Human_Client_m_aimDirection(enemy);
    float x = aim.x;
    float z = aim.z;
    if (x * x + z * z < 1e-6f) {
        const game::Vector3& forward = game::Entity_Common_m_forward(enemy);
        x = forward.x;
        z = forward.z;
    }
    const float faceLength = std::sqrt(x * x + z * z);
    const float toLength = std::sqrt(toLightX * toLightX + toLightZ * toLightZ);
    if (faceLength < 1e-4f || toLength < 1e-4f) {
        return -2.0f;
    }
    return (x * toLightX + z * toLightZ) / (faceLength * toLength);
}

void BlindObservationCollector::Collect(void* enemy, uint32_t id, bool isEnemy, bool isFriend,
                                        const model::BlindParams& params, const model::BlindLightSource* lights,
                                        int lightCount, model::TargetObservation& out) const
{
    out = {};
    out.id = id;
    out.enemy = enemy;
    out.isEnemy = isEnemy;
    out.isFriend = isFriend;

    const game::Vector3& rawOrigin = game::Entity_Common_m_origin(enemy);
    out.origin = {rawOrigin.x, rawOrigin.y, rawOrigin.z};
    bool mayBeHit = false;
    for (int i = 0; i < lightCount; ++i) {
        const model::BlindLightSource& light = lights[i];
        if (light.trooperId == id) {
            continue;
        }
        const float ox = out.origin.x - light.from.x;
        const float oy = out.origin.y - light.from.y;
        const float oz = out.origin.z - light.from.z;
        const float along = ox * light.direction.x + oy * light.direction.y + oz * light.direction.z;
        const float distSq = ox * ox + oy * oy + oz * oz;
        const float prefRange = light.rangeM + params.prefilterMarginM;
        if (along >= -params.prefilterMarginM && distSq <= prefRange * prefRange) {
            mayBeHit = true;
            break;
        }
    }
    if (!mayBeHit) {
        return;
    }
    out.mayBeHit = true;

    game::Vector3 eye{rawOrigin.x, rawOrigin.y + params.eyeHeightM, rawOrigin.z};
    game::Vector3 look{};
    if (BlindGame::GetEyePos) {
        BlindGame::GetEyePos(enemy, &eye, &look);
    }
    out.eye = {eye.x, eye.y, eye.z};

    for (int i = 0; i < lightCount; ++i) {
        const model::BlindLightSource& light = lights[i];
        if (light.trooperId == id) {
            continue;
        }
        const float ex = out.eye.x - light.from.x;
        const float ey = out.eye.y - light.from.y;
        const float ez = out.eye.z - light.from.z;
        const float along = ex * light.direction.x + ey * light.direction.y + ez * light.direction.z;
        const float distSq = ex * ex + ey * ey + ez * ez;
        if (along <= 0.0f) {
            continue;
        }
        const float distance = std::sqrt(distSq);
        if (distance > light.rangeM) {
            continue;
        }
        const float lateral2 = distSq - along * along;
        const bool eyeInCone = along / distance >= light.eyeHalfWidthCos;
        const bool eyeHit = eyeInCone || lateral2 <= params.eyeRadiusM * params.eyeRadiusM;
        const float faceCosine = FaceCosine(enemy, light.from.x - out.eye.x, light.from.z - out.eye.z);
        if (faceCosine < params.faceCos) {
            if (isEnemy && params.blindBackAlert && out.backAlertCount < model::kMaxBlindLights) {
                out.backAlerts[out.backAlertCount++] = {light.trooperId, enemy, light.from, light.direction,
                                                        light.halfWidthCos, light.rangeM, eyeHit};
            }
            continue;
        }
        bool glance = false;
        if (!eyeHit) {
            if (!light.strobing || params.glanceMs <= model::kMinStunMs) {
                continue;
            }
            const float cx = out.origin.x - light.from.x;
            const float cy = out.origin.y + params.bodyHeightM - light.from.y;
            const float cz = out.origin.z - light.from.z;
            const float chestLength = std::sqrt(cx * cx + cy * cy + cz * cz);
            if (chestLength < 1e-3f ||
                (cx * light.direction.x + cy * light.direction.y + cz * light.direction.z) / chestLength <
                    light.halfWidthCos) {
                continue;
            }
            glance = true;
        }
        if (out.hitCount < model::kMaxBlindLights) {
            out.hits[out.hitCount++] = {i, 0, distance, lateral2, faceCosine, glance};
        }
    }
}

void BlindObservationCollector::FilterLineOfSight(model::TargetObservation& obs,
                                                  const model::BlindLightSource* lights, void* enemy,
                                                  uint32_t visionBlock) const
{
    int kept = 0;
    for (int i = 0; i < obs.hitCount; ++i) {
        const model::TargetHit& hit = obs.hits[i];
        const model::BlindLightSource& light = lights[hit.lightIndex];
        const game::Vector3 from{light.from.x, light.from.y, light.from.z};
        const game::Vector3 toEyeDir{(obs.eye.x - light.from.x) / hit.distance,
                                     (obs.eye.y - light.from.y) / hit.distance,
                                     (obs.eye.z - light.from.z) / hit.distance};
        if (game::GameCommon_HasClearSight(&from, &toEyeDir, model::kLosFovDeg, enemy, visionBlock)) {
            obs.hits[kept++] = hit;
        }
    }
    obs.hitCount = kept;
}

void BlindObservationCollector::ResolveRoof(model::TargetObservation& obs, const model::BlindTargetState* state,
                                            const model::BlindParams& params) const
{
    if (!params.realisticDay) {
        return;
    }
    if (state && state->roof.known) {
        const float dx = obs.eye.x - state->roof.x;
        const float dz = obs.eye.z - state->roof.z;
        if (dx * dx + dz * dz <= kRoofCacheMoveM * kRoofCacheMoveM) {
            obs.roofState = state->roof.underRoof ? 1 : 0;
            obs.underRoof = state->roof.underRoof;
            return;
        }
    }
    const game::Vector3 eye{obs.eye.x, obs.eye.y, obs.eye.z};
    obs.roofState = BlindGame::Roof_IsPointUnderAnyRoof(&eye, true) ? 1 : 0;
    obs.underRoof = obs.roofState == 1;
    obs.roofFresh = true;
}

} // namespace blind::runtime
