// Light blinding: an enemy looking into a trooper's tactical light, with the beam running across its eyes, gets the
// game's own stun state (Human_Server::CmdStun, the one a flashbang's StunEffect applies).
// A steady light dazzles once per exposure (the enemy then squints and turns away); the Engagement behavior's Strobe
// keeps re-dazzling, so a strobing light holds the enemy stunned while it shines on the eyes.
// Client frame only: Lights_Show records active lights via Blind_AddLight, then Blind_FlushFrame processes them once
// per frame; the enemy is found in Human_Client_typeList and its server human by entity id. Voice lines live in
// BlindVoice.cpp, surrender in BlindSurrender.cpp, the back alert in BlindAlertBack.cpp and the disabled panic fire in
// BlindPanic.cpp.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <random>
#include <unordered_map>

#include "BlindGame.h"
#include "BlindInternal.h"
#include "BlindRetreat.h"
#include "Lasers.h"
#include "game/Game.h"

std::unordered_map<uint32_t, Exposed> g_exposed; // by enemy entity id, client game time

namespace {

std::mt19937 g_rng{std::random_device{}()};
int g_glanceWindowMs = 0; // start of the current glance budget window
int g_glanceUsed = 0;     // glances applied in this window
constexpr float kEyeConeScale = 0.6f;
constexpr float kDirectPinPct = 50.0f;
constexpr int kMaxBlindLights = 32;
constexpr int kStrobeContinuityGapMs = 500; // covers the 250 ms off half of a 2 Hz strobe with frame margin
constexpr float kRealisticDayIndoorMul = 0.6f;
constexpr float kRealisticDayOutdoorMul = 0.5f;
constexpr float kRealisticDayOutdoorFullM = 1.8f;
constexpr float kRealisticHotspotMinM = 0.05f;
constexpr float kFocusCandelaMul = 1.4f;
constexpr int kDarkAdaptGapMs = 4000;
constexpr float kDarkAdaptBonusMul = 1.15f;
constexpr float kAfterimageRangeM = 2.0f;
constexpr int kAfterimageMs = 250;
constexpr float kGazeEdgeMul = 0.9f;
constexpr float kGazeSwing = 0.15f;
constexpr float kCrossfireSpreadStart = 0.05f;
constexpr float kCrossfireSpreadRange = 0.35f;
constexpr float kCrossfireBonus = 0.25f;
constexpr float kRoofCacheMoveM = 0.35f;

struct BlindLightSource {
    uint32_t trooperId = 0;
    game::Vector3 from{};
    game::Vector3 direction{};
    float rangeM = 0.0f;
    float halfWidthCos = 0.0f;
    float eyeHalfWidthCos = 0.0f;
    float colorFactor = 1.0f;
    bool strobing = false;
    bool focused = false;
};
BlindLightSource g_frameLights[kMaxBlindLights];
int g_frameLightCount = 0;

// Counts the lights dazzling the same human in this frame; the array is fixed and tiny (no allocation).
// At most 4 sources are kept: an extra source replaces the oldest slot.
int RecordLightHit(Exposed& exposed, uint32_t trooperId, int now)
{
    int slot = -1;
    int oldest = 0;
    for (int i = 0; i < static_cast<int>(std::size(exposed.lights)); ++i) {
        Exposed::LightHit& hit = exposed.lights[i];
        if (hit.trooperId == trooperId) {
            hit.ms = now;
            slot = i;
        }
        if (hit.trooperId == 0 || now < hit.ms || now - hit.ms > 2) {
            if (slot < 0) {
                slot = i;
            }
        } else if (hit.ms < exposed.lights[oldest].ms) {
            oldest = i;
        }
    }
    if (slot < 0) {
        // All slots are fresh: replace the oldest source.
        slot = oldest;
    }
    exposed.lights[slot] = {trooperId, now};
    int active = 0;
    for (const Exposed::LightHit& hit : exposed.lights) {
        if (hit.trooperId != 0 && now >= hit.ms && now - hit.ms <= 2) {
            ++active;
        }
    }
    return active;
}

float GlanceFactor()
{
    return std::clamp(g_settings.blindGlancePct, 0.0f, 100.0f) / 100.0f;
}

// Shorter with distance: full within blindFalloffNearM, down to blindFalloffFarPct at the light's range edge.
float DistanceFalloff(float distance, float range)
{
    const float nearM = g_settings.blindFalloffNearM;
    const float far = std::clamp(g_settings.blindFalloffFarPct, 0.0f, 100.0f) / 100.0f;
    if (distance <= nearM || range <= nearM) {
        return 1.0f;
    }
    float t = std::min((distance - nearM) / (range - nearM), 1.0f);
    return 1.0f - t * (1.0f - far);
}

float RealisticColorFactor(const LightStyle& style)
{
    int g = style.green;
    int b = style.blue;
    if (style.color >= 0 && style.color < kCustomColor) {
        g = kColorPresets[style.color].green;
        b = kColorPresets[style.color].blue;
    }
    const float gf = static_cast<float>(std::clamp(g, 0, 255)) / 255.0f;
    const float bf = static_cast<float>(std::clamp(b, 0, 255)) / 255.0f;
    return (0.85f + 0.09f * gf + 0.14f * bf) / 1.08f;
}

float GazeFactor(float cosine, float faceCos)
{
    const float span = std::max(1.0f - faceCos, 1e-4f);
    const float t = std::clamp((cosine - faceCos) / span, 0.0f, 1.0f);
    return kGazeEdgeMul + kGazeSwing * t;
}

bool IsType(void* human, const dk2ml::Enum& type)
{
    void* tmpl = game::Entity_Common_m_pTemplate(human);
    return tmpl && game::Human_Template_type(tmpl) == type.Get();
}

// Horizontal cosine between the enemy's aim (m_aimDirection, or body forward when flat) and the light direction.
float FaceCosine(void* enemy, float toLightX, float toLightZ)
{
    const game::Vector3& aim = game::Human_Client_m_aimDirection(enemy);
    float x = aim.x;
    float z = aim.z;
    if (x * x + z * z < 1e-6f) {
        const game::Vector3& forward = game::Entity_Common_m_forward(enemy);
        x = forward.x;
        z = forward.z;
    }
    float faceLength = std::sqrt(x * x + z * z);
    float toLength = std::sqrt(toLightX * toLightX + toLightZ * toLightZ);
    if (faceLength < 1e-4f || toLength < 1e-4f) {
        return -2.0f;
    }
    return (x * toLightX + z * toLightZ) / (faceLength * toLength);
}

} // namespace

