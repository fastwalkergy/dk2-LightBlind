// Panic fire: a newly dazzled enemy with a ready firearm fires one wild shot before the normal stun.
// All game internals are resolved by PDB name (Firearm::Fire, sFirearmShoot fields, eEquipmentState values);
// there are no hardcoded offsets or equipment state enum values. If a name is missing, CanPanicFire() goes false
// and this feature is skipped while the rest of the mod keeps working.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>

#include "BlindModules.h"
#include "gameplay/blind/adapter/BlindGame.h"
#include "Lasers.h"
#include "game/Game.h"

namespace blind::effect {

using blind::adapter::BlindGame;

constexpr float kPi = 3.14159265f;

namespace {

constexpr float kPointTargetRadiusM = 0.4f; // gameplay tuning value passed to Firearm::Fire
constexpr std::size_t kShootStorageSize = 128;

bool HasGun(void* enemy)
{
    void* item = game::Human_Client_m_pEquippedItem(enemy);
    return item && game::Equipment_Template_type(item) == static_cast<int>(game::EQUIPMENT_FIREARM.Get());
}

} // namespace

// Fires the enemy's gun once toward a random point with Firearm::Fire (the call AI::Human_TryShootingFirearm makes
// to loose one round): the shot does the damage, the muzzle flash and the loud gunshot AI event. Returns false when
// the gun isn't ready to shoot (holstered, reloading, firing, empty...) or when the PDB names are incomplete.
bool PanicFire(void* enemy, void* serverHuman, const game::Vector3& origin, const game::Vector3& eye,
               uint32_t id)
{
    if (!serverHuman || !enemy || !HasGun(enemy) || !BlindGame::CanPanicFire()) {
        return false;
    }
    // Arrest targets (HVT) surrender on dazzle; don't let them fire a panic shot first.
    if (BlindGame::Human_Template_isVIP.Resolved()) {
        void* tmpl = game::Entity_Common_m_pTemplate(enemy);
        if (tmpl && BlindGame::Human_Template_isVIP(tmpl)) {
            return false;
        }
    }
    void* item = BlindGame::Human_m_pEquippedItem(serverHuman);
    void* tmpl = item ? BlindGame::Equipment_m_pTemplate(item) : nullptr;
    const int state = item ? BlindGame::Equipment_m_state(item) : -1;
    const uint16_t rounds = item ? BlindGame::Equipment_m_quantity(item) : 0;
    const int type = tmpl ? game::Equipment_Template_type(tmpl) : -1;
    const int guarded = static_cast<int>(BlindGame::EquipmentState_Guarded.Get());
    const int readied = static_cast<int>(BlindGame::EquipmentState_Readied.Get());
    if (!item || type != static_cast<int>(game::EQUIPMENT_FIREARM.Get()) || (state != guarded && state != readied) ||
        rounds == 0) {
        return false;
    }

    const uint32_t shootSize = BlindGame::FirearmShootSize.Get();
    if (shootSize == 0 || shootSize > kShootStorageSize) {
        game::api->Log("blind: enemy %u panic fire skipped: sFirearmShoot size %u unexpected", id, shootSize);
        return false;
    }
    alignas(16) unsigned char shoot[kShootStorageSize] = {};

    std::uniform_real_distribution<float> angle(0.0f, 2.0f * kPi);
    const float panicMinM = std::min(g_settings.blindPanicMinM, g_settings.blindPanicMaxM);
    const float panicMaxM = std::max(g_settings.blindPanicMinM, g_settings.blindPanicMaxM);
    std::uniform_real_distribution<float> distance(panicMinM, panicMaxM);
    std::uniform_real_distribution<float> height(0.3f, 1.5f);
    const float a = angle(Rng());
    const float d = distance(Rng());
    game::Vector3 point{origin.x + std::cos(a) * d, origin.y + height(Rng()), origin.z + std::sin(a) * d};

    game::Vector3 to{point.x - eye.x, point.y - eye.y, point.z - eye.z};
    const float targetDist = std::sqrt(to.x * to.x + to.z * to.z); // the game passes the 2D distance
    const float length = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
    if (length < 1e-3f) {
        return false;
    }
    to.x /= length;
    to.y /= length;
    to.z /= length;

    BlindGame::FirearmShoot_targetDist(shoot) = targetDist;
    BlindGame::FirearmShoot_targetRadius(shoot) = kPointTargetRadiusM;
    BlindGame::FirearmShoot_critChanceMul(shoot) = 1.0f;
    BlindGame::FirearmShoot_suppressionScale(shoot) = 1.0f;
    if (!BlindGame::FirearmFire(item, eye, to, targetDist, kPointTargetRadiusM, shoot)) {
        DebugLog("blind: enemy %u panic fire refused by the game (state %d rounds %u)", id, state, rounds);
        return false;
    }
    return true;
}

} // namespace blind::effect
