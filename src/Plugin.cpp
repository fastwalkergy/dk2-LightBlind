// Manifest, settings, Modloader-screen options, hotkeys, event wiring.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cwchar>
#include <string>

#include "BuildTime.h"
#include "Lasers.h"
#include "game/Game.h"

// Keep gameVersion in step with mod.xml.
DK2ML_PLUGIN_MANIFEST(1, "Light Blind - Tactical Dazzle", PLUGIN_VERSION, "gyxs",
                      "https://github.com/fastwalkergy/dk2-LightBlind", 116);

// clang-format off
const ColorPreset kColorPresets[kColorPresetCount] = {
    {"Red", 255, 0, 0}, {"Green", 0, 255, 0}, {"Blue", 0, 64, 255}, {"Cyan", 0, 255, 255},
    {"Magenta", 255, 0, 255}, {"Yellow", 255, 255, 0}, {"Orange", 255, 128, 0}, {"Purple", 160, 32, 255},
    {"White", 255, 255, 255}, {"Pink", 255, 105, 180}, {"Custom", 0, 0, 0},
};
// clang-format on

Settings g_settings;

const char* const kBehaviorModeNames[kBehaviorModeCount] = {"Auto", "Steady on", "Strobe", "Random strobe",
                                                            "Smart auto"};
const char* const kBlindAlgorithmNames[kBlindAlgorithmCount] = {"Classic", "Realistic"};

namespace {

const DK2ML_API* g_api = nullptr;

// --- settings: [lasers] in <config dir>\settings.ini ---
// dk2ml names the config dir after the plugin DLL, so this version owns dk2ml\dk2_lightblind\settings.ini. The
// original era's Lights and Lasers lives in dk2ml\dk2_visible_lasers\settings.ini, and the previous Light Blind version
// used dk2ml\dk2_visible_lasers\light_blind\settings.ini. Those legacy files are only read on first run (migrated into
// the new file) and when the player clicks a copy button; this version never writes into them.
constexpr const wchar_t* kSection = L"lasers";
std::wstring g_settingsFile;                     // <config dir>\settings.ini; empty: defaults only
std::wstring g_previousLightBlindSettingsFile;   // dk2ml\dk2_visible_lasers\light_blind\settings.ini (old version)
std::wstring g_originalSettingsFile;             // dk2ml\dk2_visible_lasers\settings.ini (original mod)
int g_buttonPlaceholder = 0;             // BUTTON options take no value; the loader wants a pointer

// <config dir> ends with a separator; this returns its sibling <dirName>\<fileName>.
std::wstring SiblingConfigFile(const std::wstring& configDir, const wchar_t* dirName, const wchar_t* fileName)
{
    std::wstring path = configDir;
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) {
        path.pop_back();
    }
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        return {};
    }
    return path.substr(0, slash + 1) + dirName + L"\\" + fileName;
}

constexpr DWORD kSaveDelayMs = 500; // sliders change every frame while dragged
bool g_dirty = false;
DWORD g_lastChange = 0;

int ReadInt(const wchar_t* key, int fallback)
{
    return GetPrivateProfileIntW(kSection, key, fallback, g_settingsFile.c_str());
}

// 0, a key, or middle/side mouse (left/right are the game's). Left/right modifiers become the generic one.
int ValidKey(int vk, int fallback)
{
    return vk == 0 || (vk >= VK_MBUTTON && vk <= 0xFE) ? GenericModifier(vk) : fallback;
}

float ReadFloat(const wchar_t* key, float fallback)
{
    wchar_t text[64];
    GetPrivateProfileStringW(kSection, key, L"", text, 64, g_settingsFile.c_str());
    wchar_t* end = nullptr;
    float value = std::wcstof(text, &end);
    return end == text ? fallback : value;
}

float ReadFloat(const wchar_t* key, float fallback, Range range)
{
    return std::clamp(ReadFloat(key, fallback), range.min, range.max);
}

struct SectionWriter {
    std::wstring text;

    void Int(const std::wstring& key, int value) { Line(key, std::to_wstring(value)); }

    void Float(const std::wstring& key, float value)
    {
        wchar_t buffer[32];
        std::swprintf(buffer, 32, L"%.2f", value);
        Line(key, buffer);
    }

    void Line(const std::wstring& key, const std::wstring& value)
    {
        text += key + L"=" + value;
        text += L'\0';
    }
};

void LoadStyle(const std::wstring& prefix, LaserStyle& style)
{
    style.color = std::clamp(ReadInt((prefix + L"Color").c_str(), style.color), 0, kColorPresetCount - 1);
    style.red = std::clamp(ReadInt((prefix + L"Red").c_str(), style.red), 0, 255);
    style.green = std::clamp(ReadInt((prefix + L"Green").c_str(), style.green), 0, 255);
    style.blue = std::clamp(ReadInt((prefix + L"Blue").c_str(), style.blue), 0, 255);
    style.thickness = ReadFloat((prefix + L"Thickness").c_str(), style.thickness, kThicknessRange);
    style.strength = ReadFloat((prefix + L"Strength").c_str(), style.strength, kStrengthRange);
    style.dotBrightness = ReadFloat((prefix + L"Dot").c_str(), style.dotBrightness, kDotRange);
    style.dotSize = ReadFloat((prefix + L"DotSize").c_str(), style.dotSize, kDotSizeRange);
}

void SaveStyle(SectionWriter& out, const std::wstring& prefix, const LaserStyle& style)
{
    out.Int(prefix + L"Color", style.color);
    out.Int(prefix + L"Red", style.red);
    out.Int(prefix + L"Green", style.green);
    out.Int(prefix + L"Blue", style.blue);
    out.Float(prefix + L"Thickness", style.thickness);
    out.Float(prefix + L"Strength", style.strength);
    out.Float(prefix + L"Dot", style.dotBrightness);
    out.Float(prefix + L"DotSize", style.dotSize);
}

void LoadLightStyle(const std::wstring& prefix, LightStyle& style)
{
    style.color = std::clamp(ReadInt((prefix + L"Color").c_str(), style.color), 0, kColorPresetCount - 1);
    style.red = std::clamp(ReadInt((prefix + L"Red").c_str(), style.red), 0, 255);
    style.green = std::clamp(ReadInt((prefix + L"Green").c_str(), style.green), 0, 255);
    style.blue = std::clamp(ReadInt((prefix + L"Blue").c_str(), style.blue), 0, 255);
    style.brightness = ReadFloat((prefix + L"Brightness").c_str(), style.brightness, kBrightnessRange);
    style.rangeM = ReadFloat((prefix + L"Range").c_str(), style.rangeM, kLightRange);
    style.widthDeg = ReadFloat((prefix + L"Width").c_str(), style.widthDeg, kWidthRange);
    style.flicker = ReadFloat((prefix + L"Flicker").c_str(), style.flicker, kFlickerRange);
    style.glow = ReadInt((prefix + L"Glow").c_str(), style.glow) != 0;
    style.glowSize = ReadFloat((prefix + L"GlowSize").c_str(), style.glowSize, kGlowSizeRange);
    style.glowAngleDeg = ReadFloat((prefix + L"GlowAngle").c_str(), style.glowAngleDeg, kGlowAngleRange);
    style.cone = ReadInt((prefix + L"Cone").c_str(), style.cone) != 0;
    style.coneLengthM = ReadFloat((prefix + L"ConeLength").c_str(), style.coneLengthM, kConeLengthRange);
    style.coneStrength = ReadFloat((prefix + L"ConeStrength").c_str(), style.coneStrength, kConeStrengthRange);
}

