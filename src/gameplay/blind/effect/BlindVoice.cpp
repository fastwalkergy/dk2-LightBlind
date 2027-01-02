// Light blind voice lines: positional playback from the mod's sound library, with one-shot SoundEmitters from
// mod/entities/dk2ml_vlasers.xml as fallback (blind cries, back-alert shouts and drop-weapon commands). Only the latest
// fallback emitter of each clip is kept; if it is still alive on the next play it is flagged for deletion, so emitters
// don't pile up. Voice events are recorded with their game time and kept in the replay file through the loader's replay
// data (AddReplayData, API 3).
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

#include "BlindModules.h"
#include "Lasers.h"
#include "gameplay/PositionalSound.h"
#include "game/Game.h"

namespace blind::effect {

namespace {

enum SoundTemplate {
    kSoundBlindCry1,
    kSoundBlindCry2,
    kSoundBackShout1,
    kSoundBackShout2,
    kSoundBackShout3,
    kSoundDropWeapon1,
    kSoundDropWeapon2,
    kSoundDropWeapon4,
    kSoundDropWeapon5,
    kSoundDropWeapon3, // appended so older replays keep their template indices
    kSoundCount
};
constexpr const char* kSoundTemplates[kSoundCount] = {
    "dk2ml_vlasers_blind_cry_1", "dk2ml_vlasers_blind_cry_2", "dk2ml_vlasers_shout_1", "dk2ml_vlasers_shout_2",
    "dk2ml_vlasers_shout_3",     "dk2ml_vlasers_drop_weapon_1", "dk2ml_vlasers_drop_weapon_2",
    "dk2ml_vlasers_drop_weapon_4", "dk2ml_vlasers_drop_weapon_5", "dk2ml_vlasers_drop_weapon_3",
};
constexpr SoundTemplate kBlindCries[] = {kSoundBlindCry1, kSoundBlindCry2};
constexpr SoundTemplate kBackShouts[] = {kSoundBackShout1, kSoundBackShout2, kSoundBackShout3};
constexpr SoundTemplate kDropWeaponShouts[] = {kSoundDropWeapon1, kSoundDropWeapon2, kSoundDropWeapon3,
                                               kSoundDropWeapon4, kSoundDropWeapon5};

constexpr int kVoiceGlobalCooldownMs = 2500; // at most one blind cry / back-alert shout across all enemies
constexpr int kVoiceHumanCooldownMs = 8000;  // and at most one per enemy
constexpr float kDropWeaponRangeM = 10.0f;   // only enemies within shouting range of the flashing trooper get the command
constexpr int kDropWeaponCoverMs = 1200;     // new hits by the same trooper during one shout are covered by it
constexpr int kDropWeaponCooldownMs = 2000;  // per-trooper cooldown (about one spoken command plus a short breath)
constexpr int kMaxDropCommandTroopers = 32;
int g_lastVoiceMs = -1000000;
SoundTemplate g_lastCry = kSoundCount; // never matches a template
SoundTemplate g_lastBackShout = kSoundCount;
SoundTemplate g_lastDropWeapon = kSoundCount;
int g_dropWeaponBag[static_cast<int>(std::size(kDropWeaponShouts))] = {};
int g_dropWeaponBagPos = static_cast<int>(std::size(kDropWeaponShouts));

struct DropCommandState {
    uint32_t trooperId = 0;
    int lastMs = -1000000;
    int coverUntilMs = -1000000;
};
DropCommandState g_dropCommands[kMaxDropCommandTroopers];
int g_dropCommandNextSlot = 0;
int g_dropCommandClockMs = -1000000;

void ResetDropCommands()
{
    for (DropCommandState& state : g_dropCommands) {
        state = {};
    }
    g_dropCommandNextSlot = 0;
    g_dropCommandClockMs = -1000000;
}

DropCommandState& DropCommandStateFor(uint32_t trooperId)
{
    for (DropCommandState& state : g_dropCommands) {
        if (state.trooperId == trooperId) {
            return state;
        }
    }
    for (DropCommandState& state : g_dropCommands) {
        if (state.trooperId == 0) {
            state = {trooperId, -1000000, -1000000};
            return state;
        }
    }
    DropCommandState& state = g_dropCommands[g_dropCommandNextSlot];
    g_dropCommandNextSlot = (g_dropCommandNextSlot + 1) % kMaxDropCommandTroopers;
    state = {trooperId, -1000000, -1000000};
    return state;
}

// Sound clips: one-shot runtime SoundEmitters from the mod's entity XML, one slot per clip.
struct SoundEmitterSlot {
    uint32_t id;
    void* entity;
    uint32_t sourceId; // the human that spoke; the emitter is stopped when it dies (0 = no source)
};
SoundEmitterSlot g_soundEmitters[kSoundCount];
bool g_soundEmitterFailed[kSoundCount] = {};

// Replay data: events keep the game time, chosen clip and speaker id so playback follows the exact live audio.
struct VoiceReplayEvent {
    int32_t timeMs;
    uint8_t sound;
    uint32_t sourceId;
};
struct VoiceReplayRecording {
    std::vector<VoiceReplayEvent> events;
};
VoiceReplayRecording g_voiceRecording; // this mission, in play
VoiceReplayRecording g_voiceReplayData; // the replay being watched, from its file
bool g_voiceHaveReplay = false;
VoiceReplayRecording g_voiceSavedRecording; // last saved data; fallback when the loader hands back nothing
bool g_voiceSavedValid = false;
bool g_voiceFallbackUsed = false;
std::chrono::steady_clock::time_point g_voiceSavedAt{};
constexpr auto kReplayFallbackWindow = std::chrono::seconds(5);

struct VoiceReplayCursor {
    bool valid = false;
    int lastTimeMs = 0;
    size_t next = 0;
};
VoiceReplayCursor g_voiceReplayCursor;

constexpr char kVoiceReplayKey[] = "era.vlasers.voice";
constexpr uint16_t kVoiceReplayFormat = 1;
constexpr uint32_t kMaxVoiceReplayEvents = 65535;
constexpr int kReplayStartWindowMs = 500;
constexpr int kReplaySkipGapMs = 5000;

void* LiveEntity(const SoundEmitterSlot& piece)
{
    // Before ResolveAll (LoadSettings -> Blind_MissionStart) g_pGameClient has no address yet: don't touch it.
    if (piece.id == 0 || piece.id >= game::kEntityPoolSize || !game::g_pGameClient) {
        return nullptr;
    }
    void* client = *game::g_pGameClient;
    if (!client) {
        return nullptr;
    }
    void* const* pool = &dk2ml::At<void*>(client, game::GameCommon_m_entityPool.Offset());
    return pool[piece.id] == piece.entity ? piece.entity : nullptr;
}

bool SoundMuted(SoundTemplate sound)
{
    switch (sound) {
    case kSoundBlindCry1:
    case kSoundBlindCry2:
        return !g_settings.soundBlindCry;
    case kSoundBackShout1:
    case kSoundBackShout2:
    case kSoundBackShout3:
        return !g_settings.soundBackShout;
    case kSoundDropWeapon1:
    case kSoundDropWeapon2:
    case kSoundDropWeapon3:
    case kSoundDropWeapon4:
    case kSoundDropWeapon5:
        return !g_settings.soundDropWeapon;
    case kSoundCount:
        break;
    }
    return false;
}

// Client frame only. Returns false when the sound couldn't be created (e.g. the mod's sound data is missing).
bool CreateSound(SoundTemplate sound, uint32_t sourceId)
{
    if (SoundMuted(sound)) {
        return true; // keep voice timing/outcomes unchanged; only skip creating the emitter
    }    game::Vector3 position{};
    bool hasPosition = false;
    if (void* speaker = sourceId ? Units_Human(sourceId) : nullptr) {
        position = game::Entity_Common_m_origin(speaker);
        position.y += 1.5f;
        hasPosition = true;
    }
    if (posaudio::Play(kSoundTemplates[sound], hasPosition ? &position : nullptr)) {
        return true;
    }
    void* client = *game::g_pGameClient;
    if (!client || !game::SoundEmitter_Client_Init || g_soundEmitterFailed[sound]) {
        return false;
    }
    if (void* previous = LiveEntity(g_soundEmitters[sound])) {
        game::Entity_Common_m_flags(previous) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
    }
    g_soundEmitters[sound] = {};
    void* entity = game::GameClient_CreateRuntimeEntity(client, kSoundTemplates[sound], nullptr, true);
    if (!entity) {
        g_soundEmitterFailed[sound] = true;
        game::api->Log("couldn't create the \"%s\" sound emitter; no sound from it until the next mission",
                       kSoundTemplates[sound]);
        return false;
    }
    game::SoundEmitter_Client_Init(entity);
    g_soundEmitters[sound] = {game::Entity_Common_m_id(entity), entity, sourceId};
    return true;
}

void RecordVoiceEvent(SoundTemplate sound, uint32_t sourceId, int timeMs)
{
    if (g_voiceRecording.events.size() < kMaxVoiceReplayEvents) {
        g_voiceRecording.events.push_back({timeMs, static_cast<uint8_t>(sound), sourceId});
    }
}

bool PlaySound(SoundTemplate sound, uint32_t sourceId, int now)
{
    if (game::GameCommon_IsReplaying()) {
        return true; // replay playback plays the recorded event instead
    }
    RecordVoiceEvent(sound, sourceId, now);
    const bool ok = CreateSound(sound, sourceId);
    DebugLog("blind: voice %s source=%u muted=%d ok=%d now=%d", kSoundTemplates[sound], sourceId,
             SoundMuted(sound) ? 1 : 0, ok ? 1 : 0, now);
    return ok;
}

// Picks a random clip from the pool, never the same clip twice in a row within that pool, and applies the global and
// per-enemy cooldowns. The cooldowns are game time, so they stop while paused and slow down with slow motion.
bool PlayVoice(const SoundTemplate* pool, int count, int& lastVoiceMs, int now, uint32_t sourceId, SoundTemplate& last)
{
    if (count <= 0 || InCooldown(now, g_lastVoiceMs, kVoiceGlobalCooldownMs) ||
        InCooldown(now, lastVoiceMs, kVoiceHumanCooldownMs)) {
        return false;
    }
    int index = static_cast<int>(Rng()() % count);
    if (count > 1 && pool[index] == last) {
        index = (index + 1) % count;
    }
    const SoundTemplate sound = pool[index];
    if (!PlaySound(sound, sourceId, now)) {
        return false;
    }
    g_lastVoiceMs = now;
    last = sound;
    lastVoiceMs = now;
    return true;
}

// The drop-weapon command is rule-driven (team cooldown covers it), so other voices' cooldown doesn't suppress it.
// A shuffled bag plays every clip once per cycle (pseudo-random order) and avoids repeating across bag boundaries.
bool PlayDropWeaponVoice(int& lastVoiceMs, int now, uint32_t sourceId)
{
    constexpr int count = static_cast<int>(std::size(kDropWeaponShouts));
    if (g_dropWeaponBagPos >= count) {
        for (int i = 0; i < count; ++i) {
            g_dropWeaponBag[i] = i;
        }
        for (int i = count - 1; i > 0; --i) {
            const int j = static_cast<int>(Rng()() % (i + 1));
            std::swap(g_dropWeaponBag[i], g_dropWeaponBag[j]);
        }
        if (count > 1 && kDropWeaponShouts[g_dropWeaponBag[0]] == g_lastDropWeapon) {
            std::swap(g_dropWeaponBag[0], g_dropWeaponBag[1]);
        }
        g_dropWeaponBagPos = 0;
    }
    const SoundTemplate sound = kDropWeaponShouts[g_dropWeaponBag[g_dropWeaponBagPos++]];
    if (!PlaySound(sound, sourceId, now)) {
        return false;
    }
    g_lastVoiceMs = now;
    g_lastDropWeapon = sound;
    lastVoiceMs = now;
    return true;
}

void SaveReplay(DK2ML_ReplayWriter* out, void*)
{
    dk2ml::ReplayOut w{game::api, out};
    w.Put<uint16_t>(kVoiceReplayFormat);
    w.Put<uint32_t>(static_cast<uint32_t>(g_voiceRecording.events.size()));
    for (const VoiceReplayEvent& event : g_voiceRecording.events) {
        w.Put<int32_t>(event.timeMs);
        w.Put<uint8_t>(event.sound);
        w.Put<uint32_t>(event.sourceId);
    }
    if (w.Ok()) {
        DebugLog("replay: saving %zu voice events", g_voiceRecording.events.size());
    }
    g_voiceSavedRecording = g_voiceRecording;
    g_voiceSavedAt = std::chrono::steady_clock::now();
    g_voiceSavedValid = true;
    g_voiceFallbackUsed = false;
}

void LoadReplay(const void* data, size_t size, void*)
{
    g_voiceHaveReplay = false;
    g_voiceReplayData.events.clear();
    g_voiceReplayCursor = {};
    if (!data || size == 0) {
        const auto now = std::chrono::steady_clock::now();
        if (g_voiceSavedValid && now - g_voiceSavedAt <= kReplayFallbackWindow) {
            g_voiceReplayData = g_voiceSavedRecording;
            g_voiceHaveReplay = true;
            g_voiceFallbackUsed = true;
            g_voiceSavedAt = now;
            DebugLog("replay: loader had no data; using the just-saved %zu voice events",
                     g_voiceReplayData.events.size());
            return;
        }
        DebugLog("replay: no usable voice events in this replay");
        return;
    }
    uint16_t format = 0;
    uint32_t count = 0;
    dk2ml::ByteReader in{data, size};
    if (!in.Get(&format) || format != kVoiceReplayFormat || !in.Get(&count) ||
        count > kMaxVoiceReplayEvents || static_cast<size_t>(count) * 9 > size - 6) {
        DebugLog("replay: no usable voice events in this replay");
        return;
    }
    VoiceReplayRecording recording;
    recording.events.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        int32_t timeMs = 0;
        uint8_t sound = 0;
        uint32_t sourceId = 0;
        if (!in.Get(&timeMs) || !in.Get(&sound) || !in.Get(&sourceId) || sound >= kSoundCount) {
            DebugLog("replay: bad voice replay data; no voice replay");
            return;
        }
        recording.events.push_back({timeMs, sound, sourceId});
    }
    std::stable_sort(recording.events.begin(), recording.events.end(),
                     [](const VoiceReplayEvent& a, const VoiceReplayEvent& b) { return a.timeMs < b.timeMs; });
    g_voiceReplayData = std::move(recording);
    g_voiceHaveReplay = true;
    g_voiceSavedValid = false;
    g_voiceFallbackUsed = false;
    DebugLog("replay: %zu voice events", g_voiceReplayData.events.size());
}

} // namespace

