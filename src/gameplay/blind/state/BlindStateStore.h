#pragma once

#include <cstdint>
#include <unordered_map>

#include "gameplay/blind/model/BlindModels.h"

namespace blind::state {

class BlindStateStore {
  public:
    model::BlindTargetState* Find(uint32_t id);
    model::BlindTargetState& GetOrCreate(uint32_t id);
    void Erase(uint32_t id);
    void Clear();

  private:
    std::unordered_map<uint32_t, model::BlindTargetState> states_;
};

} // namespace blind::state