void SaveLightStyle(SectionWriter& out, const std::wstring& prefix, const LightStyle& style)
{
    out.Int(prefix + L"Color", style.color);
    out.Int(prefix + L"Red", style.red);
    out.Int(prefix + L"Green", style.green);
    out.Int(prefix + L"Blue", style.blue);
    out.Float(prefix + L"Brightness", style.brightness);
    out.Float(prefix + L"Range", style.rangeM);
    out.Float(prefix + L"Width", style.widthDeg);
    out.Float(prefix + L"Flicker", style.flicker);
    out.Int(prefix + L"Glow", style.glow);
    out.Float(prefix + L"GlowSize", style.glowSize);
    out.Float(prefix + L"GlowAngle", style.glowAngleDeg);
    out.Int(prefix + L"Cone", style.cone);
    out.Float(prefix + L"ConeLength", style.coneLengthM);
    out.Float(prefix + L"ConeStrength", style.coneStrength);
}

void LoadBehaviors(const std::wstring& prefix, Behaviors& b)
{
    b.onLaser = ReadInt((prefix + L"BehaviorLaser").c_str(), b.onLaser) != 0;
    b.onLight = ReadInt((prefix + L"BehaviorLight").c_str(), b.onLight) != 0;
    b.mode = std::clamp(ReadInt((prefix + L"BehaviorMode").c_str(), b.mode), 0, kBehaviorModeCount - 1);
    b.onlyIfOn = ReadInt((prefix + L"BehaviorOnlyIfOn").c_str(), b.onlyIfOn) != 0;
    b.engageOnAim = ReadInt((prefix + L"EngageOnAim").c_str(), b.engageOnAim) != 0;
    b.aimSettleS = ReadFloat((prefix + L"EngageSettleS").c_str(), b.aimSettleS, kSettleRange);
    b.holdS = ReadFloat((prefix + L"EngageHoldS").c_str(), b.holdS, kHoldRange);
    b.strobeHz = ReadFloat((prefix + L"StrobeHz").c_str(), b.strobeHz, kStrobeRange);
    const int randomVersion = ReadInt((prefix + L"StrobeRandomVersion").c_str(), 0);
    b.strobeRandomMinHz =
        ReadFloat((prefix + L"StrobeRandomMinHz").c_str(), b.strobeRandomMinHz, kRandomStrobeRange);
    b.strobeRandomMaxHz =
        ReadFloat((prefix + L"StrobeRandomMaxHz").c_str(), b.strobeRandomMaxHz, kRandomStrobeRange);
    // Migrate the old 16-20 Hz random-strobe default to the slightly slower 14-18 Hz default once.
    if (randomVersion < 2 && b.strobeRandomMinHz == 16.0f && b.strobeRandomMaxHz == 20.0f) {
        b.strobeRandomMinHz = 14.0f;
        b.strobeRandomMaxHz = 18.0f;
    }
    if (b.strobeRandomMinHz > b.strobeRandomMaxHz) {
        std::swap(b.strobeRandomMinHz, b.strobeRandomMaxHz);
    }
    b.defendOnNearbyFire = ReadInt((prefix + L"DefendOnFire").c_str(), b.defendOnNearbyFire) != 0;
    b.defendRadiusM = ReadFloat((prefix + L"DefendRadiusM").c_str(), b.defendRadiusM, kDefendRadiusRange);
}

void SaveBehaviors(SectionWriter& out, const std::wstring& prefix, const Behaviors& b)
{
    out.Int(prefix + L"BehaviorLaser", b.onLaser);
    out.Int(prefix + L"BehaviorLight", b.onLight);
    out.Int(prefix + L"BehaviorMode", b.mode);
    out.Int(prefix + L"BehaviorOnlyIfOn", b.onlyIfOn);
    out.Int(prefix + L"EngageOnAim", b.engageOnAim);
    out.Float(prefix + L"EngageSettleS", b.aimSettleS);
    out.Float(prefix + L"EngageHoldS", b.holdS);
    out.Float(prefix + L"StrobeHz", b.strobeHz);
    out.Int(prefix + L"StrobeRandomVersion", 2);
    out.Float(prefix + L"StrobeRandomMinHz", b.strobeRandomMinHz);
    out.Float(prefix + L"StrobeRandomMaxHz", b.strobeRandomMaxHz);
    out.Int(prefix + L"DefendOnFire", b.defendOnNearbyFire);
    out.Float(prefix + L"DefendRadiusM", b.defendRadiusM);
}

// Per-trooper mode keeps the global switches on; Units holds the start states.
void ResetMissionState()
{
    for (int i = 0; i < kKindCount; ++i) {
        Kind kind = static_cast<Kind>(i);
        Settings_On(kind) = g_settings.perUnitLasers || Settings_AtStart(kind);
    }
    Units_Clear();
    Lights_MissionStart();
    StrobeHeat_MissionStart();
    LightDelay_MissionStart();
    Blind_MissionStart();
    Engagement_MissionStart();
}