bool DropWeaponCommand(int& lastVoiceMs, uint32_t sourceId, float distanceM, int now)
{
    if (now < g_dropCommandClockMs) {
        ResetDropCommands();
    }
    if (now > g_dropCommandClockMs) {
        g_dropCommandClockMs = now;
    }
    if (!g_settings.blindDropWeapon) {
        return false;
    }
    if (sourceId == 0 || distanceM > kDropWeaponRangeM) {
        return false;
    }
    DropCommandState& state = DropCommandStateFor(sourceId);
    if (now < state.coverUntilMs) {
        return true; // covered by this trooper's shout still in the air
    }
    if (InCooldown(now, state.lastMs, kDropWeaponCooldownMs)) {
        return false;
    }
    state.lastMs = now;
    state.coverUntilMs = now + kDropWeaponCoverMs;
    PlayDropWeaponVoice(lastVoiceMs, now, sourceId);
    DebugLog("blind: drop-weapon command issued by trooper %u (distance %.1f m, gameTime=%d)", sourceId, distanceM,
             now);
    return true;
}

bool PlayVoice(BlindVoicePool pool, int& lastVoiceMs, int now, uint32_t sourceId)
{
    switch (pool) {
    case BlindVoicePool::Cries:
        return PlayVoice(kBlindCries, static_cast<int>(std::size(kBlindCries)), lastVoiceMs, now, sourceId, g_lastCry);
    case BlindVoicePool::BackShouts:
        return PlayVoice(kBackShouts, static_cast<int>(std::size(kBackShouts)), lastVoiceMs, now, sourceId,
                         g_lastBackShout);
    case BlindVoicePool::DropWeapon:
        return PlayVoice(kDropWeaponShouts, static_cast<int>(std::size(kDropWeaponShouts)), lastVoiceMs, now, sourceId,
                         g_lastDropWeapon);
    }
    return false;
}

