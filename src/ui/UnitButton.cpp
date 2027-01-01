// The per-trooper toggles on the right-click wheel: visible laser, IR laser, light, Behaviors. Modloader API 4 makes
// the buttons directly; API 3 loaders use the legacy waypoint-menu GUI items as a fallback.
#include <cstddef>

#include "Lasers.h"
#include "game/Game.h"

namespace {

enum Look { kOff = 0, kOn = 1, kNone = 2 }; // kNone: no laser/light on the gun, or no Behaviors set

struct Toggle {
    const char* key; // never change: the player's slot pick is saved under it
    const char* name; // the Modloader screen's slot picker
    Kind kind;
    DK2ML_WheelState looks[3];
};

#define DK2ML_VLASERS_TEX(name) "data/textures/hud/dk2ml_vlasers_" name ".dds"

const Toggle g_toggles[] = {
    {"era.lasers.visible",
     "Visible laser",
     kVisibleLaser,
     {{DK2ML_VLASERS_TEX("unit_off_normal"), DK2ML_VLASERS_TEX("unit_off_hover"), nullptr,
       "Visible laser: off. Click to turn it on for this trooper", 1},
      {DK2ML_VLASERS_TEX("unit_on_normal"), DK2ML_VLASERS_TEX("unit_on_hover"), nullptr,
       "Visible laser: on. Click to turn it off for this trooper", 1},
      {DK2ML_VLASERS_TEX("unit_none"), nullptr, nullptr, "Visible laser: this trooper's gun has none", 0}}},
    {"era.lasers.ir",
     "IR laser",
     kIrLaser,
     {{DK2ML_VLASERS_TEX("unit_ir_off_normal"), DK2ML_VLASERS_TEX("unit_ir_off_hover"), nullptr,
       "IR laser: off. Click to turn it on for this trooper", 1},
      {DK2ML_VLASERS_TEX("unit_ir_on_normal"), DK2ML_VLASERS_TEX("unit_ir_on_hover"), nullptr,
       "IR laser: on. Click to turn it off for this trooper", 1},
      {DK2ML_VLASERS_TEX("unit_ir_none"), nullptr, nullptr, "IR laser: this trooper's gun has none", 0}}},
    {"era.lasers.light",
     "Weapon light",
     kLight,
     {{DK2ML_VLASERS_TEX("light_off_normal"), DK2ML_VLASERS_TEX("light_off_hover"), nullptr,
       "Light: off. Click to turn it on for this trooper", 1},
      {DK2ML_VLASERS_TEX("light_on_normal"), DK2ML_VLASERS_TEX("light_on_hover"), nullptr,
       "Light: on. Click to turn it off for this trooper", 1},
      {DK2ML_VLASERS_TEX("light_none"), nullptr, nullptr, "Light: this trooper's gun has none", 0}}},
    {"era.lasers.behaviors",
     "Engagement behavior",
     kBehaviors,
     {{DK2ML_VLASERS_TEX("behave_off_normal"), DK2ML_VLASERS_TEX("behave_off_hover"), nullptr,
       "Engagement behavior: off. Click to turn it on for this trooper", 1},
      {DK2ML_VLASERS_TEX("behave_on_normal"), DK2ML_VLASERS_TEX("behave_on_hover"), nullptr,
       "Engagement behavior: on. Click to turn it off for this trooper", 1},
      {DK2ML_VLASERS_TEX("behave_none"), nullptr, nullptr,
       "Engagement behavior: none set (check Lasers and Lights settings)", 0}}},
};

#undef DK2ML_VLASERS_TEX

bool AnyBehavior(const Behaviors& behaviors)
{
    return behaviors.onLaser || behaviors.onLight;
}

// Behaviors in either view count. A trooper that can't be found gets the normal toggles.
bool Has(Kind kind, void* human)
{
    if (kind == kBehaviors) {
        return AnyBehavior(g_settings.visibleBehaviors) || AnyBehavior(g_settings.nvgBehaviors);
    }
    return !human || (IsLight(kind) ? Guns_HasLight(human) : Guns_HasLaser(human));
}

// Lasers: only the kind in view.
bool InView(Kind kind)
{
    bool laser = kind == kVisibleLaser || kind == kIrLaser;
    return !laser || kind == Units_KindInView(false);
}

int GetState(uint32_t trooperId, void* user)
{
    const Toggle& toggle = *static_cast<const Toggle*>(user);
    if (!g_settings.perUnitLasers || trooperId == 0 || game::Editing() || !InView(toggle.kind)) {
        return -1;
    }
    if (!Has(toggle.kind, Units_Human(trooperId))) {
        return kNone;
    }
    return Units_OnId(trooperId, toggle.kind) ? kOn : kOff;
}

void Clicked(uint32_t trooperId, void* user)
{
    Kind kind = static_cast<const Toggle*>(user)->kind;
    Units_Toggle(trooperId, kind);
}

// Modloader API 3 fallback: the GUI XML items under data/gui/vlasers_unit.xml moved into #waypoint_menu.
struct LegacyToggle {
    const char* item;
    const char* offButton;
    const char* onButton;
    const char* noneButton;
    float x;
    float y;
    Kind kind;
    void* wiredItem;
};

LegacyToggle g_legacyToggles[] = {
    {"#dk2ml_vlasers_unit", "#dk2ml_vlasers_unit_off", "#dk2ml_vlasers_unit_on", "#dk2ml_vlasers_unit_none", 105.0f,
     -35.0f, kVisibleLaser, nullptr},
    {"#dk2ml_vlasers_unit_ir", "#dk2ml_vlasers_unit_ir_off", "#dk2ml_vlasers_unit_ir_on", "#dk2ml_vlasers_unit_ir_none",
     105.0f, -35.0f, kIrLaser, nullptr},
    {"#dk2ml_vlasers_light", "#dk2ml_vlasers_light_off", "#dk2ml_vlasers_light_on", "#dk2ml_vlasers_light_none",
     -105.0f, -35.0f, kLight, nullptr},
    {"#dk2ml_vlasers_behave", "#dk2ml_vlasers_behave_off", "#dk2ml_vlasers_behave_on", "#dk2ml_vlasers_behave_none",
     -105.0f, 35.0f, kBehaviors, nullptr},
};

uint32_t g_legacyTrooperId = 0;
bool g_legacyLoggedFailure = false;

void LegacyShowIfChanged(void* item, bool show)
{
    if (item && dk2ml::gui::IsShown(game::api, item) != show) {
        dk2ml::gui::Show(game::api, item, show);
    }
}

void LegacySync(const LegacyToggle& toggle, void* item)
{
    bool has = Has(toggle.kind, Units_Human(g_legacyTrooperId));
    bool on = Units_OnId(g_legacyTrooperId, toggle.kind);
    LegacyShowIfChanged(dk2ml::gui::Find(game::api, toggle.noneButton, item), !has);
    LegacyShowIfChanged(dk2ml::gui::Find(game::api, toggle.onButton, item), has && on);
    LegacyShowIfChanged(dk2ml::gui::Find(game::api, toggle.offButton, item), has && !on);
}

void LegacyClicked(void*, float, float, void* user)
{
    const LegacyToggle& toggle = *static_cast<const LegacyToggle*>(user);
    if (g_legacyTrooperId == 0) {
        return;
    }
    Units_Toggle(g_legacyTrooperId, toggle.kind);
    LegacySync(toggle, dk2ml::gui::Find(game::api, toggle.item));
}

bool LegacyWire(LegacyToggle& toggle, void* item)
{
    const DK2ML_API* api = game::api;
    void* off = dk2ml::gui::Find(api, toggle.offButton, item);
    void* on = dk2ml::gui::Find(api, toggle.onButton, item);
    return off && on && dk2ml::gui::OnAction(api, off, game::EVENT_CLICK.Get(), LegacyClicked, &toggle) &&
           dk2ml::gui::OnAction(api, on, game::EVENT_CLICK.Get(), LegacyClicked, &toggle);
}

void* LegacyAttach(LegacyToggle& toggle, void* item)
{
    const DK2ML_API* api = game::api;
    void* menu = dk2ml::gui::Find(api, "#waypoint_menu");
    if (!menu) {
        return nullptr;
    }
    if (dk2ml::gui::Parent(api, item) == menu && item == toggle.wiredItem) {
        return item;
    }
    if (!dk2ml::gui::AddChild(api, menu, item) || !LegacyWire(toggle, item)) {
        if (!g_legacyLoggedFailure) {
            api->Log("failed to add the per-trooper button %s to #waypoint_menu", toggle.item);
            g_legacyLoggedFailure = true;
        }
        return nullptr;
    }
    toggle.wiredItem = item;
    dk2ml::gui::SetOrigin(api, item, toggle.x, toggle.y);
    return item;
}

int LegacyOpenPre(DK2ML_Regs* regs, void*)
{
    const void* waypoint = dk2ml::Arg<const void*>(regs, 1);
    g_legacyTrooperId =
        waypoint
            ? dk2ml::At<uint32_t>(waypoint, game::ActionWP_Client_m_action.Offset() + game::sActionWP_ownerId.Offset())
            : 0;
    return DK2ML_CALL_ORIGINAL;
}

void LegacyOpenPost(DK2ML_Regs*, void*)
{
    for (LegacyToggle& toggle : g_legacyToggles) {
        void* item = dk2ml::gui::Find(game::api, toggle.item);
        if (!item) {
            continue;
        }
        bool wanted = g_settings.perUnitLasers && g_legacyTrooperId != 0 && !game::Editing() && InView(toggle.kind);
        if (!wanted) {
            LegacyShowIfChanged(item, false);
            continue;
        }
        if (LegacyAttach(toggle, item)) {
            LegacyShowIfChanged(item, true);
            LegacySync(toggle, item);
        }
    }
}

bool RegisterLegacy(const DK2ML_API* api)
{
    if (!game::GameGUI_OpenWaypointMenu.Resolved() || !game::ActionWP_Client_m_action.Resolved() ||
        !game::sActionWP_ownerId.Resolved() || !game::EVENT_CLICK.Resolved()) {
        api->Log("legacy per-trooper wheel GUI bindings missing");
        return false;
    }
    return dk2ml::Hook(api, game::GameGUI_OpenWaypointMenu, LegacyOpenPre, LegacyOpenPost);
}

} // namespace

bool UnitButton_Init(const DK2ML_API* api)
{
    if (api->structSize > offsetof(DK2ML_API, AddWheelButton)) {
        bool all = true;
        for (const Toggle& toggle : g_toggles) {
            DK2ML_WheelButton button = {sizeof(button)};
            button.key = toggle.key;
            button.name = toggle.name;
            button.states = toggle.looks;
            button.stateCount = sizeof(toggle.looks) / sizeof(toggle.looks[0]);
            button.getState = GetState;
            button.onClick = Clicked;
            button.user = const_cast<Toggle*>(&toggle);
            all &= dk2ml::AddWheelButton(api, button);
        }
        return all;
    }
    return RegisterLegacy(api);
}