void LoadSettings()
{
    if (g_api->GetConfigDir()[0]) {
        const std::wstring configDir = g_api->GetConfigDir(); // ends with a separator
        g_settingsFile = configDir + L"settings.ini";
        g_previousLightBlindSettingsFile =
            SiblingConfigFile(configDir, L"dk2_visible_lasers", L"light_blind\\settings.ini");
        g_originalSettingsFile = SiblingConfigFile(configDir, L"dk2_visible_lasers", L"settings.ini");
        CreateDirectoryW(configDir.c_str(), nullptr);
        // First run: carry over the previous Light Blind version's settings if present, else the original mod's.
        // Neither legacy file is ever written.
        if (GetFileAttributesW(g_settingsFile.c_str()) == INVALID_FILE_ATTRIBUTES) {
            const wchar_t* sources[] = {g_previousLightBlindSettingsFile.c_str(), g_originalSettingsFile.c_str()};
            for (const wchar_t* source : sources) {
                if (source[0] && GetFileAttributesW(source) != INVALID_FILE_ATTRIBUTES &&
                    CopyFileW(source, g_settingsFile.c_str(), FALSE)) {
                    DebugLog("settings: started from a copy of %ls", source);
                    break;
                }
            }
        }
        Settings& s = g_settings;
        s.toggleKey = ValidKey(ReadInt(L"toggleKey", s.toggleKey), s.toggleKey);
        s.perUnitLasers = ReadInt(L"perUnitLasers", s.perUnitLasers) != 0;
        s.visibleAtStart = ReadInt(L"visibleAtStart", s.visibleAtStart) != 0;
        s.heightCm = ReadFloat(L"heightCm", s.heightCm, kHeightRange);
        s.backCm = ReadFloat(L"backCm", s.backCm, kBackRange);
        s.sideCm = ReadFloat(L"sideCm", s.sideCm, kSideRange);
        LoadStyle(L"visible", s.visible);
        LoadStyle(L"nvg", s.nvg);
        s.lightToggleKey = ValidKey(ReadInt(L"lightToggleKey", s.lightToggleKey), s.lightToggleKey);
        s.lightAtStart = ReadInt(L"lightAtStart", s.lightAtStart) != 0;
        s.irLaserAtStart = ReadInt(L"irLaserAtStart", s.irLaserAtStart) != 0;
        s.lightShadows = ReadInt(L"lightShadows", s.lightShadows) != 0;
        s.lightDelayBySkill = ReadInt(L"lightDelayBySkill", s.lightDelayBySkill) != 0;
        s.lightDelaySlowS = ReadFloat(L"lightDelaySlowS", s.lightDelaySlowS, kLightDelayRange);
        s.lightDelayFastS = ReadFloat(L"lightDelayFastS", s.lightDelayFastS, kLightDelayRange);
        if (s.lightDelayFastS > s.lightDelaySlowS) {
            std::swap(s.lightDelaySlowS, s.lightDelayFastS);
        }
        s.lightAutoFocus = ReadInt(L"lightAutoFocus", s.lightAutoFocus) != 0;
        s.lightFocusDistanceM = ReadFloat(L"lightFocusDistanceM", s.lightFocusDistanceM, kFocusDistanceRange);
        s.strobeHeatEnabled = ReadInt(L"strobeHeatEnabled", s.strobeHeatEnabled) != 0;
        s.strobeHeatMaxS = ReadFloat(L"strobeHeatMaxS", s.strobeHeatMaxS, kStrobeHeatRange);
        s.strobeCoolS = ReadFloat(L"strobeCoolS", s.strobeCoolS, kStrobeCoolRange);
        s.lightHeightCm = ReadFloat(L"lightHeightCm", s.lightHeightCm, kHeightRange);
        s.lightBackCm = ReadFloat(L"lightBackCm", s.lightBackCm, kBackRange);
        s.lightSideCm = ReadFloat(L"lightSideCm", s.lightSideCm, kSideRange);
        LoadLightStyle(L"light", s.light);
        s.blindS = ReadFloat(L"blindS", s.blindS, kBlindRange);
        const int algorithm = ReadInt(L"blindAlgorithm", -1);
        if (algorithm >= 0) {
            s.blindAlgorithm = std::clamp(algorithm, 0, kBlindAlgorithmCount - 1);
        } else {
            const int legacyRealistic = ReadInt(L"blindRealistic", -1);
            if (legacyRealistic >= 0) {
                s.blindAlgorithm = legacyRealistic != 0 ? kBlindRealistic : kBlindClassic;
            }
        }
        s.blindPanic = ReadFloat(L"blindPanic", s.blindPanic, kPanicRange);
        s.blindGlanceMax = static_cast<int>(ReadFloat(L"blindGlanceMax", static_cast<float>(s.blindGlanceMax),
                                                      kGlanceMaxRange));
        s.blindTeammates = ReadInt(L"blindTeammates", s.blindTeammates) != 0;
        s.blindGoggles = ReadInt(L"blindGoggles", s.blindGoggles) != 0;
        s.blindBackAlert = ReadInt(L"blindBackAlert", s.blindBackAlert) != 0;
        s.blindShout = ReadFloat(L"blindShout", s.blindShout, kShoutRange);
        s.blindBackShout = ReadFloat(L"blindBackShout", s.blindBackShout, kShoutRange);
        s.blindDropWeapon = ReadInt(L"blindDropWeapon", ReadInt(L"blindDropWeaponPct", 75) > 0 ? 1 : 0) != 0;
        s.blindAiSurrenderPct = ReadFloat(L"blindAiSurrenderPct", s.blindAiSurrenderPct, kAiSurrenderRange);
        if (ReadInt(L"blindProbabilityV2", 0) == 0 && std::fabs(s.blindAiSurrenderPct - 2.0f) < 0.01f) {
            s.blindAiSurrenderPct = 8.0f;
        }
        if (ReadInt(L"blindProbabilityV3", 0) == 0 && std::fabs(s.blindAiSurrenderPct - 8.0f) < 0.01f) {
            s.blindAiSurrenderPct = 4.0f;
        }
        s.blindRetreatPct = ReadFloat(L"blindRetreatPct", s.blindRetreatPct, kRetreatPctRange);
        s.blindRetreatS = ReadFloat(L"blindRetreatS", s.blindRetreatS, kRetreatRange);
        s.blindStackPct = ReadFloat(L"blindStackPct", s.blindStackPct, kBlindStackRange);
        s.blindGlancePct = ReadFloat(L"blindGlancePct", s.blindGlancePct, kGlancePctRange);
        s.blindEyeRadiusM = ReadFloat(L"blindEyeRadiusM", s.blindEyeRadiusM, kEyeRadiusRange);
        s.blindFaceConeDeg = ReadFloat(L"blindFaceConeDeg", s.blindFaceConeDeg, kFaceConeRange);
        s.blindSteadyGapS = ReadFloat(L"blindSteadyGapS", s.blindSteadyGapS, kSteadyGapRange);
        s.blindFalloffNearM = ReadFloat(L"blindFalloffNearM", s.blindFalloffNearM, kFalloffNearRange);
        s.blindFalloffFarPct = ReadFloat(L"blindFalloffFarPct", s.blindFalloffFarPct, kFalloffFarRange);
        s.blindPanicMinM = ReadFloat(L"blindPanicMinM", s.blindPanicMinM, kPanicDistRange);
        s.blindPanicMaxM = ReadFloat(L"blindPanicMaxM", s.blindPanicMaxM, kPanicDistRange);
        s.blindEyeHeightM = ReadFloat(L"blindEyeHeightM", s.blindEyeHeightM, kEyeHeightRange);
        s.blindBodyHeightM = ReadFloat(L"blindBodyHeightM", s.blindBodyHeightM, kBodyHeightRange);
        s.blindMinIntervalS = ReadFloat(L"blindMinIntervalS", s.blindMinIntervalS, kMinIntervalRange);
        s.blindGlanceWindowS = ReadFloat(L"blindGlanceWindowS", s.blindGlanceWindowS, kGlanceWindowRange);
        s.blindAdaptAfterS = ReadFloat(L"blindAdaptAfterS", s.blindAdaptAfterS, kAdaptAfterRange);
        s.blindAdaptWindowS = ReadFloat(L"blindAdaptWindowS", s.blindAdaptWindowS, kAdaptWindowRange);
        s.soundLightSwitch = ReadInt(L"soundLightSwitch", s.soundLightSwitch) != 0;
        s.soundBlindCry = ReadInt(L"soundBlindCry", s.soundBlindCry) != 0;
        s.soundBackShout = ReadInt(L"soundBackShout", s.soundBackShout) != 0;
        s.soundDropWeapon = ReadInt(L"soundDropWeapon", s.soundDropWeapon) != 0;
        LoadBehaviors(L"visible", s.visibleBehaviors);
        LoadBehaviors(L"nvg", s.nvgBehaviors);
        s.behaviorsAtStart = ReadInt(L"behaviorsAtStart", s.behaviorsAtStart) != 0;
        s.debugLog = ReadInt(L"debugLog", s.debugLog) != 0;
        Guns_Load(g_settingsFile);
    }
    ResetMissionState();
}

// The loader reports every step of a slider drag.
void SaveOption(const DK2ML_Option* option, void*)
{
    if (option->type == DK2ML_OPTION_FLOAT || option->type == DK2ML_OPTION_INT) {
        Settings_SaveSoon();
    } else {
        Settings_Save();
    }
}

