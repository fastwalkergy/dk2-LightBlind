#include "BlindStateStore.h"

namespace blind::state {

model::BlindTargetState* BlindStateStore::Find(uint32_t id)
{
    auto found = states_.find(id);
    return found == states_.end() ? nullptr : &found->second;
}

model::BlindTargetState& BlindStateStore::GetOrCreate(uint32_t id)
{
    return states_[id];
}

void BlindStateStore::Erase(uint32_t id)
{
    states_.erase(id);
}

void BlindStateStore::Clear()
{
    states_.clear();
}

} // namespace blind::state