std::mt19937& BlindRng()
{
    return g_rng;
}

bool BlindRollChance(float percent)
{
    return percent > 0.0f && static_cast<int>(BlindRng()() % 100) < static_cast<int>(percent);
}

bool BlindInCooldown(int now, int lastMs, int cooldownMs)
{
    return now >= lastMs && now - lastMs < cooldownMs;
}

void Blind_Forget(void* human)
{
    if (human) {
        const uint32_t id = game::Entity_Common_m_id(human);
        g_exposed.erase(id);
        Blind_RetreatForget(id);
    }
}

void Blind_MissionStart()
{
    g_exposed.clear();
    g_frameLightCount = 0;
    g_glanceWindowMs = 0;
    g_glanceUsed = 0;
    Blind_RetreatMissionStart();
    BlindVoice_MissionStart();
}

void Blind_LogStatus()
{
    if (!BlindGame::CanStun()) {
        game::api->Log("blind: off (server names missing: see the missing names above)");
        return;
    }
    const float stackPct = std::clamp(g_settings.blindStackPct, 0.0f, 100.0f);
    const char* realistic = "off";
    if (g_settings.blindAlgorithm == kBlindRealistic) {
        realistic = BlindGame::CanCheckRoof() ? "on (day/night + roof)"
                                              : "on (roof lookup missing: standard fallback)";
    }
    DebugLog("blind: ready (Light blinds %.2f s; eye hit full, strobe light in view %.0f%% as a glance; steady light "
                   "dazzles once per exposure, strobe keeps re-dazzling%s; back alert %s; teammates %s%s; extra light "
                   "+%.0f%%; realistic %s)",
                   g_settings.blindS, GlanceFactor() * 100.0f,
                   BlindGame::GetEyePos ? "" : ", no GetEyePos: eye height estimated",
                   BlindGame::CanAlertBack() ? "ready" : "unavailable",
                   g_settings.blindTeammates ? "blinded" : "not blinded",
                   g_settings.blindTeammates && g_settings.blindGoggles ? " (wear goggles)" : "", stackPct, realistic);
}