// Copies a legacy settings file over this version's settings file and reloads it.
void ImportSettings(const std::wstring& source, const char* description)
{
    if (source.empty() || g_settingsFile.empty()) {
        return;
    }
    if (GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES) {
        g_api->Log("settings: nothing to copy, no %ls", source.c_str());
        return;
    }
    if (!CopyFileW(source.c_str(), g_settingsFile.c_str(), FALSE)) {
        g_api->Log("settings: couldn't copy %ls into %ls (error %lu)", source.c_str(), g_settingsFile.c_str(),
                   GetLastError());
        return;
    }
    LoadSettings();
    Settings_Save(); // also writes the keys the legacy file doesn't have
    DebugLog("settings: copied %s into %ls", description, g_settingsFile.c_str());
}

void OnImportPreviousLightBlind(const DK2ML_Option*, void*)
{
    ImportSettings(g_previousLightBlindSettingsFile, "the previous Light Blind settings");
}

void OnImportOriginal(const DK2ML_Option*, void*)
{
    ImportSettings(g_originalSettingsFile, "the original settings");
}

void AddOption(DK2ML_OptionType type, const char* label, const char* tooltip, void* value, float min = 0.0f,
               float max = 0.0f, const char* format = nullptr)
{
    DK2ML_Option option = {sizeof(DK2ML_Option), type, label, tooltip, value, min, max, format};
    option.onChange = SaveOption;
    g_api->AddOption(&option);
}

void AddHeader(const char* label)
{
    DK2ML_Option header = {sizeof(DK2ML_Option), DK2ML_OPTION_HEADER, label};
    g_api->AddOption(&header);
}

void AddButton(const char* label, const char* tooltip, void (*onChange)(const DK2ML_Option*, void*))
{
    DK2ML_Option button = {sizeof(DK2ML_Option), DK2ML_OPTION_BUTTON, label, tooltip, &g_buttonPlaceholder};
    button.onChange = onChange;
    g_api->AddOption(&button);
}

void AddColorOptions(const char* tooltip, int* color, int* red, int* green, int* blue)
{
    const char* colorNames[kColorPresetCount]; // the loader copies them
    for (int i = 0; i < kColorPresetCount; ++i) {
        colorNames[i] = kColorPresets[i].name;
    }

    DK2ML_Option choice = {sizeof(DK2ML_Option), DK2ML_OPTION_CHOICE, "Color", tooltip, color};
    choice.choices = colorNames;
    choice.choiceCount = kColorPresetCount;
    choice.onChange = SaveOption;
    g_api->AddOption(&choice);

    AddOption(DK2ML_OPTION_INT, "Custom color: red", "Used when Color is Custom", red, 0, 255);
    AddOption(DK2ML_OPTION_INT, "Custom color: green", "Used when Color is Custom", green, 0, 255);
    AddOption(DK2ML_OPTION_INT, "Custom color: blue", "Used when Color is Custom", blue, 0, 255);
}

void AddStyleOptions(const char* header, LaserStyle& style)
{
    AddHeader(header);
    AddColorOptions("The beam's and the dot's color", &style.color, &style.red, &style.green, &style.blue);
    AddOption(DK2ML_OPTION_FLOAT, "Beam thickness", "The beam's width, relative to the game's", &style.thickness,
              kThicknessRange.min, kThicknessRange.max, "%.2fx");
    AddOption(DK2ML_OPTION_FLOAT, "Beam strength", "How opaque the beam is, relative to the game's", &style.strength,
              kStrengthRange.min, kStrengthRange.max, "%.2fx");
    AddOption(DK2ML_OPTION_FLOAT, "Dot brightness", "How bright the dot's light is, relative to the game's; 0 hides it",
              &style.dotBrightness, kDotRange.min, kDotRange.max, "%.2fx");
    AddOption(DK2ML_OPTION_FLOAT, "Dot size", "The dot's size, relative to the game's", &style.dotSize,
              kDotSizeRange.min, kDotSizeRange.max, "%.2fx");
}

void AddLightStyleOptions(const char* header, LightStyle& style)
{
    AddHeader(header);
    AddColorOptions("The light's color", &style.color, &style.red, &style.green, &style.blue);
    AddOption(DK2ML_OPTION_FLOAT, "Brightness", "How bright the light is; the maps' own spot lights are about 1 to 2.5",
              &style.brightness, kBrightnessRange.min, kBrightnessRange.max, "%.2f");
    AddOption(DK2ML_OPTION_FLOAT, "Range", "How far the light reaches", &style.rangeM, kLightRange.min, kLightRange.max,
              "%.1f m");
    AddOption(DK2ML_OPTION_FLOAT, "Beam width", "The light cone's full width", &style.widthDeg, kWidthRange.min,
              kWidthRange.max, "%.0f deg");
    AddOption(DK2ML_OPTION_FLOAT, "Flicker", "A subtle variation in brightness; 0 = constant", &style.flicker,
              kFlickerRange.min, kFlickerRange.max, "%.1fx");
    AddOption(DK2ML_OPTION_BOOL, "Lens glow", "A glow at the light, so a trooper with the light on stands out",
              &style.glow);
    AddOption(DK2ML_OPTION_FLOAT, "Glow size", "The lens glow's size", &style.glowSize, kGlowSizeRange.min,
              kGlowSizeRange.max, "%.2fx");
    AddOption(DK2ML_OPTION_FLOAT, "Glow seen within",
              "How far off the beam's direction the camera still sees the glow, as with a real lens; 180 = from "
              "everywhere. The stock camera looks mostly down, so small angles rarely show it",
              &style.glowAngleDeg, kGlowAngleRange.min, kGlowAngleRange.max, "%.0f deg");
    AddOption(DK2ML_OPTION_BOOL, "Beam cone", "A visible cone of light from the lens, stopping at walls", &style.cone);
    AddOption(DK2ML_OPTION_FLOAT, "Cone length", "How far the visible cone reaches (at most to the wall)",
              &style.coneLengthM, kConeLengthRange.min, kConeLengthRange.max, "%.1f m");
    AddOption(DK2ML_OPTION_FLOAT, "Cone strength", "How bright the visible cone is", &style.coneStrength,
              kConeStrengthRange.min, kConeStrengthRange.max, "%.2fx");
}

