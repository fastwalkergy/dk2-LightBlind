#pragma once

#include <cstdint>

#include "gameplay/blind/model/BlindModels.h"

namespace blind::state {

class BlindStateMachine {
  public:
    bool PrepareTime(model::BlindTargetState& state, const model::BlindParams& params, int now, bool& timeRewind,
                     bool& newExposure);
    model::BlindDecision Evaluate(model::BlindTargetState& state, const model::TargetObservation& obs,
                                  const model::BlindLightSource* lights, const model::BlindParams& params, int now,
                                  int glanceUsed, int frame);
    // Overload for callers that already ran PrepareTime (e.g. to learn
    // newExposure before LOS filtering): pass the flags instead of
    // re-evaluating them against the same state.
    model::BlindDecision Evaluate(model::BlindTargetState& state, const model::TargetObservation& obs,
                                  const model::BlindLightSource* lights, const model::BlindParams& params, int now,
                                  int glanceUsed, int frame, bool timeRewind, bool newExposure);
    void CommitEffect(model::BlindTargetState& state, const model::BlindDecision& decision,
                      const model::BlindEffectResult& result, int now);
};

} // namespace blind::state