void Blind_AddLight(void* human, const game::Vector3& from, const game::Vector3& aim, const LightStyle& style,
                    bool strobing, bool focused)
{
    if (!human || game::Entity_Common_m_health(human) <= 0) {
        return;
    }
    const int stunMs = static_cast<int>(g_settings.blindS * 1000.0f);
    if (stunMs <= kMinStunMs || !BlindGame::CanStun()) {
        return;
    }
    const float aimLength = std::sqrt(aim.x * aim.x + aim.y * aim.y + aim.z * aim.z);
    if (aimLength < 1e-4f) {
        return;
    }
    const uint32_t trooperId = game::Entity_Common_m_id(human);
    int slot = -1;
    for (int i = 0; i < g_frameLightCount; ++i) {
        if (g_frameLights[i].trooperId == trooperId) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (g_frameLightCount >= kMaxBlindLights) {
            return;
        }
        slot = g_frameLightCount++;
    }
    BlindLightSource& light = g_frameLights[slot];
    light.trooperId = trooperId;
    light.from = from;
    light.direction = {aim.x / aimLength, aim.y / aimLength, aim.z / aimLength};
    light.rangeM = style.rangeM;
    const float halfWidthDeg = std::clamp(style.widthDeg, 1.0f, 179.0f) * 0.5f;
    light.halfWidthCos = std::cos(halfWidthDeg * kPi / 180.0f);
    light.eyeHalfWidthCos = std::cos(halfWidthDeg * kEyeConeScale * kPi / 180.0f);
    light.colorFactor = RealisticColorFactor(style);
    light.strobing = strobing;
    light.focused = focused;
}