void VoiceMissionStart()
{
    g_lastVoiceMs = -1000000;
    g_lastCry = kSoundCount;
    g_lastBackShout = kSoundCount;
    g_lastDropWeapon = kSoundCount;
    g_dropWeaponBagPos = static_cast<int>(std::size(kDropWeaponShouts));
    ResetDropCommands();
    g_voiceRecording.events.clear();
    g_voiceReplayCursor = {};
    for (int i = 0; i < kSoundCount; ++i) {
        if (void* entity = LiveEntity(g_soundEmitters[i])) {
            game::Entity_Common_m_flags(entity) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
        }
        g_soundEmitters[i] = {};
        g_soundEmitterFailed[i] = false;
    }
}

// Called once per client frame: stops any voice emitter whose speaker has died or left the map.
// One EachHuman pass checks all live sources instead of scanning once per sound slot.
void SoundTick()
{
    if (!*game::g_pGameClient || game::GameCommon_IsReplaying()) {
        return; // replay playback has no live speaker tracking; let recorded clips finish
    }
    void* liveEntities[kSoundCount] = {};
    bool anyLive = false;
    int pendingSources = 0;
    for (int i = 0; i < kSoundCount; ++i) {
        liveEntities[i] = LiveEntity(g_soundEmitters[i]);
        if (liveEntities[i]) {
            anyLive = true;
            if (g_soundEmitters[i].sourceId != 0) {
                ++pendingSources;
            }
        }
    }
    if (!anyLive) {
        return;
    }
    bool sourceAlive[kSoundCount] = {};
    if (pendingSources > 0) {
        game::EachHuman([&](void* human) {
            if (game::Entity_Common_m_health(human) <= 0) {
                return true;
            }
            const uint32_t id = game::Entity_Common_m_id(human);
            for (int i = 0; i < kSoundCount; ++i) {
                if (liveEntities[i] && !sourceAlive[i] && g_soundEmitters[i].sourceId == id) {
                    sourceAlive[i] = true;
                    --pendingSources;
                }
            }
            return pendingSources > 0;
        });
    }
    for (int i = 0; i < kSoundCount; ++i) {
        SoundEmitterSlot& slot = g_soundEmitters[i];
        if (!liveEntities[i]) {
            slot = {};
            continue;
        }
        if (slot.sourceId != 0 && !sourceAlive[i]) {
            game::Entity_Common_m_flags(liveEntities[i]) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
            slot = {};
        }
    }
}

