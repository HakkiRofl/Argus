#pragma once
// РћРІРµСЂР»РµР№ РЅР°РІРµРґРµРЅРёСЏ: РІСЃСЏ В«РєСЂР°СЃРѕС‚Р°В» РїСЂРёС†РµР»РёРІР°РЅРёСЏ (brackets, РґСѓРіРё, РјСѓС€РєР°, С…РІРѕСЃС‚С‹).
// Р Р°Р±РѕС‚Р°РµС‚ РІ Р­РљР РђРќРќР«РҐ РєРѕРѕСЂРґРёРЅР°С‚Р°С… вЂ” РјР°РїРїРёРЅРі РєР°РґСЂРѕРІ РєР°РјРµСЂ РґРµР»Р°РµС‚ Application.

#include <string>
#include <vector>

#include "render/color.hpp"
#include "render/renderer.hpp"
#include "sentinel/config.hpp"
#include "targeting/targeting.hpp"

namespace argus::overlay {

/// Р­РєСЂР°РЅРЅРѕРµ СЃРѕСЃС‚РѕСЏРЅРёРµ РѕРґРЅРѕР№ С†РµР»Рё (СѓР¶Рµ СЃРїСЂРѕРµС†РёСЂРѕРІР°РЅРѕ РёР· РєРѕРѕСЂРґРёРЅР°С‚ РєР°РјРµСЂС‹).
struct TargetVisual {
    uint64_t trackId = 0;
    Rect2f rect{};            ///< СЂР°РјРєР° (РїСЂСѓР¶РёРЅРЅР°СЏ)
    float alpha = 1.f;
    TargetPhase phase = TargetPhase::Acquiring;
    double phaseT = 0.0;
    bool primary = false;
    float conf = 0.f;
    std::vector<Vec2f> trail;  ///< СЌРєСЂР°РЅРЅС‹Р№ С…РІРѕСЃС‚
};

/// РџРѕР»РЅС‹Р№ РѕРІРµСЂР»РµР№ С†РµР»Рё: brackets + РјСѓС€РєР° + РїРѕРґРїРёСЃСЊ + С…РІРѕСЃС‚.
void drawTargetOverlay(Renderer& r, const TargetVisual& v, double now,
                       const TargetingConfig& cfg, float hudScale);

/// РЈРіР»РѕРІС‹Рµ L-СЃРєРѕР±РєРё (РєР»РёРї РїРѕ СЂР°РґРёСѓСЃСѓ).
void drawCornerBrackets(Renderer& r, Rect2f box, float len, float thick, Rgba c);

/// РњРёРЅРё-СЃРєРѕР±РєРё РґР»СЏ РјР°Р»РµРЅСЊРєРёС… С‚Р°Р№Р»РѕРІ В«СЃС‚РµРЅС‹ Р»СЋРґРµР№В».
void drawMiniBrackets(Renderer& r, Rect2f box, float thick, Rgba c);

/// РРЅС„РѕСЂРјР°С†РёСЏ РґР»СЏ HUD.
struct HudInfo {
    std::string mode;
    std::string cameraName;
    double fps = 0;
    int camCount = 0;
    int peopleCount = 0;
    std::string backend;
    double serverLatencyMs = 0;
    bool serverOnline = false;
    std::string note;
};

/// Р’РµСЂС…РЅРёР№ HUD-Р±Р°СЂ.
void drawHud(Renderer& r, const HudInfo& info, float hudScale);

/// РџР»Р°С€РєР° В«РЅРµС‚ РёСЃС‚РѕС‡РЅРёРєР°В» РґР»СЏ С‚Р°Р№Р»Р°.
void drawNoSignal(Renderer& r, Rect2f tile, const std::string& name, float hudScale);

} // namespace argus
