// Tactical lights: a stock "Light Spot" per trooper plus the mod's glow and cone sprites (mod/entities/dk2ml_vlasers.xml),
// made on first use and placed every frame from the laser beam (Lasers.cpp), with a brightness flicker on top.
// The light itself is client-side: the AI doesn't see it. While it's on, enemies in its cone are stunned by Blind.cpp.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <unordered_map>
#include <vector>

#include "Lasers.h"
#include "gameplay/PositionalSound.h"
#include "game/Game.h"

namespace {

enum Part { kSpot, kGlow, kCone, kPartCount };

// The last two need the mod's data loaded.
constexpr const char* kTemplates[kPartCount] = {"Light Spot", "dk2ml_vlasers_glow", "dk2ml_vlasers_cone"};
constexpr int kLightColorFloats = 6; // Vector3[2]
constexpr float kPi = 3.14159265f;
constexpr float kTiltDeg = 8.0f; // a level cone at chest height misses the nearby floor
constexpr float kGlowSizeM = 0.3f; // at glowSize 1
constexpr float kGlowFadeDeg = 20.0f; // past glowAngleDeg
constexpr float kConeAlpha = 128.0f; // at coneStrength 1
constexpr float kMinConeM = 0.1f;
constexpr float kConeOverscan = 1.3f; // the texture's soft edge past the cone width ($overscan, make_fx_texture.ps1)
// Flicker (at flicker 1), on game time: still while paused, slowed by slow-mo, replayed alike.
constexpr float kFlickerAmount = 0.05f;
constexpr double kFlickerHz = 3.0;

// The game can delete local lights itself (TryFreeingUpSomeEntities), so the id is checked against the entity pool.
struct Piece {
    uint32_t id;
    void* entity;
};

struct Tracked {
    Piece parts[kPartCount];
    bool shown;
};

std::unordered_map<void*, Tracked> g_lights; // by Human_Client
bool g_createFailed[kPartCount] = {}; // until the next mission
bool g_loggedFailure[kPartCount] = {};

constexpr const char* kOverheatTemplate = "dk2ml_vlasers_overheat";
constexpr float kOverheatIconHeightM = 2.05f;
constexpr float kOverheatIconSizeM = 0.28f;
std::unordered_map<void*, Piece> g_overheatIcons; // by Human_Client
bool g_overheatCreateFailed = false;
bool g_overheatLoggedFailure = false;

// The light switch's click: positional SoundManager playback, falling back to one-shot runtime SoundEmitters from
// the mod's entity XML. Only the latest fallback emitter is kept; if it is still alive on the next press it is
// flagged for deletion, so presses don't pile up entities.
constexpr const char* kSwitchSoundId = "dk2ml_vlasers_light_switch";
constexpr const char* kSwitchSoundTemplate = "dk2ml_vlasers_switch_sfx";
Piece g_switchSound;
bool g_switchSoundFailed = false;
enum LightSoundState : uint8_t { kLightOff = 0, kLightSteady = 1, kLightStrobe = 2 };
std::unordered_map<uint32_t, uint8_t> g_lightStates; // 0 off, 1 steady, 2 strobe

struct SwitchEvent {
    int32_t timeMs;
    uint32_t sourceId;
    uint8_t state;
    uint8_t mode;
};
struct ReplayLightState {
    uint8_t state = kLightOff;
    uint8_t mode = 0;
};
std::vector<SwitchEvent> g_switchRecording; // this mission, in play
std::vector<SwitchEvent> g_switchReplayData; // the replay being watched, from its file
bool g_switchHaveReplay = false;
bool g_switchHaveVisualReplay = false;
std::unordered_map<uint32_t, ReplayLightState> g_replayLightStates;
std::vector<SwitchEvent> g_switchSavedRecording; // last saved data; fallback when the loader hands back nothing
bool g_switchSavedValid = false;
bool g_switchFallbackUsed = false;
std::chrono::steady_clock::time_point g_switchSavedAt{};
constexpr auto kSwitchReplayFallbackWindow = std::chrono::seconds(5);
struct SwitchReplayCursor {
    bool valid = false;
    int lastTimeMs = 0;
    size_t next = 0;
};
SwitchReplayCursor g_switchReplayCursor;
constexpr char kSwitchReplayKey[] = "era.vlasers.lightsfx";
constexpr uint16_t kSwitchReplayFormat = 2;
constexpr uint32_t kMaxSwitchReplayEvents = 65535;
constexpr int kReplayStartWindowMs = 500;
constexpr int kReplaySkipGapMs = 5000;

void* Live(const Piece& piece)
{
    // Before ResolveAll (LoadSettings -> Lights_MissionStart) g_pGameClient has no address yet: don't touch it.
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

void SetSpriteColor(void* entity, uint32_t color)
{
    void* sprite = game::Entity_Client_m_pRenderObject2D(entity);
    if (!sprite) {
        return;
    }
    for (int i = 0; i < game::kQuadVertices; ++i) {
        game::QuadColor(sprite, i) = color;
    }
}

// The entity's update rebuilds the quad every frame for local ids.
void SetSpriteSize(void* entity, float length, float width)
{
    void* sprite = game::Entity_Client_m_pRenderObject2D(entity);
    if (!sprite) {
        return;
    }
    int size = game::RenderObject2D_size.Offset();
    dk2ml::At<float>(sprite, size + game::Vector2_x.Offset()) = length;
    dk2ml::At<float>(sprite, size + game::Vector2_y.Offset()) = width;
    game::RenderObject2D_bNeedsUpdate(sprite) = true;
}

// Drops the shadow too: a moving shadowed light rebuilds every shadowed light's rays.
void Disable(void* light)
{
    game::Light_Client_m_isLightDisabled(light) = true;
    for (const dk2ml::Field<uint8_t>* params : {&game::Light_Client_m_light, &game::Light_Client_m_lightCurrent}) {
        dk2ml::At<int>(light, params->Offset() + game::sLightParams_limitType.Offset()) =
            static_cast<int>(game::LIGHT_LIMIT_NONE.Get());
    }
    game::Light_Client_m_dataChanged(light) = true;
}

void HidePart(Part part, void* entity)
{
    if (part == kSpot) {
        Disable(entity);
    } else {
        SetSpriteColor(entity, 0); // additive
    }
}

// Client frame only: CreateRuntimeEntity takes its id from g_pGameCommon. Null for an unknown template.
void* Create(Part part)
{
    void* client = *game::g_pGameClient;
    void* entity = client ? game::GameClient_CreateRuntimeEntity(client, kTemplates[part], nullptr, true) : nullptr;
    if (!entity) {
        g_createFailed[part] = true;
        if (!g_loggedFailure[part]) {
            game::api->Log("couldn't create a \"%s\" for a tactical light; none until the next mission",
                           kTemplates[part]);
            g_loggedFailure[part] = true;
        }
        return nullptr;
    }

    game::Light_Client_Init(entity);
    if (part != kSpot) {
        Disable(entity); // sprite only
        HidePart(part, entity);
    }
    return entity;
}

void* Get(Tracked& tracked, Part part, bool create)
{
    Piece& piece = tracked.parts[part];
    if (void* entity = Live(piece)) {
        return entity;
    }
    piece = {0, nullptr};
    if (!create || g_createFailed[part]) {
        return nullptr;
    }

    void* entity = Create(part);
    if (entity) {
        piece = {game::Entity_Common_m_id(entity), entity};
    }
    return entity;
}

void* CreateOverheat()
{
    void* client = *game::g_pGameClient;
    void* entity = client ? game::GameClient_CreateRuntimeEntity(client, kOverheatTemplate, nullptr, true) : nullptr;
    if (!entity) {
        g_overheatCreateFailed = true;
        if (!g_overheatLoggedFailure) {
            g_overheatLoggedFailure = true;
            game::api->Log("couldn't create \"%s\" overheat icon; thermal limit continues without the HUD marker",
                           kOverheatTemplate);
        }
        return nullptr;
    }
    game::Light_Client_Init(entity);
    Disable(entity);
    SetSpriteSize(entity, kOverheatIconSizeM, kOverheatIconSizeM);
    SetSpriteColor(entity, 0);
    return entity;
}

void RemoveOverheat(void* human)
{
    auto found = g_overheatIcons.find(human);
    if (found == g_overheatIcons.end()) {
        return;
    }
    if (void* entity = Live(found->second)) {
        SetSpriteColor(entity, 0);
        game::Entity_Common_m_flags(entity) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
    }
    g_overheatIcons.erase(found);
}

game::Vector3 Normalized(game::Vector3 v)
{
    float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return length < 1e-6f ? game::Vector3{0.0f, 0.0f, 0.0f} : game::Vector3{v.x / length, v.y / length, v.z / length};
}

game::Vector3 Cross(const game::Vector3& a, const game::Vector3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

bool IsZero(const game::Vector3& v)
{
    return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f;
}

game::Vector3 Tilted(const game::Vector3& forward)
{
    float level = std::sqrt(forward.x * forward.x + forward.z * forward.z);
    if (level < 1e-4f) {
        return forward;
    }

    float pitch = std::atan2(forward.y, level) - kTiltDeg * kPi / 180.0f;
    float across = std::cos(pitch) / level;
    return {forward.x * across, std::sin(pitch), forward.z * across};
}

// About -1..1, smooth, with no repeat in sight. phase in cycles; different phases don't move together.
float Wobble(double t, double phase)
{
    constexpr double kTau = 2.0 * 3.14159265358979;
    double sum = std::sin(kTau * (t + phase)) + 0.5 * std::sin(kTau * (2.3 * t + 2.17 * phase + 0.31)) +
                 0.25 * std::sin(kTau * (4.1 * t + 3.41 * phase + 0.73));
    return static_cast<float>(sum / 1.75);
}

// Per trooper, from its id, so troopers don't move in step and a replay moves the same.
double Phase(void* human, double offset)
{
    double phase = game::Entity_Common_m_id(human) * 0.6180339887 + offset;
    return phase - std::floor(phase);
}

// The spot shines along m_forward; UpdateLightParams needs the three axes square to each other.
game::Matrix3 Facing(const game::Vector3& forward)
{
    game::Vector3 f = Normalized(forward);
    game::Vector3 left = Normalized(Cross({0.0f, 1.0f, 0.0f}, f));
    if (IsZero(left)) {
        left = {1.0f, 0.0f, 0.0f}; // straight up or down
    }
    return game::FromAxes(left, Cross(f, left), f);
}

// A sprite's length runs along m_left.
game::Matrix3 Along(const game::Vector3& direction)
{
    game::Vector3 left = Normalized(direction);
    game::Vector3 forward = Normalized(Cross(left, {0.0f, 1.0f, 0.0f}));
    if (IsZero(forward)) {
        forward = {0.0f, 0.0f, 1.0f}; // straight up or down
    }
    return game::FromAxes(left, Cross(forward, left), forward);
}

void WriteParams(void* light, const LightStyle& style, bool shown, float level)
{
    uint32_t rgb = StyleRgb(style);
    float color[3] = {static_cast<float>(rgb & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                      static_cast<float>((rgb >> 16) & 0xFF) / 255.0f};
    int limit =
        static_cast<int>((shown && g_settings.lightShadows ? game::LIGHT_LIMIT_SHADOWS : game::LIGHT_LIMIT_NONE).Get());

    // Both, so the renderer has the values this frame.
    for (const dk2ml::Field<uint8_t>* params : {&game::Light_Client_m_light, &game::Light_Client_m_lightCurrent}) {
        int base = params->Offset();
        float* colors = &dk2ml::At<float>(light, base + game::sLightParams_colors.Offset());
        for (int i = 0; i < kLightColorFloats; ++i) {
            colors[i] = color[i % 3];
        }
        dk2ml::At<float>(light, base + game::sLightParams_colorMultiplier.Offset()) = style.brightness * level;
        dk2ml::At<float>(light, base + game::sLightParams_radiusMeters.Offset()) = style.rangeM;
        dk2ml::At<float>(light, base + game::sLightParams_spotAngleDegrees.Offset()) = style.widthDeg / 2.0f;
        dk2ml::At<int>(light, base + game::sLightParams_limitType.Offset()) = limit;
    }
}

void ShowSpot(void* light, const LightStyle& style, const game::Vector3& from, const game::Vector3& aim, float level)
{
    game::Matrix3 rotation = Facing(aim);
    game::Entity_Common_SetTransform(light, &from, &rotation, game::Entity_Common_m_scale(light));
    WriteParams(light, style, true, level);
    game::Light_Client_m_isLightDisabled(light) = false;
    game::Light_Client_m_dataChanged(light) = true;
}

float Smoothstep(float edge0, float edge1, float x)
{
    float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// 1 within glowAngleDeg of the beam, fading to 0 over kGlowFadeDeg.
float GlowSeen(const LightStyle& style, const game::Vector3& from, const game::Vector3& aim)
{
    if (style.glowAngleDeg >= kGlowAngleRange.max) {
        return 1.0f;
    }
    const game::Vector3& camera = *game::RenderObject2D_s_billboardCameraOrigin;
    game::Vector3 toCamera = Normalized({camera.x - from.x, camera.y - from.y, camera.z - from.z});
    game::Vector3 direction = Normalized(aim);
    float cosine = toCamera.x * direction.x + toCamera.y * direction.y + toCamera.z * direction.z;
    float angle = std::acos(std::clamp(cosine, -1.0f, 1.0f)) * 180.0f / kPi;
    return 1.0f - Smoothstep(style.glowAngleDeg, style.glowAngleDeg + kGlowFadeDeg, angle);
}

// Billboarded. Fades both alpha and color, whichever the blend uses.
void ShowGlow(void* glow, const LightStyle& style, const game::Vector3& from, const game::Vector3& aim, float level)
{
    float seen = std::min(GlowSeen(style, from, aim) * level, 1.0f);
    if (seen <= 0.0f) {
        HidePart(kGlow, glow);
        return;
    }

    game::Matrix3 rotation = Facing({0.0f, 0.0f, 1.0f});
    game::Entity_Common_SetTransform(glow, &from, &rotation, game::Entity_Common_m_scale(glow));
    float size = kGlowSizeM * style.glowSize;
    SetSpriteSize(glow, size, size);
    uint32_t rgb = StyleRgb(style);
    uint32_t color = static_cast<uint32_t>(std::lround(255.0f * seen)) << 24;
    for (int shift = 0; shift < 24; shift += 8) {
        color |= static_cast<uint32_t>(std::lround(static_cast<float>((rgb >> shift) & 0xFF) * seen)) << shift;
    }
    SetSpriteColor(glow, color);
}

// The texture's apex is at u = 0, so the sprite's middle sits half its length out. The far end is kConeOverscan times
// the cone width: the texture's soft edge reaches past it.
void ShowCone(void* cone, const LightStyle& style, const game::Vector3& from, const game::Vector3& aim, float reachM,
              float level)
{
    float length = std::min(style.coneLengthM, reachM);
    if (length < kMinConeM) {
        HidePart(kCone, cone);
        return;
    }

    game::Vector3 direction = Normalized(aim);
    game::Vector3 middle{from.x + direction.x * length / 2, from.y + direction.y * length / 2,
                         from.z + direction.z * length / 2};
    game::Matrix3 rotation = Along(direction);
    game::Entity_Common_SetTransform(cone, &middle, &rotation, game::Entity_Common_m_scale(cone));
    float width = kConeOverscan * 2.0f * length * std::tan(style.widthDeg / 2.0f * kPi / 180.0f);
    SetSpriteSize(cone, length, width);
    uint32_t alpha = static_cast<uint32_t>(std::clamp(kConeAlpha * style.coneStrength * level, 1.0f, 255.0f));
    SetSpriteColor(cone, (alpha << 24) | StyleRgb(style));
}

int DestructorPre(DK2ML_Regs* regs, void*)
{
    void* human = dk2ml::Arg<void*>(regs, 0);
    Lights_Remove(human);
    LightDelay_Forget(human);
    StrobeHeat_Forget(human);
    Engagement_Forget(human);
    Blind_Forget(human);
    return DK2ML_CALL_ORIGINAL;
}

bool CreateSwitchSound(const game::Vector3* position)
{
    if (!g_settings.soundLightSwitch) {
        return true;
    }
    if (posaudio::Play(kSwitchSoundId, position)) {
        return true;
    }
    void* client = *game::g_pGameClient;
    if (!client || !game::SoundEmitter_Client_Init || g_switchSoundFailed) {
        return false;
    }
    if (void* previous = Live(g_switchSound)) {
        game::Entity_Common_m_flags(previous) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
    }
    g_switchSound = {};
    void* entity = game::GameClient_CreateRuntimeEntity(client, kSwitchSoundTemplate, nullptr, true);
    if (!entity) {
        g_switchSoundFailed = true;
        game::api->Log("couldn't create the \"%s\" sound emitter for the light switch; no click until the next mission",
                       kSwitchSoundTemplate);
        return false;
    }
    game::SoundEmitter_Client_Init(entity);
    g_switchSound = {game::Entity_Common_m_id(entity), entity};
    return true;
}

void RecordSwitchEvent(uint32_t sourceId, uint8_t state, uint8_t mode)
{
    if (game::GameCommon_IsReplaying() || g_switchRecording.size() >= kMaxSwitchReplayEvents) {
        return;
    }
    void* client = *game::g_pGameClient;
    if (client) {
        g_switchRecording.push_back({game::GameCommon_m_gameTime(client), sourceId, state, mode});
    }
}

void ApplyReplaySwitchEvent(const SwitchEvent& event, bool playSound)
{
    if (g_switchHaveVisualReplay) {
        if (event.state == kLightOff) {
            g_replayLightStates.erase(event.sourceId);
        } else {
            g_replayLightStates[event.sourceId] = {event.state, event.mode};
        }
    }
    if (!playSound) {
        return;
    }
    game::Vector3 position{};
    const game::Vector3* at = nullptr;
    if (void* human = event.sourceId ? Units_Human(event.sourceId) : nullptr) {
        position = game::Entity_Common_m_origin(human);
        position.y += 1.2f;
        at = &position;
    }
    CreateSwitchSound(at);
}

void SaveSwitchReplay(DK2ML_ReplayWriter* out, void*)
{
    dk2ml::ReplayOut w{game::api, out};
    w.Put<uint16_t>(kSwitchReplayFormat);
    w.Put<uint32_t>(static_cast<uint32_t>(g_switchRecording.size()));
    for (const SwitchEvent& event : g_switchRecording) {
        w.Put<int32_t>(event.timeMs);
        w.Put<uint32_t>(event.sourceId);
        w.Put<uint8_t>(event.state);
        w.Put<uint8_t>(event.mode);
    }
    if (w.Ok()) {
        DebugLog("replay: saving %zu light switch events", g_switchRecording.size());
    }
    g_switchSavedRecording = g_switchRecording;
    g_switchSavedAt = std::chrono::steady_clock::now();
    g_switchSavedValid = true;
    g_switchFallbackUsed = false;
}

void LoadSwitchReplay(const void* data, size_t size, void*)
{
    g_switchHaveReplay = false;
    g_switchHaveVisualReplay = false;
    g_switchReplayData.clear();
    g_switchReplayCursor = {};
    g_replayLightStates.clear();
    if (!data || size == 0) {
        const auto now = std::chrono::steady_clock::now();
        if (g_switchSavedValid && now - g_switchSavedAt <= kSwitchReplayFallbackWindow) {
            g_switchReplayData = g_switchSavedRecording;
            g_switchHaveReplay = true;
            g_switchHaveVisualReplay = true;
            g_switchFallbackUsed = true;
            g_switchSavedAt = now;
            DebugLog("replay: loader had no data; using the just-saved %zu light switch events",
                     g_switchReplayData.size());
            return;
        }
        DebugLog("replay: no usable light switch events in this replay");
        return;
    }
    uint16_t format = 0;
    uint32_t count = 0;
    dk2ml::ByteReader in{data, size};
    if (!in.Get(&format) || (format != 1 && format != kSwitchReplayFormat) || !in.Get(&count) ||
        count > kMaxSwitchReplayEvents || static_cast<size_t>(count) * (format == 1 ? 4 : 10) > size - 6) {
        DebugLog("replay: no usable light switch events in this replay");
        return;
    }
    std::vector<SwitchEvent> events;
    events.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        int32_t timeMs = 0;
        if (!in.Get(&timeMs)) {
            DebugLog("replay: bad light switch replay data; no switch events");
            return;
        }
        if (format == 1) {
            events.push_back({timeMs, 0, kLightOff, 0});
            continue;
        }
        uint32_t sourceId = 0;
        uint8_t state = 0;
        uint8_t mode = 0;
        if (!in.Get(&sourceId) || !in.Get(&state) || !in.Get(&mode) || state > kLightStrobe) {
            DebugLog("replay: bad light switch replay data; no switch events");
            return;
        }
        events.push_back({timeMs, sourceId, state, mode});
    }
    std::stable_sort(events.begin(), events.end(),
                     [](const SwitchEvent& a, const SwitchEvent& b) { return a.timeMs < b.timeMs; });
    g_switchReplayData = std::move(events);
    g_switchHaveReplay = true;
    g_switchHaveVisualReplay = format == kSwitchReplayFormat;
    g_switchSavedValid = false;
    g_switchFallbackUsed = false;
    DebugLog("replay: %zu light switch events%s", g_switchReplayData.size(),
             g_switchHaveVisualReplay ? "" : " (legacy click-only)");
}

} // namespace

bool Lights_Init(const DK2ML_API* api)
{
    return dk2ml::Hook(api, game::Human_Client_DeletingDestructor, DestructorPre);
}

void Lights_Show(void* human, const LightStyle& style, const game::Vector3& from, const game::Vector3& forward,
                 float reachM, bool strobing, bool focused)
{
    if (game::Editing()) {
        return;
    }

    Tracked& tracked = g_lights[human];
    void* client = *game::g_pGameClient;
    int nowMs = client ? game::GameCommon_m_gameTime(client) : 0;
    double t = nowMs / 1000.0;
    game::Vector3 aim = Tilted(forward);
    float level = 1.0f + style.flicker * kFlickerAmount * Wobble(kFlickerHz * t, Phase(human, 0.61));

    if (void* spot = Get(tracked, kSpot, true)) {
        ShowSpot(spot, style, from, aim, level);
        if (!game::GameCommon_IsReplaying()) {
            Blind_AddLight(human, from, aim, style, strobing, focused);
        }
    }
    if (void* glow = Get(tracked, kGlow, style.glow)) {
        if (style.glow) {
            ShowGlow(glow, style, from, aim, level);
        } else {
            HidePart(kGlow, glow);
        }
    }
    if (void* cone = Get(tracked, kCone, style.cone)) {
        if (style.cone) {
            ShowCone(cone, style, from, aim, reachM, level);
        } else {
            HidePart(kCone, cone);
        }
    }
    tracked.shown = true;
}

void Lights_UpdateOverheat(void* human, bool overheated)
{
    if (!human || game::Editing()) {
        return;
    }
    if (!overheated) {
        if (!g_overheatIcons.empty()) {
            RemoveOverheat(human);
        }
        return;
    }
    if (g_overheatCreateFailed) {
        return;
    }

    Piece& piece = g_overheatIcons[human];
    void* entity = Live(piece);
    if (!entity) {
        piece = {};
        entity = CreateOverheat();
        if (!entity) {
            return;
        }
        piece = {game::Entity_Common_m_id(entity), entity};
    }
    const game::Vector3& origin = game::Entity_Common_m_origin(human);
    const game::Vector3& camera = *game::RenderObject2D_s_billboardCameraOrigin;
    game::Vector3 at{origin.x, origin.y + kOverheatIconHeightM, origin.z};
    game::Vector3 toCamera = Normalized({camera.x - at.x, camera.y - at.y, camera.z - at.z});
    if (IsZero(toCamera)) {
        toCamera = {0.0f, 0.0f, 1.0f};
    }
    game::Vector3 right = Normalized(Cross({0.0f, 1.0f, 0.0f}, toCamera));
    if (IsZero(right)) {
        right = {1.0f, 0.0f, 0.0f};
    }
    const game::Vector3 down = Normalized(Cross(right, toCamera));
    game::Matrix3 rotation = game::FromAxes(right, toCamera, down);
    game::Entity_Common_SetTransform(entity, &at, &rotation, game::Entity_Common_m_scale(entity));
    SetSpriteSize(entity, kOverheatIconSizeM, kOverheatIconSizeM);
    SetSpriteColor(entity, 0xFFFFFFFFu);
}

void Lights_Hide(void* human)
{
    if (g_lights.empty()) {
        return;
    }

    auto found = g_lights.find(human);
    if (found == g_lights.end() || !found->second.shown) {
        return;
    }
    for (int part = 0; part < kPartCount; ++part) {
        if (void* entity = Get(found->second, static_cast<Part>(part), false)) {
            HidePart(static_cast<Part>(part), entity);
        }
    }
    found->second.shown = false;
}

// Flagged EF_DELETE_ME; the game deletes them.
void Lights_Remove(void* human)
{
    if (human) {
        g_lightStates.erase(game::Entity_Common_m_id(human));
        RemoveOverheat(human);
    }
    if (g_lights.empty()) {
        return;
    }

    auto found = g_lights.find(human);
    if (found == g_lights.end()) {
        return;
    }
    for (int part = 0; part < kPartCount; ++part) {
        if (void* entity = Live(found->second.parts[part])) {
            HidePart(static_cast<Part>(part), entity);
            game::Entity_Common_m_flags(entity) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
        }
    }
    g_lights.erase(found);
}

void Lights_MissionStart()
{
    for (auto& entry : g_lights) {
        for (Piece& piece : entry.second.parts) {
            if (void* entity = Live(piece)) {
                game::Entity_Common_m_flags(entity) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
            }
        }
    }
    g_lights.clear();
    for (auto& entry : g_overheatIcons) {
        if (void* entity = Live(entry.second)) {
            game::Entity_Common_m_flags(entity) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
        }
    }
    g_overheatIcons.clear();
    g_overheatCreateFailed = false;
    g_overheatLoggedFailure = false;
    if (void* previous = Live(g_switchSound)) {
        game::Entity_Common_m_flags(previous) |= static_cast<uint32_t>(game::EF_DELETE_ME.Get());
    }
    std::fill(std::begin(g_createFailed), std::end(g_createFailed), false);
    g_switchSound = {};
    g_switchSoundFailed = false;
    g_lightStates.clear();
    g_switchRecording.clear();
    g_switchReplayCursor = {};
    g_replayLightStates.clear();
}

// The light's logical state: off, steady on, or strobe active. A change records one replay event and plays one
// click; strobe flashes do not.
void Lights_NotifyActive(void* human, bool active, bool strobing, int mode)
{
    if (!human) {
        return;
    }
    const uint32_t id = game::Entity_Common_m_id(human);
    const uint8_t next = active ? (strobing ? kLightStrobe : kLightSteady) : kLightOff;
    if (next == kLightOff && g_lightStates.empty()) {
        return;
    }
    auto found = g_lightStates.find(id);
    const uint8_t previous = found != g_lightStates.end() ? found->second : kLightOff;
    if (previous == next) {
        return;
    }
    if (next == kLightOff) {
        if (found != g_lightStates.end()) {
            g_lightStates.erase(found);
        }
    } else if (found != g_lightStates.end()) {
        found->second = next;
    } else {
        g_lightStates.emplace(id, next);
    }
    if (game::GameCommon_IsReplaying()) {
        return;
    }
    RecordSwitchEvent(id, next, next == kLightSteady ? 0 : static_cast<uint8_t>(mode));
    game::Vector3 position = game::Entity_Common_m_origin(human);
    position.y += 1.2f;
    CreateSwitchSound(&position);
}

bool Lights_ReplayState(uint32_t id, uint8_t* state, uint8_t* mode)
{
    if (!g_switchHaveVisualReplay) {
        return false;
    }
    auto found = g_replayLightStates.find(id);
    if (found == g_replayLightStates.end()) {
        if (state) {
            *state = kLightOff;
        }
        if (mode) {
            *mode = 0;
        }
    } else {
        if (state) {
            *state = found->second.state;
        }
        if (mode) {
            *mode = found->second.mode;
        }
    }
    return true;
}

void Lights_AudioReplayTick()
{
    if (g_switchFallbackUsed && g_switchSavedValid && game::GameCommon_IsReplaying()) {
        g_switchSavedAt = std::chrono::steady_clock::now();
    }
    if (!game::GameCommon_IsReplaying() || !g_switchHaveReplay || g_switchReplayData.empty()) {
        return;
    }
    void* client = *game::g_pGameClient;
    if (!client) {
        return;
    }
    const int now = game::GameCommon_m_gameTime(client);
    const std::vector<SwitchEvent>& events = g_switchReplayData;
    SwitchReplayCursor& cursor = g_switchReplayCursor;
    auto skipTo = [&](int timeMs) {
        g_replayLightStates.clear();
        cursor.next = 0;
        while (cursor.next < events.size() && events[cursor.next].timeMs <= timeMs) {
            ApplyReplaySwitchEvent(events[cursor.next], false);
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
        ApplyReplaySwitchEvent(events[cursor.next], true);
        ++cursor.next;
    }
    cursor.lastTimeMs = now;
}

bool Lights_AddReplayData(const DK2ML_API* api)
{
    return dk2ml::AddReplayData(api, kSwitchReplayKey, SaveSwitchReplay, LoadSwitchReplay);
}