void Blind_FlushFrame()
{
    BlindLightSource lights[kMaxBlindLights];
    const int lightCount = std::min(g_frameLightCount, kMaxBlindLights);
    for (int i = 0; i < lightCount; ++i) {
        lights[i] = g_frameLights[i];
    }
    g_frameLightCount = 0;
    if (lightCount == 0 || !game::MissionRunning()) {
        return;
    }
    const int stunMs = static_cast<int>(g_settings.blindS * 1000.0f);
    if (stunMs <= kMinStunMs || !BlindGame::CanStun()) {
        return;
    }
    void* server = *BlindGame::g_pGameServer;
    void* client = *game::g_pGameClient;
    if (!server || !client || game::Editing()) {
        return;
    }

    const int now = game::GameCommon_m_gameTime(client);
    const bool* night = game::NightFlag();
    const bool realisticEnabled =
        g_settings.blindAlgorithm == kBlindRealistic && night && BlindGame::CanCheckRoof();
    const bool realisticDay = realisticEnabled && !*night;
    const int glanceMs = static_cast<int>(stunMs * GlanceFactor());
    const float faceCos = std::cos(std::clamp(g_settings.blindFaceConeDeg, 1.0f, 180.0f) * kPi / 180.0f);
    const float eyeHeightM = std::clamp(g_settings.blindEyeHeightM, 0.0f, 5.0f);
    const float bodyHeightM = std::clamp(g_settings.blindBodyHeightM, 0.0f, 5.0f);
    const float eyeRadiusM = std::clamp(g_settings.blindEyeRadiusM, 0.0f, 5.0f);
    const float prefilterMarginM = 5.0f + eyeRadiusM;
    const uint32_t visionBlock = static_cast<uint32_t>(game::COL_VISION_BLOCK.Get());

    const int glanceWindowMs = static_cast<int>(std::clamp(g_settings.blindGlanceWindowS, 0.0f, 10.0f) * 1000.0f);
    if (now < g_glanceWindowMs || now - g_glanceWindowMs >= glanceWindowMs) {
        g_glanceWindowMs = now;
        g_glanceUsed = 0;
    }
    const int exposureGapMs = static_cast<int>(std::clamp(g_settings.blindSteadyGapS, 0.0f, 10.0f) * 1000.0f);
    const int minIntervalMs = static_cast<int>(std::clamp(g_settings.blindMinIntervalS, 0.0f, 10.0f) * 1000.0f);
    const int losRecheckMs = std::clamp(exposureGapMs / 2, 20, 150);
    const float stackPct = std::clamp(g_settings.blindStackPct, 0.0f, 100.0f);
    const int adaptAfterMs = static_cast<int>(
        std::clamp(g_settings.blindAdaptAfterS, kAdaptAfterRange.min, kAdaptAfterRange.max) * 1000.0f);
    const int adaptWindowMs = static_cast<int>(
        std::clamp(g_settings.blindAdaptWindowS, kAdaptWindowRange.min, kAdaptWindowRange.max) * 1000.0f);
    const bool adaptEnabled = adaptAfterMs > 0 && adaptWindowMs > 0;

    struct TargetHit {
        int lightIndex;
        int appliedMs;
        float distance;
        float lateral2;
        float faceCosine;
        bool glance;
    };

    game::EachHuman([&](void* enemy) {
        const bool isEnemy = IsType(enemy, game::HUMAN_BADGUY);
        const bool isFriend = IsType(enemy, game::HUMAN_GOODGUY);
        if (!isEnemy && !isFriend) {
            return true;
        }
        const uint32_t id = game::Entity_Common_m_id(enemy);
        if (game::Entity_Common_m_health(enemy) <= 0) {
            g_exposed.erase(id);
            return true;
        }
        if (game::Human_Client_m_isSurrendered(enemy)) {
            return true;
        }
        if (isFriend && !g_settings.blindTeammates) {
            return true;
        }

        const game::Vector3& origin = game::Entity_Common_m_origin(enemy);
        bool mayBeHit = false;
        for (int i = 0; i < lightCount; ++i) {
            const BlindLightSource& light = lights[i];
            if (light.trooperId == id) {
                continue;
            }
            game::Vector3 toOrigin{origin.x - light.from.x, origin.y - light.from.y, origin.z - light.from.z};
            const float along = toOrigin.x * light.direction.x + toOrigin.y * light.direction.y +
                                toOrigin.z * light.direction.z;
            const float distSq = toOrigin.x * toOrigin.x + toOrigin.y * toOrigin.y + toOrigin.z * toOrigin.z;
            const float prefRange = light.rangeM + prefilterMarginM;
            if (along >= -prefilterMarginM && distSq <= prefRange * prefRange) {
                mayBeHit = true;
                break;
            }
        }
        if (!mayBeHit) {
            return true;
        }

        game::Vector3 eye{origin.x, origin.y + eyeHeightM, origin.z};
        game::Vector3 look{};
        if (BlindGame::GetEyePos) {
            BlindGame::GetEyePos(enemy, &eye, &look);
        }

        TargetHit hits[kMaxBlindLights];
        int hitCount = 0;
        for (int i = 0; i < lightCount; ++i) {
            const BlindLightSource& light = lights[i];
            if (light.trooperId == id) {
                continue;
            }
            game::Vector3 toEye{eye.x - light.from.x, eye.y - light.from.y, eye.z - light.from.z};
            const float along = toEye.x * light.direction.x + toEye.y * light.direction.y + toEye.z * light.direction.z;
            const float distSq = toEye.x * toEye.x + toEye.y * toEye.y + toEye.z * toEye.z;
            if (along <= 0.0f) {
                continue;
            }
            const float distance = std::sqrt(distSq);
            if (distance > light.rangeM) {
                continue;
            }
            const float lateral2 = distSq - along * along;
            const bool eyeInCone = along / distance >= light.eyeHalfWidthCos;
            const bool eyeHit = eyeInCone || lateral2 <= eyeRadiusM * eyeRadiusM;
            const float faceCosine = FaceCosine(enemy, light.from.x - eye.x, light.from.z - eye.z);
            if (faceCosine < faceCos) {
                if (isEnemy && g_settings.blindBackAlert) {
                    Blind_AlertBack(server, light.trooperId, enemy, light.from, light.direction, light.halfWidthCos,
                                    light.rangeM, eyeHit, now);
                }
                continue;
            }
            bool glance = false;
            if (!eyeHit) {
                if (!light.strobing || glanceMs <= kMinStunMs) {
                    continue;
                }
                game::Vector3 toChest{origin.x - light.from.x, origin.y + bodyHeightM - light.from.y,
                                      origin.z - light.from.z};
                const float chestLength =
                    std::sqrt(toChest.x * toChest.x + toChest.y * toChest.y + toChest.z * toChest.z);
                if (chestLength < 1e-3f ||
                    (toChest.x * light.direction.x + toChest.y * light.direction.y + toChest.z * light.direction.z) /
                            chestLength <
                        light.halfWidthCos) {
                    continue;
                }
                glance = true;
            }
            hits[hitCount++] = {i, 0, distance, lateral2, faceCosine, glance};
        }
        if (hitCount == 0) {
            return true;
        }

        Exposed& exposed = g_exposed[id];
        const bool timeRewind = now < exposed.lastLitMs;
        const bool newExposure = timeRewind || now - exposed.lastLitMs > exposureGapMs;
        if (timeRewind) {
            exposed.continuousSinceMs = now;
            exposed.lastStrobeMs = -1000000;
            exposed.lastStunEndMs = -1000000;
            exposed.adaptUntilMs = -1000000;
        }
        const bool useCachedLos =
            !newExposure && now >= exposed.lastLosCheckMs && now - exposed.lastLosCheckMs < losRecheckMs;
        if (!useCachedLos) {
            int kept = 0;
            for (int i = 0; i < hitCount; ++i) {
                const TargetHit& hit = hits[i];
                const BlindLightSource& light = lights[hit.lightIndex];
                game::Vector3 toEyeDir{(eye.x - light.from.x) / hit.distance, (eye.y - light.from.y) / hit.distance,
                                       (eye.z - light.from.z) / hit.distance};
                if (game::GameCommon_HasClearSight(&light.from, &toEyeDir, kLosFovDeg, enemy, visionBlock)) {
                    hits[kept++] = hit;
                }
            }
            hitCount = kept;
            if (hitCount == 0) {
                return true;
            }
            exposed.lastLosCheckMs = now;
        }

        int roofState = -1; // -1 unchecked, 0 outdoors, 1 under roof
        bool roofFresh = false;
        auto underRoofNow = [&]() {
            if (roofState >= 0) {
                return roofState == 1;
            }
            if (exposed.roofKnown) {
                const float dx = eye.x - exposed.roofX;
                const float dz = eye.z - exposed.roofZ;
                if (dx * dx + dz * dz <= kRoofCacheMoveM * kRoofCacheMoveM) {
                    roofState = exposed.underRoof ? 1 : 0;
                    return roofState == 1;
                }
            }
            roofState = BlindGame::Roof_IsPointUnderAnyRoof(&eye, true) ? 1 : 0;
            roofFresh = true;
            return roofState == 1;
        };
        bool underRoof = false;
        if (realisticDay) {
            underRoof = underRoofNow();
            if (roofFresh) {
                exposed.roofX = eye.x;
                exposed.roofZ = eye.z;
                exposed.underRoof = underRoof;
                exposed.roofKnown = true;
            }
        }
        const bool inDark = !realisticDay || underRoof;
        const float darkMul = realisticEnabled && newExposure && inDark &&
                                      (timeRewind || now - exposed.lastLitMs >= kDarkAdaptGapMs)
                                  ? kDarkAdaptBonusMul
                                  : 1.0f;

        float outdoorDayFactor = 0.0f;
        if (realisticDay && !underRoof) {
            const float hotspot = std::max(eyeRadiusM, kRealisticHotspotMinM);
            const float hotspot2 = hotspot * hotspot;
            float sum = 0.0f;
            for (int i = 0; i < hitCount; ++i) {
                const TargetHit& hit = hits[i];
                if (hit.glance) {
                    continue;
                }
                const BlindLightSource& light = lights[hit.lightIndex];
                const float ratio = kRealisticDayOutdoorFullM / std::max(hit.distance, 0.01f);
                const float center = 1.0f / (1.0f + std::max(hit.lateral2, 0.0f) / hotspot2);
                float contribution =
                    ratio * ratio * center * light.colorFactor * GazeFactor(hit.faceCosine, faceCos);
                if (light.focused) {
                    contribution *= kFocusCandelaMul;
                }
                sum = std::min(1.0f, sum + contribution);
            }
            outdoorDayFactor = kRealisticDayOutdoorMul * sum * sum;
        }

        int validHits = 0;
        for (int i = 0; i < hitCount; ++i) {
            TargetHit hit = hits[i];
            const BlindLightSource& light = lights[hit.lightIndex];
            if (realisticDay && !underRoof && hit.glance) {
                continue;
            }
            const float baseMs = (hit.glance ? glanceMs : stunMs) * DistanceFalloff(hit.distance, light.rangeM);
            int appliedMs;
            if (realisticEnabled) {
                float mult;
                if (realisticDay) {
                    if (underRoof) {
                        mult = kRealisticDayIndoorMul * light.colorFactor * GazeFactor(hit.faceCosine, faceCos) * darkMul;
                    } else {
                        mult = outdoorDayFactor;
                    }
                } else {
                    mult = light.colorFactor * GazeFactor(hit.faceCosine, faceCos) * darkMul;
                }
                appliedMs = static_cast<int>(baseMs * mult);
                if (appliedMs <= kMinStunMs) {
                    continue;
                }
                if (newExposure && !hit.glance && hit.distance <= kAfterimageRangeM) {
                    appliedMs += kAfterimageMs;
                }
            } else {
                appliedMs = static_cast<int>(baseMs);
                if (appliedMs <= kMinStunMs) {
                    appliedMs = kMinStunMs + 1;
                }
            }
            if (isFriend && g_settings.blindGoggles) {
                if (hit.glance) {
                    continue;
                }
                appliedMs = std::max(appliedMs / 2, kMinStunMs + 1);
            }
            hit.appliedMs = appliedMs;
            hits[validHits++] = hit;
        }
        hitCount = validHits;
        if (hitCount == 0) {
            return true;
        }

        bool anyDirect = false;
        bool anyStrobe = false;
        for (int i = 0; i < hitCount; ++i) {
            if (!hits[i].glance) {
                anyDirect = true;
            }
            if (lights[hits[i].lightIndex].strobing) {
                anyStrobe = true;
            }
        }
        const bool glance = !anyDirect;
        if (glance && g_settings.blindGlanceMax > 0 && g_glanceUsed >= g_settings.blindGlanceMax) {
            return true;
        }
        int best = 0;
        for (int i = 1; i < hitCount; ++i) {
            const bool betterType = !hits[i].glance && hits[best].glance;
            if (betterType || (hits[i].glance == hits[best].glance && hits[i].appliedMs > hits[best].appliedMs)) {
                best = i;
            }
        }

        float crossfireMul = 1.0f;
        if (stackPct > 0.0f && hitCount >= 2) {
            float sumX = 0.0f;
            float sumZ = 0.0f;
            int directions = 0;
            for (int i = 0; i < hitCount; ++i) {
                const BlindLightSource& light = lights[hits[i].lightIndex];
                const float dx = light.from.x - eye.x;
                const float dz = light.from.z - eye.z;
                const float length = std::sqrt(dx * dx + dz * dz);
                if (length < 1e-3f) {
                    continue;
                }
                sumX += dx / length;
                sumZ += dz / length;
                ++directions;
            }
            if (directions >= 2) {
                const float spread =
                    1.0f - std::min(1.0f, std::sqrt(sumX * sumX + sumZ * sumZ) / static_cast<float>(directions));
                const float t = std::clamp((spread - kCrossfireSpreadStart) / kCrossfireSpreadRange, 0.0f, 1.0f);
                crossfireMul = 1.0f + kCrossfireBonus * t;
            }
        }

        int activeLights = 0;
        for (int i = 0; i < hitCount; ++i) {
            activeLights = RecordLightHit(exposed, lights[hits[i].lightIndex].trooperId, now);
        }
        const float baseStack = std::clamp(1.0f + static_cast<float>(activeLights - 1) * stackPct / 100.0f, 1.0f, 3.0f);
        const float stackMul =
            realisticDay && !underRoof ? crossfireMul : std::min(3.0f, baseStack * crossfireMul);
        const int boostedMs = static_cast<int>(hits[best].appliedMs * stackMul);
        const int appliedRefreshMs = std::max(boostedMs / 2, minIntervalMs);
        const bool inRefresh = anyStrobe && now >= exposed.lastStunMs && now - exposed.lastStunMs < appliedRefreshMs;
        const bool adapted = !anyStrobe && !newExposure;
        if (anyStrobe) {
            if (timeRewind || exposed.continuousSinceMs < 0 || exposed.lastStrobeMs < 0 ||
                now < exposed.lastStrobeMs || now - exposed.lastStrobeMs > kStrobeContinuityGapMs) {
                exposed.continuousSinceMs = now;
            }
            exposed.lastStrobeMs = now;
        } else if (newExposure || exposed.continuousSinceMs < 0) {
            exposed.continuousSinceMs = now;
        }
        if (!adaptEnabled && exposed.adaptUntilMs != -1000000) {
            exposed.adaptUntilMs = -1000000;
        }
        if (adaptEnabled && exposed.adaptUntilMs != -1000000) {
            if (now < exposed.adaptUntilMs) {
                exposed.lastLitMs = now;
                return true;
            }
            exposed.adaptUntilMs = -1000000;
            exposed.continuousSinceMs = now;
        }
        if (inRefresh || adapted) {
            exposed.lastLitMs = now;
            return true;
        }
        if (adaptEnabled && anyStrobe && exposed.continuousSinceMs >= 0 &&
            now >= exposed.continuousSinceMs && now - exposed.continuousSinceMs >= adaptAfterMs) {
            const int continuousMs = now - exposed.continuousSinceMs;
            exposed.adaptUntilMs = std::max(now, exposed.lastStunEndMs) + adaptWindowMs;
            exposed.continuousSinceMs = now;
            exposed.lastLitMs = now;
            void* serverHuman = BlindGame::GetEntityHuman(server, id);
            if (isEnemy && serverHuman) {
                const int remainingStunMs = std::max(exposed.lastStunEndMs - now, 0);
                Blind_RetreatAfterDazzle(serverHuman, id, true, remainingStunMs, now);
            }
            DebugLog("blind: %u adapted after %.2f s continuous strobe; recovery %.2f s", id, continuousMs / 1000.0f,
                     (exposed.adaptUntilMs - std::max(now, exposed.lastStunEndMs)) / 1000.0f);
            return true;
        }
        exposed.lastLitMs = now;

        void* serverHuman = BlindGame::GetEntityHuman(server, id);
        if (!serverHuman) {
            return true;
        }
        const BlindLightSource& source = lights[hits[best].lightIndex];
        bool dropWeapon = false;
        bool shouted = false;
        if (newExposure) {
            const bool alreadyStunned = now < exposed.lastStunEndMs;
            if (isEnemy && !alreadyStunned && g_settings.blindDropWeapon) {
                // Every hit passed the clear-sight check above, so only the flashing trooper whose light actually
                // reaches this enemy can give the command, starting with the closest one.
                bool tried[kMaxBlindLights] = {};
                for (;;) {
                    int candidate = -1;
                    for (int i = 0; i < hitCount; ++i) {
                        if (!tried[i] && (candidate < 0 || hits[i].distance < hits[candidate].distance)) {
                            candidate = i;
                        }
                    }
                    if (candidate < 0) {
                        break;
                    }
                    tried[candidate] = true;
                    const BlindLightSource& light = lights[hits[candidate].lightIndex];
                    if (Blind_DropWeaponCommand(exposed, light.trooperId, hits[candidate].distance, now)) {
                        dropWeapon = true;
                        break;
                    }
                }
            }
            if (!dropWeapon) {
                shouted = BlindRollChance(g_settings.blindShout) &&
                          Blind_PlayVoice(BlindVoicePool::Cries, exposed, now, id);
            }
        }
        if (newExposure) {
            exposed.pinThisExposure = !isEnemy || (!glance && BlindRollChance(kDirectPinPct));
        }
        BlindGame::CmdStun(serverHuman, boostedMs);
        exposed.lastStunEndMs = now + boostedMs;
        bool retreating = false;
        if (isEnemy) {
            Blind_SurrenderAfterDazzle(enemy, serverHuman, id, newExposure, dropWeapon);
            retreating = Blind_RetreatAfterDazzle(serverHuman, id, newExposure, boostedMs, now);
        }
        if (BlindGame::CmdPinned && exposed.pinThisExposure && !retreating) {
            BlindGame::CmdPinned(serverHuman);
        }
        exposed.lastStunMs = now;
        if (glance) {
            ++g_glanceUsed;
        }
        if (activeLights > 1 && (now < exposed.lastStackLogMs || now - exposed.lastStackLogMs > exposureGapMs)) {
            DebugLog("blind: %u hit by %d lights, stunned %.2f s (x%.2f)", id, activeLights,
                           boostedMs / 1000.0f, stackMul);
            exposed.lastStackLogMs = now;
        }
        if (newExposure) {
            const char* cover = roofState == 1 ? ", day indoor" : roofState == 0 ? ", day outdoor" : "";
            const char* voice = dropWeapon ? ", drop weapon" : shouted ? ", shouted" : "";
            DebugLog("blind: trooper %u stunned %s %u for %.2f s (%.1f m, %s; eye offset %.2f m, %s%s%s%s; %d lights "
                     "x%.2f)",
                     source.trooperId, isEnemy ? "enemy" : "teammate", id, boostedMs / 1000.0f, hits[best].distance,
                     source.strobing ? "strobe" : "steady", std::sqrt(std::max(hits[best].lateral2, 0.0f)),
                     glance ? "glance" : "eye", voice, BlindGame::CmdPinned && exposed.pinThisExposure ? ", pinned" : "",
                     cover, activeLights, stackMul);
        }
        return true;
    });
}
