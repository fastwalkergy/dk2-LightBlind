#pragma once

#include "gameplay/blind/model/BlindModels.h"

namespace blind::runtime {

class BlindLightRegistry {
  public:
    void BeginFrame();
    void AddOrUpdate(const model::BlindLightSource& light);
    int Count() const { return count_; }
    const model::BlindLightSource* Data() const { return lights_; }

  private:
    struct LoggedLight {
        uint32_t trooperId = 0;
        float rangeM = 0.0f;
        float halfWidthCos = 0.0f;
        float eyeHalfWidthCos = 0.0f;
        float colorFactor = 0.0f;
        bool strobing = false;
        bool focused = false;
        bool active = false;
        int lastFrame = 0;
        int lastSeenMs = -1000000;
    };

    model::BlindLightSource lights_[model::kMaxBlindLights];
    LoggedLight logged_[model::kMaxBlindLights];
    int count_ = 0;
    int loggedCount_ = 0;
    int frame_ = 0;
};

class BlindObservationCollector {
  public:
    enum class TargetKind {
        None,
        Enemy,
        Friend,
    };

    TargetKind Classify(void* enemy) const;
    void Collect(void* enemy, uint32_t id, bool isEnemy, bool isFriend, const model::BlindParams& params,
                 const model::BlindLightSource* lights, int lightCount, model::TargetObservation& out) const;
    void FilterLineOfSight(model::TargetObservation& obs, const model::BlindLightSource* lights, void* enemy,
                           uint32_t visionBlock) const;
    void ResolveRoof(model::TargetObservation& obs, const model::BlindTargetState* state,
                     const model::BlindParams& params) const;

  private:
    static float FaceCosine(void* enemy, float toLightX, float toLightZ);
};

} // namespace blind::runtime
