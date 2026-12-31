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
constexpr int kAimCheckMs = 100; // rescan the aimed enemy at most this often (while aimSettleS > 0)

struct Aim {
    uint32_t enemy; // 0: cached "no enemy aimed at"
    int since;
    int checkedMs;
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
uint32_t AimedEnemy(void* human)
{
    const game::Vector3& aim = game::Human_Client_m_aimDirection(human);
    float aimLength = std::sqrt(aim.x * aim.x + aim.z * aim.z);
    if (aimLength < 1e-4f) {
        return 0;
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
    int candidateCount = 0;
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
        Candidate candidate{enemy, game::Entity_Common_m_id(enemy), dist2};
        if (candidateCount < kMaxCandidates) {
            candidates[candidateCount++] = candidate;
        } else {
            overflow = true;
            int farthest = 0;
            for (int i = 1; i < candidateCount; ++i) {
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

    std::sort(candidates, candidates + candidateCount,
              [](const Candidate& a, const Candidate& b) { return a.dist2 < b.dist2; });
    for (int i = 0; i < candidateCount; ++i) {
        if (game::GameCommon_HasLineOfSight(&eye, &level, 2.0f * kAimConeDeg, candidates[i].enemy, visionBlock, false)) {
            return candidates[i].id;
        }
    }
    if (!overflow) {
        return 0;
    }

    uint32_t nearest = 0;
    float nearestDist2 = maxDist2;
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
        if (game::GameCommon_HasLineOfSight(&eye, &level, 2.0f * kAimConeDeg, enemy, visionBlock, false)) {
            nearest = game::Entity_Common_m_id(enemy);
            nearestDist2 = dist2;
        }
        return true;
    });
    return nearest;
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

    uint32_t enemy = AimedEnemy(human);
    const int staggerMs = static_cast<int>(game::Entity_Common_m_id(human) % 50u);
    if (enemy == 0) {
        g_aims[human] = {0, now, now - staggerMs};
        return false;
    }
    if (found == g_aims.end() || found->second.enemy != enemy || now < found->second.since) {
        g_aims[human] = {enemy, now, now - staggerMs};
        return settleMs <= 0;
    }
    found->second.checkedMs = now;
    return now - found->second.since >= settleMs;
}

// One event per round. Door breaching shots don't count.
int ReceiveEventPre(DK2ML_Regs* regs, void*)
{
    void* human = dk2ml::Arg<void*>(regs, 0);
    int now = 0;
    if (dk2ml::Arg<int>(regs, 2) == static_cast<int>(game::EV_HUMAN_FIREARM_SHOT.Get()) && !game::Editing() &&
        IsType(human, game::HUMAN_GOODGUY) && game::Entity_Common_m_health(human) > 0 &&
        game::Human_Client_m_currentCommand(human) != static_cast<int>(game::HUMAN_CMD_SHOTGUN_DOOR.Get()) &&
        Now(&now)) {
        g_lastEngaged[human] = now;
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

// Auto picks Strobe or Random strobe per engagement; the choice is re-rolled when the engagement ends.
int Engagement_EffectiveMode(void* human, int mode, bool engaging)
{
    if (mode != kBehaviorAuto) {
        if (!g_autoModes.empty()) {
            g_autoModes.erase(human);
        }
        return mode;
    }
    if (!engaging) {
        if (!g_autoModes.empty()) {
            g_autoModes.erase(human);
        }
        return kBehaviorStrobe;
    }
    auto found = g_autoModes.find(human);
    if (found != g_autoModes.end()) {
        return found->second;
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
}

void Engagement_MissionStart()
{
    g_lastEngaged.clear();
    g_aims.clear();
    g_randomStrobes.clear();
    g_autoModes.clear();
}