void AddBehaviorOptions(const char* header, Behaviors& b)
{
    AddHeader(header);
    AddOption(DK2ML_OPTION_BOOL, "Behavior on lasers", "Troopers strobe their laser, or keep it on, while engaging",
              &b.onLaser);
    AddOption(DK2ML_OPTION_BOOL, "Behavior on lights", "Troopers strobe their light, or keep it on, while engaging",
              &b.onLight);
    DK2ML_Option mode = {sizeof(DK2ML_Option), DK2ML_OPTION_CHOICE, "Behavior mode",
                         "Auto: picks Strobe or Random strobe each time a trooper engages. Smart auto: steady for one "
                         "far target, strobe/random for multiple or close targets. Steady on: stays on while "
                         "engaging. Strobe: fixed-rate blink. Random strobe: varies the blink rate each cycle",
                         &b.mode};
    mode.choices = kBehaviorModeNames;
    mode.choiceCount = kBehaviorModeCount;
    mode.onChange = SaveOption;
    g_api->AddOption(&mode);
    AddOption(DK2ML_OPTION_BOOL, "Only if the laser/light is already on",
              "Only lasers and lights already switched on take part. Off: engaging lights up ones switched off too",
              &b.onlyIfOn);
    AddOption(DK2ML_OPTION_BOOL, "Start when aiming at a seen enemy",
              "Engaging starts when a trooper aims at an enemy it can see, before the first shot. Off: shots only",
              &b.engageOnAim);
    AddOption(DK2ML_OPTION_FLOAT, "Aim held for",
              "How long a trooper must keep aiming at an enemy it sees before it counts: sweeping past one doesn't",
              &b.aimSettleS, kSettleRange.min, kSettleRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_FLOAT, "Keep the behavior after", "How long engaging lasts after the last shot or sighting",
              &b.holdS, kHoldRange.min, kHoldRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_BOOL, "Start when an enemy fires nearby",
              "Also start the behavior when an enemy fires within the radius below, even if this trooper is not aiming "
              "or shooting",
              &b.defendOnNearbyFire);
    AddOption(DK2ML_OPTION_FLOAT, "Nearby fire radius", "Distance within which enemy gunfire triggers the behavior",
              &b.defendRadiusM, kDefendRadiusRange.min, kDefendRadiusRange.max, "%.0f m");
    AddOption(DK2ML_OPTION_FLOAT, "Strobe speed", "Blinks per second in Strobe mode", &b.strobeHz, kStrobeRange.min,
              kStrobeRange.max, "%.1f Hz");
    AddOption(DK2ML_OPTION_FLOAT, "Random strobe min speed",
              "Minimum blink rate in Random strobe mode", &b.strobeRandomMinHz, kRandomStrobeRange.min,
              kRandomStrobeRange.max, "%.1f Hz");
    AddOption(DK2ML_OPTION_FLOAT, "Random strobe max speed",
              "Maximum blink rate in Random strobe mode", &b.strobeRandomMaxHz, kRandomStrobeRange.min,
              kRandomStrobeRange.max, "%.1f Hz");
}

