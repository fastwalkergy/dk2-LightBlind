#pragma once

#include "game/Game.h"

namespace posaudio {

// Plays a sound from the game's sound library at a world position. Returns false when the positional API or the
// sound ID is unavailable, so callers can fall back to their SoundEmitter path.
bool Play(const char* soundId, const game::Vector3* position);

} // namespace posaudio
