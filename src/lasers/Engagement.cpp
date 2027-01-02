// Which troopers are engaging. The client has no target: a trooper engages on each shot (EV_HUMAN_FIREARM_SHOT) and,
// optionally, after aiming at an enemy it sees for aimSettleS; it stays engaged for holdS. Client game time: a pause
// freezes the strobe.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <unordered_map>

#include "Lasers.h"
#include "game/Game.h"

namespace {

constexpr float kAimRangeM = 25.0f;
constexpr float kAimConeDeg = 10.0f; // either side of the aim
constexpr float kPi = 3.14159265f;
constexpr uint32_t kStrobeOffsetMs = 137; // per trooper id
constexpr float kEyeHeightM = 1.8f; // as the game's sight checks
constexpr int kAimCheckMs = 100; // rescan the aimed enemy at most this often
constexpr int kFocusCheckMs = 200; // auto-focus beam rescan interval
constexpr int kThreatWindowMs = 250;
constexpr int kMaxRecentEnemyShots = 8;
constexpr int kDefendLosCheckMs = 50;
constexpr int kMaxDefendChecks = 32;
constexpr float kDefendAimConeDeg = 90.0f; // full angle around the enemy's aim
constexpr float kSmartAutoCloseM = 6.0f;

struct EnemyShot {
    uint32_t shooterId;
    void* shooter;
    game::Vector3 origin;
    game::Vector3 aim;
    int time;
};
EnemyShot g_enemyShots[kMaxRecentEnemyShots];
int g_enemyShotCount = 0;
int g_enemyShotNewestMs = -1000000;

struct DefendCheck {
    void* human;
    int checkedMs;
};
DefendCheck g_defendChecks[kMaxDefendChecks] = {};

// Fixed array, no allocation; consecutive shots from one shooter update its slot.
void RecordEnemyShot(void* human, int now)
{
    if (!human) {
        return;
    }
    if (g_enemyShotCount > 0 && now < g_enemyShotNewestMs) {
        g_enemyShotCount = 0;
    }
    const uint32_t id = game::Entity_Common_m_id(human);
    const game::Vector3 origin = game::Entity_Common_m_origin(human);
    game::Vector3 aim = game::Human_Client_m_aimDirection(human);
    float aimLength = std::sqrt(aim.x * aim.x + aim.z * aim.z);
    if (aimLength < 1e-4f) {
        const game::Vector3& forward = game::Entity_Common_m_forward(human);
        aim = {forward.x, 0.0f, forward.z};
        aimLength = std::sqrt(aim.x * aim.x + aim.z * aim.z);
    }
    if (aimLength >= 1e-4f) {
        aim.x /= aimLength;
        aim.z /= aimLength;
    } else {
        aim = {0.0f, 0.0f, 0.0f};
    }
    int slot = -1;
    for (int i = 0; i < g_enemyShotCount; ++i) {
        if (g_enemyShots[i].shooterId == id) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (g_enemyShotCount < kMaxRecentEnemyShots) {
            slot = g_enemyShotCount++;
        } else {
            slot = 0;
            for (int i = 1; i < g_enemyShotCount; ++i) {
                if (g_enemyShots[i].time < g_enemyShots[slot].time) {
                    slot = i;
                }
            }
        }
    }
    g_enemyShots[slot] = {id, human, origin, aim, now};
    g_enemyShotNewestMs = now;
}

void* LiveShotShooter(const EnemyShot& shot)
{
    void* client = *game::g_pGameClient;
    if (!client || !shot.shooter || shot.shooterId == 0 || shot.shooterId >= game::kEntityPoolSize) {
        return nullptr;
    }
    void* const* pool = &dk2ml::At<void*>(client, game::GameCommon_m_entityPool.Offset());
    return pool[shot.shooterId] == shot.shooter ? shot.shooter : nullptr;
}

bool ShotVisible(void* human, const EnemyShot& shot)
{
    void* shooter = LiveShotShooter(shot);
    if (!shooter) {
        return false;
    }
    const game::Vector3& origin = game::Entity_Common_m_origin(human);
    game::Vector3 eye{origin.x, origin.y + kEyeHeightM, origin.z};
    game::Vector3 to{shot.origin.x - eye.x, shot.origin.y + 1.0f - eye.y, shot.origin.z - eye.z};
    const float length = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
    if (length < 1e-3f) {
        return false;
    }
    to.x /= length;
    to.y /= length;
    to.z /= length;
    uint32_t visionBlock = static_cast<uint32_t>(game::COL_VISION_BLOCK.Get());
    return game::GameCommon_HasClearSight(&eye, &to, 360.0f, shooter, visionBlock);
}

int FindDefendCheck(void* human)
{
    for (int i = 0; i < kMaxDefendChecks; ++i) {
        if (g_defendChecks[i].human == human) {
            return i;
        }
    }
    return -1;
}

void StoreDefendCheck(void* human, int now)
{
    int slot = -1;
    int oldest = 0;
    for (int i = 0; i < kMaxDefendChecks; ++i) {
        if (g_defendChecks[i].human == human) {
            slot = i;
            break;
        }
        if (!g_defendChecks[i].human && slot < 0) {
            slot = i;
        }
        if (g_defendChecks[i].checkedMs < g_defendChecks[oldest].checkedMs) {
            oldest = i;
        }
    }
    if (slot < 0) {
        slot = oldest;
    }
    g_defendChecks[slot] = {human, now};
}

struct Aim {
    uint32_t enemy = 0; // 0: cached "no enemy aimed at"
    int since = 0;
    int checkedMs = -1000000;
    uint32_t candidateCount = 0;
    float nearestDistanceM = 0.0f;
    bool focusActive = false;
};

struct AimSnapshot {
    uint32_t enemy = 0;
    uint32_t candidateCount = 0;
    float nearestDistanceM = 0.0f;
};

// Random strobe prototype: one period per cycle, selected deterministically from the trooper id and cycle number.
struct RandomStrobe {
    int cycleStartMs = -1000000;
    uint32_t periodMs = 0;
    uint32_t cycle = 0;
};

std::unordered_map<void*, int> g_lastEngaged; // by Human_Client, game time
std::unordered_map<void*, Aim> g_aims; // by Human_Client
std::unordered_map<void*, RandomStrobe> g_randomStrobes; // by Human_Client (random strobe)
std::unordered_map<void*, int> g_autoModes; // by Human_Client: Auto's chosen mode for this mission
std::mt19937 g_autoRng{std::random_device{}()};

uint32_t Hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

uint32_t RandomStrobePeriodMs(void* human, uint32_t cycle, float minHz, float maxHz)
{
    const uint32_t id = game::Entity_Common_m_id(human);
    const uint32_t h = Hash32(id * 2654435761u ^ Hash32(cycle + 1));
    const float t = static_cast<float>(h & 0xFFFFu) / 65535.0f;
    const float hz = minHz + (maxHz - minHz) * t;
    const uint32_t period = static_cast<uint32_t>(1000.0f / hz);
    return period < 2 ? 2 : period;
}

bool Now(int* now)
{
    void* client = *game::g_pGameClient;
    if (!client) {
        return false;
    }
    *now = game::GameCommon_m_gameTime(client);
    return true;
}

bool IsType(void* human, const dk2ml::Enum& type)
{
    void* tmpl = game::Entity_Common_m_pTemplate(human);
    return tmpl && game::Human_Template_type(tmpl) == type.Get();
}

// The nearest live enemy near the trooper's level aim, seen by the team (m_bHiddenInFOW) and by the trooper
// (HasLineOfSight). m_isSpotted only means "known hostile". 0 if none.
AimSnapshot AimedEnemy(void* human)
{
    const game::Vector3& aim = game::Human_Client_m_aimDirection(human);
    float aimLength = std::sqrt(aim.x * aim.x + aim.z * aim.z);
    if (aimLength < 1e-4f) {
        return {};
    }

    const game::Vector3& from = game::Entity_Common_m_origin(human);
    game::Vector3 eye{from.x, from.y + kEyeHeightM, from.z};
    game::Vector3 level{aim.x / aimLength, 0.0f, aim.z / aimLength};
    static const float minCos = std::cos(kAimConeDeg * kPi / 180.0f);
    static const float minCos2 = minCos * minCos;
    const float maxDist2 = kAimRangeM * kAimRangeM;
    uint32_t visionBlock = static_cast<uint32_t>(game::COL_VISION_BLOCK.Get());

    struct Candidate {
        void* enemy;
        uint32_t id;
        float dist2;
    };
    constexpr int kMaxCandidates = 64;
    Candidate candidates[kMaxCandidates];
    int stored = 0;
    uint32_t candidateCount = 0;
    bool overflow = false;
    game::EachHuman([&](void* enemy) {
        if (!IsType(enemy, game::HUMAN_BADGUY) || game::Entity_Common_m_health(enemy) <= 0 ||
            game::Human_Client_m_isSurrendered(enemy) || game::Entity_Client_m_bHiddenInFOW(enemy)) {
            return true;
        }

        const game::Vector3& to = game::Entity_Common_m_origin(enemy);
        float dx = to.x - from.x;
        float dz = to.z - from.z;
        float dist2 = dx * dx + dz * dz;
        if (dist2 < 1e-6f || dist2 > maxDist2) {
            return true;
        }
        float dot = dx * level.x + dz * level.z;
        if (dot <= 0.0f || dot * dot < minCos2 * dist2) {
            return true;
        }
        ++candidateCount;
        Candidate candidate{enemy, game::Entity_Common_m_id(enemy), dist2};
        if (stored < kMaxCandidates) {
            candidates[stored++] = candidate;
        } else {
            overflow = true;
            int farthest = 0;
            for (int i = 1; i < stored; ++i) {
                if (candidates[i].dist2 > candidates[farthest].dist2) {
                    farthest = i;
                }
            }
            if (dist2 < candidates[farthest].dist2) {
                candidates[farthest] = candidate;
            }
        }
        return true;
    });

    std::sort(candidates, candidates + stored,
              [](const Candidate& a, const Candidate& b) { return a.dist2 < b.dist2; });
    for (int i = 0; i < stored; ++i) {
        if (game::GameCommon_HasClearSight(&eye, &level, 2.0f * kAimConeDeg, candidates[i].enemy, visionBlock)) {
            return {candidates[i].id, candidateCount, std::sqrt(candidates[i].dist2)};
        }
    }
    if (!overflow) {
        return {0, candidateCount, 0.0f};
    }

    uint32_t nearest = 0;
    float nearestDist2 = maxDist2;
    bool found = false;
    game::EachHuman([&](void* enemy) {
        if (!IsType(enemy, game::HUMAN_BADGUY) || game::Entity_Common_m_health(enemy) <= 0 ||
            game::Human_Client_m_isSurrendered(enemy) || game::Entity_Client_m_bHiddenInFOW(enemy)) {
            return true;
        }
        const game::Vector3& to = game::Entity_Common_m_origin(enemy);
        float dx = to.x - from.x;
        float dz = to.z - from.z;
        float dist2 = dx * dx + dz * dz;
        if (dist2 < 1e-6f || dist2 >= nearestDist2) {
            return true;
        }
        float dot = dx * level.x + dz * level.z;
        if (dot <= 0.0f || dot * dot < minCos2 * dist2) {
            return true;
        }
        if (game::GameCommon_HasClearSight(&eye, &level, 2.0f * kAimConeDeg, enemy, visionBlock)) {
            nearest = game::Entity_Common_m_id(enemy);
            nearestDist2 = dist2;
            found = true;
        }
        return true;
    });
    return {nearest, candidateCount, found ? std::sqrt(nearestDist2) : 0.0f};
}

bool AimSettled(void* human, int now, float settleS)
{
    const int settleMs = static_cast<int>(settleS * 1000.0f);
    const int checkMs = kAimCheckMs;
    auto found = g_aims.find(human);
    if (found != g_aims.end() && now >= found->second.checkedMs && now - found->second.checkedMs < checkMs) {
        if (found->second.enemy == 0) {
            return false;
        }
        return now - found->second.since >= settleMs;
    }

    AimSnapshot snapshot = AimedEnemy(human);
    const int staggerMs = static_cast<int>(game::Entity_Common_m_id(human) % 50u);
    if (snapshot.enemy == 0) {
        g_aims[human] = {0, now, now - staggerMs, snapshot.candidateCount, 0.0f};
        return false;
    }
    if (found == g_aims.end() || found->second.enemy != snapshot.enemy || now < found->second.since) {
        g_aims[human] = {snapshot.enemy, now, now - staggerMs, snapshot.candidateCount, snapshot.nearestDistanceM};
        return settleMs <= 0;
    }
    found->second.checkedMs = now;
    found->second.candidateCount = snapshot.candidateCount;
    found->second.nearestDistanceM = snapshot.nearestDistanceM;
    return now - found->second.since >= settleMs;
}

void RefreshAimSnapshot(void* human, int now, int intervalMs)
{
    auto found = g_aims.find(human);
    if (found != g_aims.end() && now >= found->second.checkedMs && now - found->second.checkedMs < intervalMs) {
        return;
    }
    AimSnapshot snapshot = AimedEnemy(human);
    const int staggerMs = static_cast<int>(game::Entity_Common_m_id(human) % 50u);
    if (found == g_aims.end()) {
        g_aims[human] = {snapshot.enemy, now, now - staggerMs, snapshot.candidateCount, snapshot.nearestDistanceM};
        return;
    }
    if (snapshot.enemy == 0) {
        found->second.enemy = 0;
        found->second.since = now;
        found->second.checkedMs = now - staggerMs;
        found->second.candidateCount = snapshot.candidateCount;
        found->second.nearestDistanceM = 0.0f;
        found->second.focusActive = false;
        return;
    }
    if (found->second.enemy != snapshot.enemy || now < found->second.since) {
        found->second.enemy = snapshot.enemy;
        found->second.since = now;
        found->second.checkedMs = now - staggerMs;
        found->second.focusActive = false;
    } else {
        found->second.checkedMs = now;
    }
    found->second.candidateCount = snapshot.candidateCount;
    found->second.nearestDistanceM = snapshot.nearestDistanceM;
}

// One event per round. Door breaching shots don't count.
int ReceiveEventPre(DK2ML_Regs* regs, void*)
{
    void* human = dk2ml::Arg<void*>(regs, 0);
    int now = 0;
    if (dk2ml::Arg<int>(regs, 2) == static_cast<int>(game::EV_HUMAN_FIREARM_SHOT.Get()) && !game::Editing() &&
        game::Entity_Common_m_health(human) > 0 && Now(&now)) {
        if (IsType(human, game::HUMAN_GOODGUY)) {
            if (game::Human_Client_m_currentCommand(human) !=
                static_cast<int>(game::HUMAN_CMD_SHOTGUN_DOOR.Get())) {
                g_lastEngaged[human] = now;
            }
        } else if (IsType(human, game::HUMAN_BADGUY) && !game::Human_Client_m_isSurrendered(human)) {
            RecordEnemyShot(human, now);
        }
    }
    return DK2ML_CALL_ORIGINAL;
}

} // namespace