void AudioReplayTick()
{
    if (g_voiceFallbackUsed && g_voiceSavedValid && game::GameCommon_IsReplaying()) {
        g_voiceSavedAt = std::chrono::steady_clock::now();
    }
    if (!game::GameCommon_IsReplaying() || !g_voiceHaveReplay || g_voiceReplayData.events.empty()) {
        return;
    }
    void* client = *game::g_pGameClient;
    if (!client) {
        return;
    }
    const int now = game::GameCommon_m_gameTime(client);
    const std::vector<VoiceReplayEvent>& events = g_voiceReplayData.events;
    VoiceReplayCursor& cursor = g_voiceReplayCursor;
    auto skipTo = [&](int timeMs) {
        cursor.next = 0;
        while (cursor.next < events.size() && events[cursor.next].timeMs <= timeMs) {
            ++cursor.next;
        }
    };
    if (!cursor.valid) {
        cursor.valid = true;
        cursor.lastTimeMs = now;
        if (now > kReplayStartWindowMs) {
            skipTo(now);
            return;
        }
        cursor.next = 0;
    }
    if (now < cursor.lastTimeMs || now - cursor.lastTimeMs > kReplaySkipGapMs) {
        skipTo(now);
        cursor.lastTimeMs = now;
        return;
    }
    while (cursor.next < events.size() && events[cursor.next].timeMs <= now) {
        const VoiceReplayEvent& event = events[cursor.next++];
        CreateSound(static_cast<SoundTemplate>(event.sound), event.sourceId);
        DebugLog("replay: voice event t=%d sound=%s source=%u", event.timeMs,
                 kSoundTemplates[event.sound], event.sourceId);
    }
    cursor.lastTimeMs = now;
}

bool AddVoiceReplayData(const DK2ML_API* api)
{
    return dk2ml::AddReplayData(api, kVoiceReplayKey, SaveReplay, LoadReplay);
}

} // namespace blind::effect
