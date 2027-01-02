#pragma once

#include <cstdint>
#include <random>

#include "dk2ml.h"
#include "gameplay/blind/model/BlindModels.h"
#include "game/Game.h"

namespace blind::effect {

enum class BlindVoicePool {
    Cries,
    BackShouts,
    DropWeapon,
};

std::mt19937& Rng();
bool RollChance(float percent);
bool InCooldown(int now, int lastMs, int cooldownMs);

bool PlayVoice(BlindVoicePool pool, int& lastVoiceMs, int now, uint32_t sourceId);
bool DropWeaponCommand(int& lastVoiceMs, uint32_t sourceId, float distanceM, int now);
void VoiceMissionStart();
void SoundTick();
void AudioReplayTick();
bool AddVoiceReplayData(const DK2ML_API* api);

bool SurrenderInit(const DK2ML_API* api);
void SurrenderAfterDazzle(void* enemy, void* serverHuman, uint32_t id, bool newExposure, bool dropWeapon);

bool RetreatAfterDazzle(void* serverHuman, uint32_t id, bool newExposure, int stunMs, int now);
void RetreatFrame();
void RetreatForget(uint32_t id);
void RetreatMissionStart();

void AlertBack(void* server, const model::BackAlertRequest& request, int now, int& lastBackMs, int& lastVoiceMs);

bool PanicFire(void* enemy, void* serverHuman, const game::Vector3& origin, const game::Vector3& eye, uint32_t id);

} // namespace blind::effect
