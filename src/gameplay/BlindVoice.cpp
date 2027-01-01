// Light blind voice lines: one-shot SoundEmitters from mod/entities/dk2ml_vlasers.xml (blind cries, back-alert
// shouts and drop-weapon commands). Only the latest emitter of each clip is kept; if it is still alive on the next play it is flagged for
// deletion, so emitters don't pile up. The emitter is stopped when its speaker dies. Voice events are recorded with
// their game time and kept in the replay file through the loader's replay data (AddReplayData, API 3).
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

#include "BlindInternal.h"
#include "Lasers.h"
#include "game/Game.h"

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
    kSoundCount
};
constexpr const char* kSoundTemplates[kSoundCount] = {
    "dk2ml_vlasers_blind_cry_1", "dk2ml_vlasers_blind_cry_2", "dk2ml_vlasers_shout_1", "dk2ml_vlasers_shout_2",
    "dk2ml_vlasers_shout_3",     "dk2ml_vlasers_drop_weapon_1", "dk2ml_vlasers_drop_weapon_2",
    "dk2ml_vlasers_drop_weapon_4", "dk2ml_vlasers_drop_weapon_5",
};
constexpr SoundTemplate kBlindCries[] = {kSoundBlindCry1, kSoundBlindCry2};
constexpr SoundTemplate kBackShouts[] = {kSoundBackShout1, kSoundBackShout2, kSoundBackShout3};
constexpr SoundTemplate kDropWeaponShouts[] = {kSoundDropWeapon1, kSoundDropWeapon2, kSoundDropWeapon4,
                                               kSoundDropWeapon5};

constexpr int kVoiceGlobalCooldownMs = 2500; // at most one blind cry / back-alert shout across all enemies
constexpr int kVoiceHumanCooldownMs = 8000;  // and at most one per enemy
constexpr float kDropWeaponRangeM = 10.0f;   // only enemies within shouting range get the command
constexpr int kDropWeaponWaveMs = 1500;      // new hits this soon after a command are covered by the same shout
constexpr int kDropWeaponCooldownMs = 5000;  // at most one drop-weapon command across the team in this long
int g_lastVoiceMs = -1000000;
SoundTemplate g_lastVoiceTemplate = kSoundCount; // never matches a template
int g_dropCommandUntilMs = -1000000;
int g_lastDropCommandMs = -1000000;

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
    return CreateSound(sound, sourceId);
}

// Picks a random clip from the pool, never the same clip twice in a row, and applies the global and per-enemy
// cooldowns. The cooldowns are game time, so they stop while paused and slow down with slow motion.
bool PlayVoice(const SoundTemplate* pool, int count, Exposed& exposed, int now, uint32_t sourceId)
{
    if (count <= 0 || BlindInCooldown(now, g_lastVoiceMs, kVoiceGlobalCooldownMs) ||
        BlindInCooldown(now, exposed.lastVoiceMs, kVoiceHumanCooldownMs)) {
        return false;
    }
    int index = static_cast<int>(BlindRng()() % count);
    if (count > 1 && pool[index] == g_lastVoiceTemplate) {
        index = (index + 1) % count;
    }
    const SoundTemplate sound = pool[index];
    if (!PlaySound(sound, sourceId, now)) {
        return false;
    }
    g_lastVoiceMs = now;
    g_lastVoiceTemplate = sound;
    exposed.lastVoiceMs = now;
    return true;
}

// The drop-weapon command is rule-driven (team cooldown covers it), so other voices' cooldown doesn't suppress it.
bool PlayDropWeaponVoice(Exposed& exposed, int now, uint32_t sourceId)
{
    const int count = static_cast<int>(std::size(kDropWeaponShouts));
    int index = static_cast<int>(BlindRng()() % count);
    if (count > 1 && kDropWeaponShouts[index] == g_lastVoiceTemplate) {
        index = (index + 1) % count;
    }
    const SoundTemplate sound = kDropWeaponShouts[index];
    if (!PlaySound(sound, sourceId, now)) {
        return false;
    }
    g_lastVoiceMs = now;
    g_lastVoiceTemplate = sound;
    exposed.lastVoiceMs = now;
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
}

void LoadReplay(const void* data, size_t size, void*)
{
    g_voiceHaveReplay = false;
    g_voiceReplayData.events.clear();
    g_voiceReplayCursor = {};
    uint16_t format = 0;
    uint32_t count = 0;
    dk2ml::ByteReader in{data, size};
    if (!data || size < 6 || !in.Get(&format) || format != kVoiceReplayFormat || !in.Get(&count) ||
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
    DebugLog("replay: %zu voice events", g_voiceReplayData.events.size());
}

} // namespace

bool Blind_DropWeaponCommand(Exposed& exposed, uint32_t sourceId, float distanceM, int now)
{
    if (now < g_lastDropCommandMs) {
        g_lastDropCommandMs = -1000000;
        g_dropCommandUntilMs = -1000000;
    }
    if (!g_settings.blindDropWeapon || distanceM > kDropWeaponRangeM) {
        return false;
    }
    if (now < g_dropCommandUntilMs) {
        return true; // covered by the shout that just went out
    }
    if (BlindInCooldown(now, g_lastDropCommandMs, kDropWeaponCooldownMs)) {
        return false;
    }
    g_lastDropCommandMs = now;
    g_dropCommandUntilMs = now + kDropWeaponWaveMs;
    PlayDropWeaponVoice(exposed, now, sourceId);
    return true;
}

bool Blind_PlayVoice(BlindVoicePool pool, Exposed& exposed, int now, uint32_t sourceId)
{
    switch (pool) {
    case BlindVoicePool::Cries:
        return PlayVoice(kBlindCries, static_cast<int>(std::size(kBlindCries)), exposed, now, sourceId);
    case BlindVoicePool::BackShouts:
        return PlayVoice(kBackShouts, static_cast<int>(std::size(kBackShouts)), exposed, now, sourceId);
    case BlindVoicePool::DropWeapon:
        return PlayVoice(kDropWeaponShouts, static_cast<int>(std::size(kDropWeaponShouts)), exposed, now, sourceId);
    }
    return false;
}

void BlindVoice_MissionStart()
{
    g_lastVoiceMs = -1000000;
    g_lastVoiceTemplate = kSoundCount;
    g_dropCommandUntilMs = -1000000;
    g_lastDropCommandMs = -1000000;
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
void Blind_SoundTick()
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

void Blind_AudioReplayTick()
{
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
    }
    cursor.lastTimeMs = now;
}

bool Blind_AddReplayData(const DK2ML_API* api)
{
    return dk2ml::AddReplayData(api, kVoiceReplayKey, SaveReplay, LoadReplay);
}
