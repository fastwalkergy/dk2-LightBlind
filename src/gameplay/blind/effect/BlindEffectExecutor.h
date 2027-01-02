#pragma once

#include "gameplay/blind/model/BlindModels.h"

namespace blind::effect {

class BlindEffectExecutor {
  public:
    void ProcessBackAlerts(void* server, const model::TargetObservation& obs, model::BlindTargetState& state,
                           int now);
    model::BlindEffectResult ApplyDazzle(void* server, const model::TargetObservation& obs,
                                         const model::BlindDecision& decision, model::BlindTargetState& state,
                                         int now);
    void TriggerAdaptation(void* server, const model::BlindDecision& decision,
                           const model::BlindTargetState& state, int now);
};

} // namespace blind::effect