bool Engagement_Init(const DK2ML_API* api)
{
    return dk2ml::Hook(api, game::Human_Client_Net_ReceiveEvent, ReceiveEventPre);
}

bool Engagement_Active(void* human, const Behaviors& behaviors)
{
    int now = 0;
    if (!Now(&now)) {
        return false;
    }
    if (behaviors.engageOnAim && AimSettled(human, now, behaviors.aimSettleS)) {
        g_lastEngaged[human] = now;
        return true;
    }
    if (behaviors.mode == kBehaviorSmartAuto && !behaviors.engageOnAim) {
        RefreshAimSnapshot(human, now, kAimCheckMs);
    }

    if (behaviors.defendOnNearbyFire && g_enemyShotCount > 0) {
        if (now < g_enemyShotNewestMs || now - g_enemyShotNewestMs > kThreatWindowMs) {
            g_enemyShotCount = 0;
        } else {
            const int checkIndex = FindDefendCheck(human);
            const bool recentlyChecked =
                checkIndex >= 0 && now >= g_defendChecks[checkIndex].checkedMs &&
                now - g_defendChecks[checkIndex].checkedMs < kDefendLosCheckMs;
            if (!recentlyChecked) {
                const float radius =
                    std::clamp(behaviors.defendRadiusM, kDefendRadiusRange.min, kDefendRadiusRange.max);
                const float radius2 = radius * radius;
                const float aimConeCos = std::cos(kDefendAimConeDeg * 0.5f * kPi / 180.0f);
                const game::Vector3& origin = game::Entity_Common_m_origin(human);
                int nearest = -1;
                float nearestDist2 = radius2;
                for (int i = 0; i < g_enemyShotCount; ++i) {
                    const EnemyShot& shot = g_enemyShots[i];
                    if (now < shot.time || now - shot.time > kThreatWindowMs) {
                        continue;
                    }
                    const float dx = origin.x - shot.origin.x;
                    const float dz = origin.z - shot.origin.z;
                    const float dist2 = dx * dx + dz * dz;
                    if (dist2 > nearestDist2) {
                        continue;
                    }
                    if (shot.aim.x != 0.0f || shot.aim.z != 0.0f) {
                        const float dist = std::sqrt(dist2);
                        if (dist > 1e-3f && (dx * shot.aim.x + dz * shot.aim.z) / dist < aimConeCos) {
                            continue;
                        }
                    }
                    nearest = i;
                    nearestDist2 = dist2;
                }
                if (nearest >= 0) {
                    StoreDefendCheck(human, now);
                    if (ShotVisible(human, g_enemyShots[nearest])) {
                        g_lastEngaged[human] = now;
                        return true;
                    }
                }
            }
        }
    }

    auto found = g_lastEngaged.find(human);
    if (found == g_lastEngaged.end()) {
        return false;
    }
    int age = now - found->second;
    if (age < 0) { // a replay jumped back
        g_lastEngaged.erase(found);
        return false;
    }
    return age < static_cast<int>(behaviors.holdS * 1000.0f);
}

