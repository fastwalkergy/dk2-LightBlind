#pragma once

#include <cstdint>

#include "gameplay/blind/model/BlindModels.h"
#include "gameplay/blind/state/BlindStateMachine.h"
#include "gameplay/blind/state/BlindStateStore.h"
#include "gameplay/blind/runtime/BlindObservation.h"
#include "gameplay/blind/effect/BlindEffectExecutor.h"
#include "Lasers.h"

namespace blind::runtime {

class BlindEventBus {
  public:
    void Clear() { count_ = 0; }
    void Publish(const model::BlindEvent& event);
    int Count() const { return count_; }
    const model::BlindEvent* Data() const { return events_; }

  private:
    model::BlindEvent events_[64];
    int count_ = 0;
};

class BlindController {
  public:
    void AddLight(void* human, const game::Vector3& from, const game::Vector3& aim, const LightStyle& style,
                  bool strobing, bool focused);
    void FlushFrame();
    void Forget(void* human);
    void MissionStart();
    void LogStatus();

  private:
    struct DebugState {
        uint32_t id = 0;
        int reason = 0;
        int lastLogMs = -1000000;
    };

    model::BlindParams BuildParams(int now) const;
    bool NoteDebugState(uint32_t id, int reason, int now);

    state::BlindStateStore states_;
    state::BlindStateMachine machine_;
    BlindLightRegistry lights_;
    BlindObservationCollector collector_;
    effect::BlindEffectExecutor executor_;
    BlindEventBus events_;
    DebugState debugStates_[128];
    int debugStateCount_ = 0;
    int glanceWindowMs_ = 0;
    int glanceUsed_ = 0;
    int frame_ = 0;
};

} // namespace blind::runtime