void AddOptions()
{
    AddHeader("Light Blind - Tactical Dazzle");
    AddOption(DK2ML_OPTION_KEY, "Toggle lasers",
              "Turns the lasers in view on or off: IR with night vision on, visible with it off. With Per-trooper "
              "lasers: the selected trooper's, Shift for the whole team (none if the key is Shift itself)",
              &g_settings.toggleKey);
    AddOption(DK2ML_OPTION_KEY, "Toggle lights",
              "Turns the tactical lights on or off, seen with and without night vision. With Per-trooper lasers and "
              "lights: the selected trooper's, Shift for the whole team",
              &g_settings.lightToggleKey);
    AddOption(DK2ML_OPTION_BOOL, "Per-trooper lasers and lights",
              "Laser and light on/off buttons in each trooper's right-click menu, and the keys work per trooper. "
              "Choices last for the mission",
              &g_settings.perUnitLasers);
    AddOption(DK2ML_OPTION_BOOL, "Visible lasers on at mission start",
              "Missions start with visible lasers on. Off: turn them on with the key or per trooper",
              &g_settings.visibleAtStart);
    AddOption(DK2ML_OPTION_BOOL, "IR lasers on at mission start",
              "Missions start with IR lasers on, as in the stock game. Off: turn them on with the key or per trooper",
              &g_settings.irLaserAtStart);

    AddHeader("Laser position");
    AddOption(DK2ML_OPTION_FLOAT, "Above / below barrel",
              "Raises or lowers the beam and the dot: up is positive, down negative. For guns without their own "
              "position (set per gun in the Esc menu's window)",
              &g_settings.heightCm, kHeightRange.min, kHeightRange.max, "%.1f cm");
    AddOption(DK2ML_OPTION_FLOAT, "Start behind muzzle",
              "Starts the beam further back along the gun. For guns without their own position", &g_settings.backCm,
              kBackRange.min, kBackRange.max, "%.1f cm");
    AddOption(DK2ML_OPTION_FLOAT, "Left / right of barrel",
              "Moves the beam and the dot sideways: right is positive, left negative. For guns without their own "
              "position",
              &g_settings.sideCm, kSideRange.min, kSideRange.max, "%.1f cm");

    AddStyleOptions("Visible lasers (without night vision)", g_settings.visible);
    AddStyleOptions("IR lasers (with night vision)", g_settings.nvg);

    AddHeader("Tactical lights");
    AddOption(DK2ML_OPTION_BOOL, "Lights on at mission start",
              "Missions start with lights on. Off: turn them on with the key or per trooper", &g_settings.lightAtStart);
    AddOption(DK2ML_OPTION_BOOL, "Walls block the lights",
              "Lights cast shadows, so they don't shine through walls. Costs some performance on maps with many "
              "shadowed lights",
              &g_settings.lightShadows);
    AddOption(DK2ML_OPTION_BOOL, "Assault-based light delay",
              "Tactical lights take a moment to switch on; higher Assault Shooting skill and rank make it faster",
              &g_settings.lightDelayBySkill);
    AddOption(DK2ML_OPTION_FLOAT, "Slowest light-on delay",
              "Light-on delay for the lowest Assault Shooting skill (0 = instant)",
              &g_settings.lightDelaySlowS, kLightDelayRange.min, kLightDelayRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_FLOAT, "Fastest light-on delay",
              "Light-on delay for the highest Assault Shooting skill (0 = instant)",
              &g_settings.lightDelayFastS, kLightDelayRange.min, kLightDelayRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_BOOL, "Auto beam focus",
              "Automatically narrow the beam and extend its range for distant visible targets; keeps the wide beam "
              "up close or when no target is visible",
              &g_settings.lightAutoFocus);
    AddOption(DK2ML_OPTION_FLOAT, "Focus distance",
              "Minimum distance to a visible target for automatic focused beam",
              &g_settings.lightFocusDistanceM, kFocusDistanceRange.min, kFocusDistanceRange.max, "%.0f m");
    AddOption(DK2ML_OPTION_BOOL, "Strobe thermal limit",
              "Continuous tactical-light strobing heats up the light; once overheated, strobing is disabled and the "
              "light falls back to steady on until it cools. Steady light and lasers are unaffected",
              &g_settings.strobeHeatEnabled);
    AddOption(DK2ML_OPTION_FLOAT, "Strobe heat capacity",
              "Seconds of continuous tactical-light strobing from cold before the light overheats",
              &g_settings.strobeHeatMaxS, kStrobeHeatRange.min, kStrobeHeatRange.max, "%.1f s");
    AddOption(DK2ML_OPTION_FLOAT, "Strobe cooling time",
              "Seconds for a fully overheated light to cool back to cold while not strobing; strobing returns at 35% "
              "heat",
              &g_settings.strobeCoolS, kStrobeCoolRange.min, kStrobeCoolRange.max, "%.1f s");
    AddOption(DK2ML_OPTION_FLOAT, "Light above / below barrel",
              "Raises or lowers the light: up is positive, down negative. For guns without their own light position "
              "(set per gun in the Esc menu's window)",
              &g_settings.lightHeightCm, kHeightRange.min, kHeightRange.max, "%.1f cm");
    AddOption(DK2ML_OPTION_FLOAT, "Light behind muzzle",
              "Moves the light back along the gun. For guns without their own light position", &g_settings.lightBackCm,
              kBackRange.min, kBackRange.max, "%.1f cm");
    AddOption(DK2ML_OPTION_FLOAT, "Light left / right of barrel",
              "Moves the light sideways: right is positive, left negative. For guns without their own light position",
              &g_settings.lightSideCm, kSideRange.min, kSideRange.max, "%.1f cm");
    AddLightStyleOptions("Light style", g_settings.light);

    // Original era's Lights and Lasers settings end here; Light Blind additions are grouped below.
    AddHeader("Engagement behavior");
    AddOption(
        DK2ML_OPTION_BOOL, "Engagement behavior on at mission start",
        "Troopers start with the engagement behavior on. Off: turn it on per trooper in the right-click menu (with "
        "Per-trooper lasers and lights)",
        &g_settings.behaviorsAtStart);
    AddBehaviorOptions("Engagement behavior without night vision", g_settings.visibleBehaviors);
    AddBehaviorOptions("Engagement behavior with night vision", g_settings.nvgBehaviors);

    AddHeader("Light blinding");
    AddOption(DK2ML_OPTION_FLOAT, "Light blinds",
              "How long an enemy stays stunned when the beam runs across its eyes and it looks into the light (the "
              "state a flashbang puts enemies in); 0 = off. Walls block it and a turned back doesn't count. A steady "
              "light dazzles once per exposure; the Engagement behavior's Strobe keeps re-dazzling. Strobe light in "
              "view without the beam on the eyes (a glance) gives the share set below",
              &g_settings.blindS, kBlindRange.min, kBlindRange.max, "%.2f s");
    DK2ML_Option algorithm = {sizeof(DK2ML_Option), DK2ML_OPTION_CHOICE, "Blind algorithm",
                               "Classic: uses the standard blind formula. Realistic: adds daytime roof and outdoor "
                               "rules, summed multi-light illuminance, auto-focus center boost, dark-adaptation first "
                               "flash, close-range afterimage, center gaze and light color factors; falls back to "
                               "Classic if roof data is unavailable",
                               &g_settings.blindAlgorithm};
    algorithm.choices = kBlindAlgorithmNames;
    algorithm.choiceCount = kBlindAlgorithmCount;
    algorithm.onChange = SaveOption;
    g_api->AddOption(&algorithm);
    AddOption(DK2ML_OPTION_FLOAT, "Glance blind time",
              "A glance (strobe in view, beam off the eyes) lasts this percent of a direct eye hit's blind",
              &g_settings.blindGlancePct, kGlancePctRange.min, kGlancePctRange.max, "%.0f %%");
    AddOption(DK2ML_OPTION_INT, "Glance targets per flash",
              "How many humans at most a strobe light seen in view (a glance: light in the cone, beam not on the "
              "eyes) dazzles at once, per the glance window below; 0 = no limit. Direct eye hits are not limited",
              &g_settings.blindGlanceMax, kGlanceMaxRange.min, kGlanceMaxRange.max, "%.0f");
    AddOption(DK2ML_OPTION_FLOAT, "Extra blind per extra light %",
              "Percent extra blind time for each additional trooper light actually dazzling the same target; 0 = off, "
              "total capped at 3x; only lights covering the target count",
              &g_settings.blindStackPct, kBlindStackRange.min, kBlindStackRange.max, "%.0f %%");

    AddHeader("Light blinding - teammates");
    AddOption(DK2ML_OPTION_BOOL, "Light blinds teammates",
              "Also dazzle the player's own troopers; off: the light only blinds enemies, like the flashbang "
              "(friendly fire off)", &g_settings.blindTeammates);
    AddOption(DK2ML_OPTION_BOOL, "Teammates wear goggles",
              "When teammates are blinded: they wear eye protection, ignore glances and take half the time from a "
              "direct eye hit; off: teammates are dazzled exactly like enemies", &g_settings.blindGoggles);

    AddHeader("Light blinding - reactions");
    AddOption(DK2ML_OPTION_BOOL, "Alert enemies lit from behind",
              "A light that covers an enemy's turned back alerts it: it turns and investigates the light; off: only a "
              "face hit dazzles it", &g_settings.blindBackAlert);
    AddOption(DK2ML_OPTION_FLOAT, "Shout chance",
              "Percent chance that a newly dazzled human plays a shout (one of two blind cries at random), rolled once "
              "per new exposure; global cooldown 2.5 s, 8 s per enemy; 0 = silent",
              &g_settings.blindShout, kShoutRange.min, kShoutRange.max, "%.0f %%");
    AddOption(DK2ML_OPTION_BOOL, "Drop weapon shout",
              "The flashing trooper automatically shouts 'Drop your weapon!' when their light hits an enemy within 10 "
              "m with clear line of sight; the same trooper waits 2 s between shouts and one shout covers their new "
              "hits for 1.2 s. Direct or glance, skips surrendered or already stunned enemies; doubles that enemy's "
              "surrender chance. Off: no command",
              &g_settings.blindDropWeapon);
    AddOption(DK2ML_OPTION_FLOAT, "Back-alert shout chance",
              "Percent chance that an enemy newly alerted by a light on its turned back plays a shout (one of three "
              "voice clips at random), rolled once per new exposure; 0 = silent",
              &g_settings.blindBackShout, kShoutRange.min, kShoutRange.max, "%.0f %%");
    AddOption(DK2ML_OPTION_FLOAT, "AI surrender on blind chance",
              "Percent chance that a regular enemy dazzled on a new exposure gives up at once and becomes arrestable; "
              "a Drop your weapon shout uses 2x this chance; 0 = off. Arrest targets (HVT) always surrender "
              "when dazzled",
              &g_settings.blindAiSurrenderPct, kAiSurrenderRange.min, kAiSurrenderRange.max, "%.0f %%");
    AddOption(DK2ML_OPTION_FLOAT, "Retreat after blind chance",
              "Percent chance that a regular enemy dazzled on a new exposure briefly flees after recovering; 0 = off. "
              "HVT and surrendered enemies are unaffected",
              &g_settings.blindRetreatPct, kRetreatPctRange.min, kRetreatPctRange.max, "%.0f %%");
    AddOption(DK2ML_OPTION_FLOAT, "Retreat duration",
              "How long a dazzled enemy keeps fleeing after its stun ends",
              &g_settings.blindRetreatS, kRetreatRange.min, kRetreatRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_FLOAT, "Adapt after continuous blind",
              "Continuous strobing of the same human for this long triggers visual adaptation: no new dazzle until the "
              "current stun ends plus the recovery window; 0 = off",
              &g_settings.blindAdaptAfterS, kAdaptAfterRange.min, kAdaptAfterRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_FLOAT, "Adaptation recovery window",
              "After adaptation triggers, the human cannot be dazzled again for this long after its current stun ends",
              &g_settings.blindAdaptWindowS, kAdaptWindowRange.min, kAdaptWindowRange.max, "%.2f s");

    AddHeader("Light blinding - advanced");
    AddOption(DK2ML_OPTION_FLOAT, "Glance budget window",
              "Glance targets per flash counts per this many seconds (a new window starts when it ends)",
              &g_settings.blindGlanceWindowS, kGlanceWindowRange.min, kGlanceWindowRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_FLOAT, "Eye hit radius",
              "Extra tolerance around the beam axis: if the eye point is within this distance of the beam, it also "
              "counts as a direct eye hit; usually leave at 0.3 m", &g_settings.blindEyeRadiusM,
              kEyeRadiusRange.min, kEyeRadiusRange.max, "%.2f m");
    AddOption(DK2ML_OPTION_FLOAT, "Facing cone",
              "The human must look within this angle of the light to be blinded; a turned back isn't",
              &g_settings.blindFaceConeDeg, kFaceConeRange.min, kFaceConeRange.max, "%.0f deg");
    AddOption(DK2ML_OPTION_FLOAT, "Steady light settles after",
              "A steady light on a face this long is one exposure: it dazzles once, then the human has adapted",
              &g_settings.blindSteadyGapS, kSteadyGapRange.min, kSteadyGapRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_FLOAT, "Full blind within",
              "Distance from the light where the blind is full strength; it shortens with distance beyond this",
              &g_settings.blindFalloffNearM, kFalloffNearRange.min, kFalloffNearRange.max, "%.1f m");
    AddOption(DK2ML_OPTION_FLOAT, "Blind left at range edge",
              "Percent of the blind left at the light's range edge (distance falloff); 100 = no falloff",
              &g_settings.blindFalloffFarPct, kFalloffFarRange.min, kFalloffFarRange.max, "%.0f %%");
    AddOption(DK2ML_OPTION_FLOAT, "Strobe re-dazzle interval",
              "Minimum time between two re-dazzles of the same human by a strobing light", &g_settings.blindMinIntervalS,
              kMinIntervalRange.min, kMinIntervalRange.max, "%.2f s");
    AddOption(DK2ML_OPTION_FLOAT, "Eye height fallback",
              "Eye height above the feet, used when the game's eye position can't be read", &g_settings.blindEyeHeightM,
              kEyeHeightRange.min, kEyeHeightRange.max, "%.2f m");
    AddOption(DK2ML_OPTION_FLOAT, "Glance body height",
              "Internal geometry tolerance: height above the feet of the body point the light cone has to cover for "
              "a glance; normally leave at 1.0 m", &g_settings.blindBodyHeightM, kBodyHeightRange.min,
              kBodyHeightRange.max, "%.2f m");

    AddHeader("Audio");
    AddOption(DK2ML_OPTION_BOOL, "Light switch sounds",
              "Play the click when a tactical light turns on or off and when automatic strobing starts or stops",
              &g_settings.soundLightSwitch);
    AddOption(DK2ML_OPTION_BOOL, "Blind cries", "Play an enemy cry when it is newly dazzled",
              &g_settings.soundBlindCry);
    AddOption(DK2ML_OPTION_BOOL, "Back-alert shouts",
              "Play an enemy shout when it is alerted by a light on its turned back", &g_settings.soundBackShout);
    AddOption(DK2ML_OPTION_BOOL, "Drop weapon shouts",
              "Play the trooper's Drop your weapon command when the automatic shout is issued",
              &g_settings.soundDropWeapon);

    AddHeader("Settings import");
    AddButton("Copy previous Light Blind settings",
              "Copies the previous Light Blind version's settings.ini (dk2ml\\dk2_visible_lasers\\light_blind\\settings.ini) "
              "into this version's settings file (dk2ml\\dk2_lightblind\\settings.ini) and reloads it",
              OnImportPreviousLightBlind);
    AddButton("Copy the original mod's settings",
              "Copies the original era's Lights and Lasers settings.ini (dk2ml\\dk2_visible_lasers\\settings.ini) into "
              "this version's settings file (dk2ml\\dk2_lightblind\\settings.ini) and reloads it",
              OnImportOriginal);

    AddHeader("Debug");
    AddOption(DK2ML_OPTION_BOOL, "Debug logging",
              "Write detailed Light Blind event logs to dk2ml.log (light hits, shouts, surrenders, replay saves). Off "
              "by default; errors and warnings are always logged",
              &g_settings.debugLog);
}