bool Engagement_FocusActive(void* human, bool lightOn, int nowMs)
{
    if (!lightOn || !g_settings.lightAutoFocus) {
        auto found = g_aims.find(human);
        if (found != g_aims.end()) {
            found->second.focusActive = false;
        }
        return false;
    }
    RefreshAimSnapshot(human, nowMs, kFocusCheckMs);
    auto found = g_aims.find(human);
    if (found == g_aims.end() || found->second.enemy == 0) {
        if (found != g_aims.end()) {
            found->second.focusActive = false;
        }
        return false;
    }
    const float threshold = std::clamp(g_settings.lightFocusDistanceM, kFocusDistanceRange.min, kFocusDistanceRange.max);
    constexpr float kFocusReleaseMarginM = 1.0f;
    const float distance = found->second.nearestDistanceM;
    if (found->second.focusActive) {
        if (distance < std::max(0.0f, threshold - kFocusReleaseMarginM)) {
            found->second.focusActive = false;
        }
    } else if (distance >= threshold) {
        found->second.focusActive = true;
    }
    return found->second.focusActive;
}

bool Engagement_StrobeOn(void* human, float strobeHz)
{
    int now = 0;
    if (!Now(&now)) {
        return true;
    }
    uint32_t period = static_cast<uint32_t>(1000.0f / strobeHz);
    if (period < 2) {
        return true;
    }
    uint32_t phase = (static_cast<uint32_t>(now) + game::Entity_Common_m_id(human) * kStrobeOffsetMs) % period;
    return phase < period / 2;
}

