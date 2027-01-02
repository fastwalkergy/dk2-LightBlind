#pragma once

#include <cstdint>

#include "gameplay/blind/util/LightHitTracker.h"

namespace blind::model {

constexpr int kMaxBlindLights = 32;
constexpr int kMinStunMs = 150;
constexpr int kHvtMinStunMs = 50;
constexpr float kLosFovDeg = 120.0f;

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct BlindLightSource {
    uint32_t trooperId = 0;
    Vec3 from{};
    Vec3 direction{};
    float rangeM = 0.0f;
    float halfWidthCos = 0.0f;
    float eyeHalfWidthCos = 0.0f;
    float colorFactor = 1.0f;
    bool strobing = false;
    bool focused = false;
};

struct TargetHit {
    int lightIndex = 0;
    int appliedMs = 0;
    float distance = 0.0f;
    float lateral2 = 0.0f;
    float faceCosine = 0.0f;
    bool glance = false;
};

struct BlindParams {
    int stunMs = 1500;
    int glanceMs = 750;
    int glanceMax = 2;
    int glanceWindowMs = 300;
    int exposureGapMs = 500;
    int minIntervalMs = 200;
    int losRecheckMs = 150;
    int adaptAfterMs = 4000;
    int adaptWindowMs = 1000;
    bool adaptEnabled = true;
    float stackPct = 50.0f;
    float faceCos = 0.5f;
    float eyeHeightM = 1.8f;
    float bodyHeightM = 1.0f;
    float eyeRadiusM = 0.3f;
    float prefilterMarginM = 5.3f;
    float falloffNearM = 2.0f;
    float falloffFar = 0.4f;
    bool realisticEnabled = false;
    bool realisticDay = false;
    bool blindTeammates = false;
    bool blindGoggles = true;
    bool blindBackAlert = true;
    bool blindDropWeapon = true;
    bool blindShoutEnabled = true;
    bool blindShoutChanceConfigured = true;
    float blindShoutPct = 25.0f;
    float blindBackShoutPct = 45.0f;
    float surrenderPct = 4.0f;
    float retreatPct = 20.0f;
    float retreatS = 2.0f;
};

struct ExposureTimers {
    int lastLitMs = -1000000;
    int lastLosCheckMs = -1000000;
    int lastStunMs = -1000000;
    int lastStunEndMs = -1000000;
};

struct StrobeAdaptState {
    int continuousSinceMs = -1000000;
    int lastStrobeMs = -1000000;
    int adaptUntilMs = -1000000;
};

struct RoofCache {
    float x = 0.0f;
    float z = 0.0f;
    bool known = false;
    bool underRoof = false;
};

struct CaptureState {
    bool pinThisExposure = false;
    int lastStackLogMs = -1000000;
    bool debugLoggedRefresh = false;
    int debugLastSkipLogMs = -1000000;
};

struct VoiceState {
    int lastVoiceMs = -1000000;
};

enum class BlindPhase {
    Idle,
    Exposed,
    Strobing,
    Adapting,
    Recovering,
};

struct BlindTargetState {
    BlindPhase phase = BlindPhase::Idle;
    ExposureTimers timers;
    StrobeAdaptState strobe;
    util::LightHit lights[util::kLightHitSlots];
    RoofCache roof;
    CaptureState capture;
    VoiceState voice;
    int lastBackMs = -1000000;
};

struct BackAlertRequest {
    uint32_t trooperId = 0;
    void* enemy = nullptr;
    Vec3 from{};
    Vec3 direction{};
    float halfWidthCos = 0.0f;
    float rangeM = 0.0f;
    bool eyeHit = false;
};

struct TargetObservation {
    uint32_t id = 0;
    void* enemy = nullptr;
    bool isEnemy = false;
    bool isFriend = false;
    bool isVip = false;
    Vec3 origin{};
    Vec3 eye{};
    bool mayBeHit = false;
    int roofState = -1;
    bool roofFresh = false;
    bool underRoof = false;
    TargetHit hits[kMaxBlindLights];
    int hitCount = 0;
    BackAlertRequest backAlerts[kMaxBlindLights];
    int backAlertCount = 0;
};

enum class BlindOutcome {
    Skip,
    RefreshOnly,
    Adapting,
    TriggerAdaptation,
    ApplyDazzle,
};

enum class BlindSkipReason {
    None,
    NoRawHits,
    NoValidHits,
    GlanceBudget,
};

struct DecisionCandidate {
    uint32_t trooperId = 0;
    float distance = 0.0f;
};

struct BlindDecision {
    BlindOutcome outcome = BlindOutcome::Skip;
    BlindSkipReason skipReason = BlindSkipReason::None;
    bool logRefresh = false;
    uint32_t id = 0;
    bool timeRewind = false;
    bool newExposure = false;
    bool anyStrobe = false;
    bool glance = false;
    bool isEnemy = false;
    bool isFriend = false;
    bool isVip = false;
    int roofState = -1;
    int boostedMs = 0;
    int activeLights = 0;
    float stackMul = 1.0f;
    int appliedRefreshMs = 0;
    int continuousMs = 0;
    int adaptWindowMs = 0;
    int adaptUntilMs = -1000000;
    float bestDistance = 0.0f;
    float bestLateral2 = 0.0f;
    bool bestStrobing = false;
    uint32_t bestTrooperId = 0;
    DecisionCandidate candidates[kMaxBlindLights];
    int candidateCount = 0;
    bool logStack = false;
    bool pinThisExposure = false;
};

struct BlindEffectResult {
    bool hasServerHuman = false;
    bool applied = false;
    bool pinThisExposure = false;
    bool retreating = false;
    bool dropWeapon = false;
    bool shouted = false;
    bool loggedStack = false;
};

enum class BlindEventType {
    BackAlert,
    Dazzled,
    AdaptationTriggered,
    Surrender,
    Retreat,
};

struct BlindEvent {
    BlindEventType type = BlindEventType::Dazzled;
    uint32_t targetId = 0;
    uint32_t sourceId = 0;
    int valueMs = 0;
};

} // namespace blind::model