// --- hotkeys ---
struct Hotkey {
    int* key;
    bool light;
    bool wasDown;
    int bound; // the key wasDown belongs to
};

Hotkey g_hotkeys[] = {{&g_settings.toggleKey, false, false, 0}, {&g_settings.lightToggleKey, true, false, 0}};
bool g_capturing = false;

bool KeyDown(int vk)
{
    return vk > 0 && (GetAsyncKeyState(vk) & 0x8000) != 0;
}

// Ctrl/Alt held: someone else's combination.
bool Chord(int vk)
{
    return vk != VK_CONTROL && vk != VK_MENU && (KeyDown(VK_CONTROL) || KeyDown(VK_MENU));
}

bool CanToggle(int key)
{
    return game::MissionRunning() && !game::Editing() && !dk2ml::GameMenuOpen(g_api) && !game::ChatOpen() &&
           !Window_IsRebinding() && !Window_ImGuiWantsKeyboard() && !Chord(key);
}

void Toggle(int key, bool light)
{
    if (g_settings.perUnitLasers) {
        // Shift: the team, like the game's status keys. Not when the key is Shift itself.
        if (key != VK_SHIFT && KeyDown(VK_SHIFT)) {
            Units_ToggleAll(light);
        } else {
            Units_ToggleSelected(light);
        }
    } else {
        Kind kind = Units_KindInView(light);
        Units_SetAll(kind, !Settings_On(kind));
    }
}

void OnFrame(const DK2ML_Event*, void*)
{
    Blind_FlushFrame();
    Blind_RetreatFrame();
    Units_ReplayTick();
    Blind_AudioReplayTick();
    Lights_AudioReplayTick();
    Blind_SoundTick();
    bool capture = Window_WantsInput();
    if (capture != g_capturing && dk2ml::CaptureInput(g_api, capture)) {
        g_capturing = capture;
    }
    Window_Draw();
    if (g_dirty && GetTickCount() - g_lastChange >= kSaveDelayMs) {
        Settings_SaveNow();
    }

    // A just-rebound key is still held: it waits for its next press.
    for (Hotkey& hotkey : g_hotkeys) {
        int key = *hotkey.key;
        bool down = g_api->IsGameFocused() && KeyDown(key);
        if (key != hotkey.bound) {
            hotkey.bound = key;
            hotkey.wasDown = down;
        }
        if (down && !hotkey.wasDown && CanToggle(key)) {
            Toggle(key, hotkey.light);
        }
        hotkey.wasDown = down;
    }
}

void OnMapLoaded(const DK2ML_Event*, void*)
{
    ResetMissionState();
}

} // namespace

void DebugLog(const char* fmt, ...)
{
    if (!g_settings.debugLog || !g_api) {
        return;
    }
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    buffer[sizeof(buffer) - 1] = '\0';
    g_api->Log("%s", buffer);
}

