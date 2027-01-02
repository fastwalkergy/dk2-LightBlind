#pragma once

#include "gameplay/blind/model/BlindModels.h"

namespace blind::rule {

float GlanceFactor(const model::BlindParams& params);
float DistanceFalloff(const model::BlindParams& params, float distance, float range);
float GazeFactor(float cosine, float faceCos);
float RealisticColorFactor(int green, int blue);
float DarkAdaptMul(const model::BlindParams& params, bool newExposure, bool inDark, bool timeRewind, int now,
                   int lastLitMs);
float OutdoorDayFactor(const model::TargetHit* hits, int hitCount, const model::BlindLightSource* lights,
                       float faceCos, float eyeRadiusM, bool includeGlance = false);
float SurrenderChance(float basePct, bool dropWeapon);

bool IsTimeRewind(const model::BlindTargetState& state, int now);
bool IsNewExposure(const model::BlindTargetState& state, const model::BlindParams& params, int now);
bool NeedsLosCheck(const model::BlindTargetState& state, const model::BlindParams& params, int now);

} // namespace blind::rule