// Random strobe: varies the period each cycle between minHz and maxHz, 50% duty cycle.
bool Engagement_RandomStrobeOn(void* human, float minHz, float maxHz)
{
    int now = 0;
    if (!Now(&now)) {
        return true;
    }
    minHz = std::max(minHz, 1.0f);
    maxHz = std::max(maxHz, minHz);
    if (maxHz > 30.0f) {
        maxHz = 30.0f;
        minHz = std::min(minHz, maxHz);
    }
    RandomStrobe& state = g_randomStrobes[human];
    if (state.periodMs == 0 || now < state.cycleStartMs) {
        state.cycleStartMs = now;
        state.cycle = 0;
        state.periodMs = RandomStrobePeriodMs(human, state.cycle, minHz, maxHz);
    } else if (now - state.cycleStartMs >= static_cast<int>(state.periodMs)) {
        if (now - state.cycleStartMs > 5000) {
            // A long pause or replay jump: start a fresh cycle instead of replaying every missed phase.
            state.cycleStartMs = now;
            state.cycle = 0;
        } else {
            while (now - state.cycleStartMs >= static_cast<int>(state.periodMs)) {
                state.cycleStartMs += static_cast<int>(state.periodMs);
                ++state.cycle;
            }
        }
        state.periodMs = RandomStrobePeriodMs(human, state.cycle, minHz, maxHz);
    }
    const uint32_t phase = static_cast<uint32_t>(now - state.cycleStartMs);
    return phase < state.periodMs / 2;
}