void Settings_Save()
{
    if (g_settingsFile.empty()) {
        return;
    }

    const Settings& s = g_settings;
    SectionWriter out;
    out.Int(L"toggleKey", s.toggleKey);
    out.Int(L"perUnitLasers", s.perUnitLasers);
    out.Int(L"visibleAtStart", s.visibleAtStart);
    out.Float(L"heightCm", s.heightCm);
    out.Float(L"backCm", s.backCm);
    out.Float(L"sideCm", s.sideCm);
    SaveStyle(out, L"visible", s.visible);
    SaveStyle(out, L"nvg", s.nvg);
    out.Int(L"lightToggleKey", s.lightToggleKey);
    out.Int(L"lightAtStart", s.lightAtStart);
    out.Int(L"irLaserAtStart", s.irLaserAtStart);
    out.Int(L"lightShadows", s.lightShadows);
    out.Int(L"lightDelayBySkill", s.lightDelayBySkill);
    out.Float(L"lightDelaySlowS", s.lightDelaySlowS);
    out.Float(L"lightDelayFastS", s.lightDelayFastS);
    out.Int(L"lightAutoFocus", s.lightAutoFocus);
    out.Float(L"lightFocusDistanceM", s.lightFocusDistanceM);
    out.Int(L"strobeHeatEnabled", s.strobeHeatEnabled);
    out.Float(L"strobeHeatMaxS", s.strobeHeatMaxS);
    out.Float(L"strobeCoolS", s.strobeCoolS);
    out.Float(L"lightHeightCm", s.lightHeightCm);
    out.Float(L"lightBackCm", s.lightBackCm);
    out.Float(L"lightSideCm", s.lightSideCm);
    SaveLightStyle(out, L"light", s.light);
    out.Float(L"blindS", s.blindS);
    out.Int(L"blindAlgorithm", s.blindAlgorithm);
    out.Float(L"blindPanic", s.blindPanic);
    out.Float(L"blindGlanceMax", static_cast<float>(s.blindGlanceMax));
    out.Int(L"blindTeammates", s.blindTeammates);
    out.Int(L"blindGoggles", s.blindGoggles);
    out.Int(L"blindBackAlert", s.blindBackAlert);
    out.Float(L"blindShout", s.blindShout);
    out.Float(L"blindBackShout", s.blindBackShout);
    out.Int(L"blindDropWeapon", s.blindDropWeapon);
    out.Float(L"blindAiSurrenderPct", s.blindAiSurrenderPct);
    out.Float(L"blindRetreatPct", s.blindRetreatPct);
    out.Float(L"blindRetreatS", s.blindRetreatS);
    out.Float(L"blindStackPct", s.blindStackPct);
    out.Float(L"blindGlancePct", s.blindGlancePct);
    out.Float(L"blindEyeRadiusM", s.blindEyeRadiusM);
    out.Float(L"blindFaceConeDeg", s.blindFaceConeDeg);
    out.Float(L"blindSteadyGapS", s.blindSteadyGapS);
    out.Float(L"blindFalloffNearM", s.blindFalloffNearM);
    out.Float(L"blindFalloffFarPct", s.blindFalloffFarPct);
    out.Float(L"blindPanicMinM", s.blindPanicMinM);
    out.Float(L"blindPanicMaxM", s.blindPanicMaxM);
    out.Float(L"blindEyeHeightM", s.blindEyeHeightM);
    out.Float(L"blindBodyHeightM", s.blindBodyHeightM);
    out.Float(L"blindMinIntervalS", s.blindMinIntervalS);
    out.Float(L"blindGlanceWindowS", s.blindGlanceWindowS);
    out.Float(L"blindAdaptAfterS", s.blindAdaptAfterS);
    out.Float(L"blindAdaptWindowS", s.blindAdaptWindowS);
    out.Int(L"soundLightSwitch", s.soundLightSwitch);
    out.Int(L"soundBlindCry", s.soundBlindCry);
    out.Int(L"soundBackShout", s.soundBackShout);
    out.Int(L"soundDropWeapon", s.soundDropWeapon);
    out.Int(L"blindProbabilityV2", 1);
    out.Int(L"blindProbabilityV3", 1);
    SaveBehaviors(out, L"visible", s.visibleBehaviors);
    SaveBehaviors(out, L"nvg", s.nvgBehaviors);
    out.Int(L"behaviorsAtStart", s.behaviorsAtStart);
    out.Int(L"debugLog", s.debugLog);
    out.text += L'\0';
    WritePrivateProfileSectionW(kSection, out.text.c_str(), g_settingsFile.c_str());
    Guns_Save(g_settingsFile);
}

void Settings_SaveSoon()
{
    g_dirty = true;
    g_lastChange = GetTickCount();
}

void Settings_SaveNow()
{
    if (g_dirty) {
        g_dirty = false;
        Settings_Save();
    }
}

std::string Utf8(std::wstring_view text)
{
    int count =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(count, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(), count, nullptr, nullptr);
    return utf8;
}

int GenericModifier(int vk)
{
    switch (vk) {
    case VK_LSHIFT:
    case VK_RSHIFT: return VK_SHIFT;
    case VK_LCONTROL:
    case VK_RCONTROL: return VK_CONTROL;
    case VK_LMENU:
    case VK_RMENU: return VK_MENU;
    default: return vk;
    }
}

namespace {

uint32_t Rgb(int color, int red, int green, int blue)
{
    int index = std::clamp(color, 0, kColorPresetCount - 1);
    const ColorPreset& preset = kColorPresets[index];
    bool custom = index == kCustomColor;
    uint32_t r = static_cast<uint32_t>(custom ? red : preset.red);
    uint32_t g = static_cast<uint32_t>(custom ? green : preset.green);
    uint32_t b = static_cast<uint32_t>(custom ? blue : preset.blue);
    return (b << 16) | (g << 8) | r;
}

} // namespace

uint32_t StyleRgb(const LaserStyle& style)
{
    return Rgb(style.color, style.red, style.green, style.blue);
}

uint32_t StyleRgb(const LightStyle& style)
{
    return Rgb(style.color, style.red, style.green, style.blue);
}

bool& Settings_On(Kind kind)
{
    switch (kind) {
    case kVisibleLaser: return g_settings.visible.on;
    case kIrLaser: return g_settings.nvg.on;
    case kLight: return g_settings.light.on;
    default: return g_settings.behaviorsOn;
    }
}

bool Settings_AtStart(Kind kind)
{
    switch (kind) {
    case kVisibleLaser: return g_settings.visibleAtStart;
    case kIrLaser: return g_settings.irLaserAtStart;
    case kLight: return g_settings.lightAtStart;
    default: return g_settings.behaviorsAtStart;
    }
}

Behaviors& Settings_Behaviors(bool nvgView)
{
    return nvgView ? g_settings.nvgBehaviors : g_settings.visibleBehaviors;
}

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* api, const DK2ML_PluginInfo*)
{
    if (!api || api->structSize < offsetof(DK2ML_API, AddMenuButton)) {
        return 1; // older than API 1
    }

    g_api = api;
    game::api = api;
    LoadSettings();

    if (!dk2ml::ResolveAll(api)) {
        return 2;
    }
    if (!game::imgui::WidgetsResolved()) {
        api->Log("neither ImGui::Button nor ImGui::ButtonEx (or Separator/SeparatorEx) in this game build");
        return 2;
    }
    if (!Blind_SurrenderInit(api)) {
        api->Log("blind: couldn't hook Human_Server::Die; surrender disabled to avoid false arrest results");
    }
    Blind_LogStatus();
    if (!Lasers_Init(api) || !Lights_Init(api) || !Engagement_Init(api)) {
        Lasers_Disarm();
        return 3;
    }
    if (!Units_AddReplayData(api)) {
        DebugLog("per-trooper switches aren't kept in replays; they start from the start settings");
    }
    if (!Blind_AddReplayData(api)) {
        DebugLog("voice audio isn't kept in replays");
    }
    if (!Lights_AddReplayData(api)) {
        DebugLog("light switch audio isn't kept in replays");
    }
    if (!UnitButton_Init(api)) {
        api->Log("per-trooper buttons unavailable (Modloader API 4 or legacy wheel GUI needed); the toggle key still "
                 "works");
    }
    if (!dk2ml::On(api, DK2ML_EVENT_FRAME, OnFrame) || !dk2ml::On(api, DK2ML_EVENT_MAP_LOADED, OnMapLoaded)) {
        return 4;
    }

    AddOptions();
    MenuButton_Register(api);
    DebugLog("ready (%s, built %s; settings: %ls)", PLUGIN_VERSION, PLUGIN_BUILD_TIME,
             g_settingsFile.empty() ? L"none" : g_settingsFile.c_str());
    return 0;
}
