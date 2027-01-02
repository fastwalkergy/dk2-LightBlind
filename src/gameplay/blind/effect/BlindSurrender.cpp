// Surrender on dazzle: an arrest target (HVT, Human_Template::isVIP) gives up right after being dazzled so it stops
// fighting/fleeing and the vanilla arrest order accepts it; regular enemies do so rarely (blindAiSurrenderPct), with
// twice the chance when a Drop your weapon shout played.
#include <algorithm>
#include <cstdint>

#include "BlindModules.h"
#include "BlindSurrenderHold.h"
#include "gameplay/blind/adapter/BlindGame.h"
#include "gameplay/blind/rule/BlindRules.h"
#include "Lasers.h"
#include "game/Game.h"

namespace blind::effect {

using blind::adapter::BlindGame;

namespace {

bool g_surrenderHookReady = false;
constexpr float kDropWeaponSurrenderMul = 2.0f;

// Runs before Human_Server::Die clears the entity's state: a surrendered target that is killed must not stay
// flagged as surrendered, or the arrest objective reports it as arrested instead of killed.
int DiePre(DK2ML_Regs* regs, void*)
{
    void* serverHuman = dk2ml::Arg<void*>(regs, 0);
    if (serverHuman && BlindGame::Human_m_isSurrendered.Resolved() &&
        BlindGame::Human_m_isSurrendered(serverHuman)) {
        BlindGame::Human_m_isSurrendered(serverHuman) = false;
        if (game::Human_Client_m_isSurrendered.Resolved()) {
            const uint32_t id = game::Entity_Common_m_id(serverHuman);
            game::EachHuman([&](void* client) {
                if (game::Entity_Common_m_id(client) == id) {
                    game::Human_Client_m_isSurrendered(client) = false;
                    return false;
                }
                return true;
            });
        }
    }
    return DK2ML_CALL_ORIGINAL;
}

// HVT / arrest objective (Human_Template::isVIP). Callers check BlindGame::CanSurrender() first.
bool IsArrestTarget(void* human)
{
    void* tmpl = game::Entity_Common_m_pTemplate(human);
    return tmpl && BlindGame::Human_Template_isVIP(tmpl);
}

// Ends the target's current state (the caller's CmdStun already cancelled its queued commands) and makes it
// surrendered, ready for the vanilla arrest order. Skipped when already surrendered or arrested.
bool SurrenderTarget(void* serverHuman, void* clientHuman, uint32_t id, bool arrestTarget)
{
    if (BlindGame::Human_m_isArrested(serverHuman) || BlindGame::Human_m_isSurrendered(serverHuman)) {
        return false;
    }
    const bool held = g_surrenderHold.TakeOver(serverHuman, id);
    BlindGame::CmdQueueSurrender(serverHuman, true);
    BlindGame::Human_m_isSurrendered(serverHuman) = true;
    // Mirror the client flag at once so the surrender animation/state applies this frame; the game syncs the same
    // value from the server anyway.
    game::Human_Client_m_isSurrendered(clientHuman) = true;
    DebugLog("blind: %s %u surrendered%s", arrestTarget ? "arrest target" : "enemy", id,
                   held ? " (held, hostage behavior)" : "");
    return true;
}

} // namespace

bool SurrenderInit(const DK2ML_API* api)
{
    if (!BlindGame::Human_Server_Die.Resolved()) {
        return false;
    }
    g_surrenderHookReady = dk2ml::Hook(api, BlindGame::Human_Server_Die, DiePre);
    return g_surrenderHookReady;
}

void SurrenderAfterDazzle(void* enemy, void* serverHuman, uint32_t id, bool newExposure, bool dropWeapon)
{
    if (!g_surrenderHookReady || !BlindGame::CanSurrender()) {
        return;
    }
    if (IsArrestTarget(enemy)) {
        DebugLog("blind: arrest target %u surrender triggered by dazzle (newExposure=%d)", id, newExposure ? 1 : 0);
        SurrenderTarget(serverHuman, enemy, id, true); // arrest targets always give up after a dazzle
    } else if (newExposure) {
        const float chance = blind::rule::SurrenderChance(g_settings.blindAiSurrenderPct, dropWeapon);
        if (RollChance(chance)) {
            SurrenderTarget(serverHuman, enemy, id, false); // regular AI: rolled once per new exposure
        }
    }
}

} // namespace blind::effect
