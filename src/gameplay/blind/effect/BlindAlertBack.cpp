// Back alert: a light covering an enemy's turned back feeds the enemy the same event a loud gunshot gives
// (Normal Guy: becomeAlerted + investigate), aimed at the light, once per exposure.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "BlindModules.h"
#include "gameplay/blind/adapter/BlindGame.h"
#include "Lasers.h"
#include "game/Game.h"

namespace blind::effect {

using blind::adapter::BlindGame;

namespace {

// AI::sAwarenessEvent (PDB: 64 bytes) and the values of a loud gunshot's event in Human_Server/Firearm::Fire.
struct AwarenessEvent {
    int type;
    int subType;
    uint32_t emitterId;
    uint32_t reserved;
    void* emitter;
    void* item;
    game::Vector3 location;
    float radius;
    game::Vector3 v2;
    float tail;
};
static_assert(sizeof(AwarenessEvent) == 64);

constexpr int kEventHearCombat = 10; // AI::eEventType, the one a loud gunshot emits
constexpr int kEventEquip = 7;       // AI::eEventSubtype::ST_EQUIPMENT

} // namespace

void AlertBack(void* server, const model::BackAlertRequest& request, int now, int& lastBackMs, int& lastVoiceMs)
{
    const uint32_t trooperId = request.trooperId;
    void* enemy = request.enemy;
    const model::Vec3& from = request.from;
    const model::Vec3& direction = request.direction;
    const float halfWidthCos = request.halfWidthCos;
    const float range = request.rangeM;
    const bool eyeHit = request.eyeHit;
    if (!BlindGame::CanAlertBack()) {
        return;
    }
    const game::Vector3& origin = game::Entity_Common_m_origin(enemy);
    game::Vector3 toBody{origin.x - from.x, origin.y + std::clamp(g_settings.blindBodyHeightM, 0.0f, 5.0f) - from.y,
                         origin.z - from.z};
    float bodyLength = std::sqrt(toBody.x * toBody.x + toBody.y * toBody.y + toBody.z * toBody.z);
    if (bodyLength < 1e-3f ||
        (!eyeHit && (bodyLength > range ||
                     (toBody.x * direction.x + toBody.y * direction.y + toBody.z * direction.z) / bodyLength <
                         halfWidthCos))) {
        return; // the beam doesn't cover the body
    }
    const uint32_t id = game::Entity_Common_m_id(enemy);
    const int gapMs = static_cast<int>(std::clamp(g_settings.blindSteadyGapS, 0.0f, 10.0f) * 1000.0f);
    const bool newExposure = now < lastBackMs || now - lastBackMs > gapMs;
    if (!newExposure) {
        return;
    }
    game::Vector3 toBodyDir{toBody.x / bodyLength, toBody.y / bodyLength, toBody.z / bodyLength};
    uint32_t visionBlock = static_cast<uint32_t>(game::COL_VISION_BLOCK.Get());
    const game::Vector3 fromGame{from.x, from.y, from.z};
    if (!game::GameCommon_HasClearSight(&fromGame, &toBodyDir, blind::model::kLosFovDeg, enemy, visionBlock)) {
        return;
    }
    void* serverHuman = BlindGame::GetEntityHuman(server, id);
    void* brain = serverHuman ? BlindGame::Human_m_pBrain(serverHuman) : nullptr;
    if (!brain) {
        return;
    }
    AwarenessEvent event{};
    event.type = kEventHearCombat;
    event.subType = kEventEquip;
    event.emitterId = trooperId;
    event.emitter = BlindGame::GetEntityHuman(server, trooperId);
    event.location = fromGame;
    BlindGame::BrainAddEvent(brain, &event);
    // Only a delivered alert counts as exposure: a blocked attempt is retried next frame instead of hiding the enemy
    // from the alert for the whole steady gap.
    lastBackMs = now;
    const bool shouted = RollChance(g_settings.blindBackShout) &&
                         PlayVoice(BlindVoicePool::BackShouts, lastVoiceMs, now, id);
    DebugLog("blind: enemy %u alerted from behind by trooper %u%s", id, trooperId,
                   shouted ? ", shouted" : "");
}

} // namespace blind::effect
