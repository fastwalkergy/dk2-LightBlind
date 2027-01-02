#include "PositionalSound.h"

#include <cstring>

namespace posaudio {
namespace {

constexpr int kMaxCachedIds = 16;
constexpr int kHashedStringSize = 16;
constexpr int kPlaybackOptionsSize = 32;
constexpr int kPlaybackVolumeOffset = 8;
constexpr int kPlaybackPitchOffset = 12;

struct CachedId {
    const char* name = nullptr;
    bool initialized = false;
    bool loggedInvalid = false;
    alignas(8) unsigned char bytes[kHashedStringSize] = {};
};

CachedId g_ids[kMaxCachedIds];

bool Available()
{
    return game::HashedString_Ctor.Resolved() && game::SoundManager_IsSoundIDValid.Resolved() &&
           game::SoundManager_Play.Resolved();
}

CachedId* FindOrAdd(const char* soundId)
{
    for (CachedId& slot : g_ids) {
        if (slot.name && std::strcmp(slot.name, soundId) == 0) {
            return &slot;
        }
    }
    for (CachedId& slot : g_ids) {
        if (!slot.name) {
            slot.name = soundId;
            return &slot;
        }
    }
    return nullptr;
}

bool Prepare(CachedId& slot)
{
    if (!slot.initialized) {
        std::memset(slot.bytes, 0, sizeof(slot.bytes));
        game::HashedString_Ctor(slot.bytes, slot.name, false);
        slot.initialized = true;
    }
    if (!game::SoundManager_IsSoundIDValid(slot.bytes)) {
        if (!slot.loggedInvalid) {
            slot.loggedInvalid = true;
            if (game::api) {
                game::api->Log("sound \"%s\" isn't loaded; using the fallback emitter", slot.name);
            }
        }
        return false;
    }
    return true;
}

} // namespace

bool Play(const char* soundId, const game::Vector3* position)
{
    if (!soundId || !position || !Available()) {
        return false;
    }
    CachedId* slot = FindOrAdd(soundId);
    if (!slot || !Prepare(*slot)) {
        return false;
    }

    alignas(8) unsigned char options[kPlaybackOptionsSize] = {};
    const float volume = 1.0f;
    const float pitch = 1.0f;
    std::memcpy(options + kPlaybackVolumeOffset, &volume, sizeof(volume));
    std::memcpy(options + kPlaybackPitchOffset, &pitch, sizeof(pitch));
    game::SoundManager_Play(slot->bytes, 0u, 0u, options, position);
    return true;
}

} // namespace posaudio