// Auto picks Strobe or Random strobe per engagement; Smart auto adds a steady choice for one distant target.
int Engagement_EffectiveMode(void* human, int mode, bool engaging)
{
    if (mode != kBehaviorAuto && mode != kBehaviorSmartAuto) {
        if (!g_autoModes.empty()) {
            g_autoModes.erase(human);
        }
        return mode;
    }
    if (!engaging) {
        if (!g_autoModes.empty()) {
            g_autoModes.erase(human);
        }
        return mode == kBehaviorSmartAuto ? kBehaviorSteady : kBehaviorStrobe;
    }
    auto found = g_autoModes.find(human);
    if (found != g_autoModes.end()) {
        return found->second;
    }
    if (mode == kBehaviorSmartAuto) {
        auto aim = g_aims.find(human);
        if (aim != g_aims.end() && aim->second.enemy != 0 && aim->second.candidateCount <= 1 &&
            aim->second.nearestDistanceM > kSmartAutoCloseM) {
            g_autoModes[human] = kBehaviorSteady;
            return kBehaviorSteady;
        }
    }
    const int chosen = (g_autoRng() & 1u) ? kBehaviorRandomStrobe : kBehaviorStrobe;
    g_autoModes[human] = chosen;
    return chosen;
}

void Engagement_Forget(void* human)
{
    g_lastEngaged.erase(human);
    g_aims.erase(human);
    g_randomStrobes.erase(human);
    g_autoModes.erase(human);
    int check = FindDefendCheck(human);
    if (check >= 0) {
        g_defendChecks[check] = {};
    }
}

void Engagement_MissionStart()
{
    g_lastEngaged.clear();
    g_aims.clear();
    g_randomStrobes.clear();
    g_autoModes.clear();
    g_enemyShotCount = 0;
    g_enemyShotNewestMs = -1000000;
    for (DefendCheck& check : g_defendChecks) {
        check = {};
    }
}
