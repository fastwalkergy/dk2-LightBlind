// Public blind entry points; implementation is split under gameplay/blind/.
#include "Lasers.h"
#include "gameplay/blind/effect/BlindModules.h"
#include "gameplay/blind/runtime/BlindController.h"

namespace {
blind::runtime::BlindController g_controller;
}

void Blind_AddLight(void* human, const game::Vector3& from, const game::Vector3& aim, const LightStyle& style,
                    bool strobing, bool focused)
{
    g_controller.AddLight(human, from, aim, style, strobing, focused);
}

void Blind_FlushFrame()
{
    g_controller.FlushFrame();
}

void Blind_Forget(void* human)
{
    g_controller.Forget(human);
}

void Blind_MissionStart()
{
    g_controller.MissionStart();
}

bool Blind_SurrenderInit(const DK2ML_API* api)
{
    return blind::effect::SurrenderInit(api);
}

void Blind_SoundTick()
{
    blind::effect::SoundTick();
}

void Blind_AudioReplayTick()
{
    blind::effect::AudioReplayTick();
}

bool Blind_AddReplayData(const DK2ML_API* api)
{
    return blind::effect::AddVoiceReplayData(api);
}

void Blind_RetreatFrame()
{
    blind::effect::RetreatFrame();
}

void Blind_LogStatus()
{
    g_controller.LogStatus();
}
