#include "render/overlay.hpp"

#include <cmath>
#include <cstdio>

#include "util/easing.hpp"

namespace argus::overlay {

namespace {
constexpr float kPi = 3.14159265f;

uint8_t a255(float a) {
    return static_cast<uint8_t>(clampf(a, 0.f, 1.f) * 255.f);
}
} // namespace

void drawCornerBrackets(Renderer& r, Rect2f box, float len, float thick, Rgba c) {
    const float l = std::min(len, std::min(box.w, box.h) * 0.5f);
    if (l <= 0.f) return;
    const Vec2f tl{box.left(), box.top()};
    const Vec2f tr{box.right(), box.top()};
    const Vec2f bl{box.left(), box.bottom()};
    const Vec2f br{box.right(), box.bottom()};
    r.drawLine(tl, {tl.x + l, tl.y}, thick, c);
    r.drawLine(tl, {tl.x, tl.y + l}, thick, c);
    r.drawLine(tr, {tr.x - l, tr.y}, thick, c);
    r.drawLine(tr, {tr.x, tr.y + l}, thick, c);
    r.drawLine(bl, {bl.x + l, bl.y}, thick, c);
    r.drawLine(bl, {bl.x, bl.y - l}, thick, c);
    r.drawLine(br, {br.x - l, br.y}, thick, c);
    r.drawLine(br, {br.x, br.y - l}, thick, c);
}

void drawMiniBrackets(Renderer& r, Rect2f box, float thick, Rgba c) {
    drawCornerBrackets(r, box, std::min(10.f, std::min(box.w, box.h) * 0.3f), thick, c);
}

void drawTargetOverlay(Renderer& r, const TargetVisual& v, double now,
                       const TargetingConfig& cfg, float hudScale) {
    if (v.alpha <= 0.01f || v.rect.w <= 1.f || v.rect.h <= 1.f) return;

    const float scale = std::max(0.6f, hudScale);
    const float thick = 2.f * scale;
    const Vec2f center = v.rect.center();
    const float tSec = static_cast<float>(now);
    const uint8_t A = a255(v.alpha);

    const Rgba accent = colors::kAccent.withAlpha(A);
    const Rgba dim = colors::kAccentDim.withAlpha(static_cast<uint8_t>(A * 0.65f));
    const Rgba hot = colors::kHot.withAlpha(A);

    // РҐРІРѕСЃС‚ (СЃР»РµРґ РїСЂРѕС€Р»РѕРіРѕ РїСѓС‚Рё) вЂ” РїРѕРґ РІСЃРµРј РѕСЃС‚Р°Р»СЊРЅС‹Рј.
    if (v.trail.size() > 1 && v.phase != TargetPhase::Lost) {
        for (size_t i = 1; i < v.trail.size(); ++i) {
            const float f = (float)i / (float)v.trail.size();
            r.drawLine(v.trail[i - 1], v.trail[i], 1.5f * scale,
                       colors::kAccent.withAlpha(static_cast<uint8_t>(A * 0.10f * f)));
        }
    }

    if (v.phase == TargetPhase::Locked) {
        // --- Р’РµРґРµРЅРёРµ: В«РґС‹С…Р°РЅРёРµВ» СЃРєРѕР±РѕРє + РїСѓР»СЊСЃ С†РµРЅС‚СЂР° ------------------------
        const float breathe = 1.08f + 0.03f * std::sin(tSec * 3.1f);
        drawCornerBrackets(r, v.rect.inflate(breathe),
                           std::min(v.rect.w, v.rect.h) * 0.34f, thick,
                           v.primary ? hot : accent);

        const float pulse = 2.2f + 0.9f * std::sin(tSec * 4.2f);
        r.fillRect(Rect2f{center.x - pulse * 0.5f, center.y - pulse * 0.5f, pulse, pulse},
                   accent);
        r.drawLine({center.x - 9.f * scale, center.y}, {center.x - 4.f * scale, center.y},
                   1.5f * scale, dim);
        r.drawLine({center.x + 4.f * scale, center.y}, {center.x + 9.f * scale, center.y},
                   1.5f * scale, dim);
        r.drawLine({center.x, center.y - 9.f * scale}, {center.x, center.y - 4.f * scale},
                   1.5f * scale, dim);
        r.drawLine({center.x, center.y + 4.f * scale}, {center.x, center.y + 9.f * scale},
                   1.5f * scale, dim);

        if (v.primary) {
            // Р“Р»Р°РІРЅР°СЏ С†РµР»СЊ: РїСѓРЅРєС‚РёСЂРЅРѕРµ РІСЂР°С‰Р°СЋС‰РµРµСЃСЏ РєРѕР»СЊС†Рѕ + РґСѓРіР° РєРѕРЅС„РёРґРµРЅСЃР°.
            const float ring = std::max(v.rect.w, v.rect.h) * 0.72f;
            const float rot = tSec * 0.9f;
            for (int s = 0; s < 4; ++s) {
                const float a0 = rot + (kPi / 2.f) * s;
                r.drawArc(center, ring, a0, a0 + 0.5f, 2.f * scale,
                           colors::kHot.withAlpha(static_cast<uint8_t>(A * 0.9f)));
            }
            // Р”СѓРіР° СѓРІРµСЂРµРЅРЅРѕСЃС‚Рё (conf) РІРѕРєСЂСѓРі С†РµРЅС‚СЂР°.
            r.drawArc(center, 16.f * scale, -kPi * 0.5f,
                      -kPi * 0.5f + kPi * 2.f * v.conf, 2.f * scale,
                      colors::kHot.withAlpha(static_cast<uint8_t>(A * 0.85f)));
            r.drawText("LOCKED", {v.rect.right(), v.rect.bottom() + 4.f},
                       (int)(13 * scale), hot, TextAnchor::Right);
        }

        // РўРµРі: TRK-### + РєРѕРЅС„РёРґРµРЅСЃ.
        char tag[48];
        std::snprintf(tag, sizeof(tag), "TRK-%03llu  %.0f%%",
                      (unsigned long long)(v.trackId % 1000), v.conf * 100.f);
        const Rect2f tagBg{v.rect.left(), v.rect.top() - 18.f * scale,
                           96.f * scale, 15.f * scale};
        r.fillRect(tagBg.inflate(1.12f), colors::kPanelBg.withAlpha(a255(v.alpha * 0.85f)));
        r.drawText(tag, {tagBg.x + 6.f, tagBg.y + 1.f}, (int)(12 * scale),
                   colors::kText.withAlpha(A), TextAnchor::Left);
    } else if (v.phase == TargetPhase::Acquiring) {
        // --- Р—Р°С…РІР°С‚: СЃРєРѕР±РєРё СЃС…РѕРґСЏС‚СЃСЏ СЃ С€РёСЂРѕРєРѕР№ Р·РѕРЅС‹ + СЃРєР°РЅ-Р»РёРЅРёРё + РїСЂРѕРіСЂРµСЃСЃ --
        const float t = clampf(
            (float)(v.phaseT / std::max(0.05, (double)cfg.acquireTime)), 0.f, 1.f);
        const float ease = anim::easeOutCubic(t);
        const Rect2f wide = v.rect.inflate(lerpf(3.2f, 1.15f, ease));
        const Rect2f box = v.rect.inflate(lerpf(1.6f, 1.06f, ease));
        drawCornerBrackets(r, box, std::min(box.w, box.h) * 0.36f, thick,
                           colors::kHot.withAlpha(
                               static_cast<uint8_t>(A * (0.4f + 0.6f * ease))));
        // РЎРєР°РЅРёСЂСѓСЋС‰РёРµ Р»РёРЅРёРё РІ С€РёСЂРѕРєРѕР№ Р·РѕРЅРµ.
        for (int i = 0; i < 3; ++i) {
            const float ph = (t + 0.33f * i) * 3.f;
            const float yy = wide.top() + wide.h * (ph - std::floor(ph));
            if (yy < wide.top() || yy > wide.bottom()) continue;
            r.drawLine({wide.left(), yy}, {wide.right(), yy}, 1.f * scale,
                       colors::kHot.withAlpha(static_cast<uint8_t>(A * 0.25f)));
        }
        // РџСЂРѕРіСЂРµСЃСЃ-РґСѓРіР°.
        const float ring = std::max(v.rect.w, v.rect.h) * 0.8f;
        r.drawArc(center, ring, -kPi * 0.5f, -kPi * 0.5f + kPi * 2.f * ease,
                  2.5f * scale, colors::kHot.withAlpha(A));
    } else {
        // --- РџРѕС‚РµСЂСЏ: СЃРєРѕР±РєРё СЂР°СЃС…РѕРґСЏС‚СЃСЏ, РІСЃС‘ РіР°СЃРЅРµС‚ ---------------------------
        const float t = clampf(
            (float)(v.phaseT / std::max(0.05, (double)cfg.lostTime)), 0.f, 1.f);
        const Rect2f box = v.rect.inflate(lerpf(1.1f, 1.9f, t));
        drawCornerBrackets(r, box, std::min(box.w, box.h) * 0.3f, thick,
                           colors::kWarn.withAlpha(static_cast<uint8_t>(A * (1.f - t))));
        r.drawText("LOST", {box.right(), box.top() - 20.f * scale},
                   (int)(13 * scale),
                   colors::kWarn.withAlpha(static_cast<uint8_t>(A * (1.f - t))),
                   TextAnchor::Right);
    }
}

void drawHud(Renderer& r, const HudInfo& info, float hudScale) {
    const float scale = std::max(0.6f, hudScale);
    const int pxSmall = (int)(12 * scale);

    const int w = r.outputWidth();
    const float barH = 30.f * scale;
    r.fillRect(Rect2f{0, 0, (float)w, barH}, colors::kPanelBg);
    r.fillRect(Rect2f{0, barH - 1, (float)w, 1.f}, colors::kBorder);

    // Р›РѕРіРѕС‚РёРї + РІРµСЂСЃРёСЏ.
    r.fillRect(Rect2f{12, 7 * scale, 4.f * scale, 16 * scale}, colors::kAccent);
    char line[192];
    std::snprintf(line, sizeof(line), "ARGUS v%s", "0.1");
    r.drawText(line, {24, 6}, pxSmall, colors::kAccent, TextAnchor::Left);

    // Р РµР¶РёРј / РєР°РјРµСЂР° / Р»СЋРґРё.
    std::snprintf(line, sizeof(line), "MODE:%s   CAM:%s   PEOPLE:%d",
                  info.mode.c_str(), info.cameraName.c_str(), info.peopleCount);
    r.drawText(line, {110.f * scale, 6}, pxSmall, colors::kText, TextAnchor::Left);

    // FPS СЃР»РµРІР°-С†РµРЅС‚СЂ.
    std::snprintf(line, sizeof(line), "FPS:%.0f", info.fps);
    r.drawText(line, {340.f * scale, 6}, pxSmall, colors::kTextDim, TextAnchor::Left);

    // РЎС‚Р°С‚СѓСЃ РґРµС‚РµРєС‚РѕСЂР° СЃРїСЂР°РІР°.
    const char* state = info.serverOnline ? "ONLINE" : "OFFLINE";
    const Rgba stateColor = info.serverOnline ? colors::kAccent : colors::kWarn;
    std::snprintf(line, sizeof(line), "%s  %s  %.0fms", state,
                  info.backend.c_str(), info.serverLatencyMs);
    const Vec2f sz = r.measureText(line, pxSmall);
    r.drawText(line, {(float)w - sz.x - 12.f, 6}, pxSmall, stateColor, TextAnchor::Left);
    // РРЅРґРёРєР°С‚РѕСЂ-С‚РѕС‡РєР°.
    r.fillRect(Rect2f{(float)w - sz.x - 12.f - 10.f, 8, 5.f, 5.f}, stateColor);

    if (!info.note.empty()) {
        const Vec2f nsz = r.measureText(info.note, pxSmall);
        r.drawText(info.note, {(float)w - nsz.x - 12.f, 8 + 14 * scale}, pxSmall,
                   colors::kTextDim, TextAnchor::Left);
    }
}

void drawNoSignal(Renderer& r, Rect2f tile, const std::string& name, float hudScale) {
    const float scale = std::max(0.6f, hudScale);
    r.fillRect(tile, colors::kBg);
    r.drawRect(tile.inflate(1.f), 1.f, colors::kFrame);
    const Vec2f c = tile.center();
    r.drawText("NO SIGNAL", {c.x, c.y - 8.f}, (int)(13 * scale), colors::kWarn,
               TextAnchor::Center);
    if (!name.empty()) {
        r.drawText(name, {c.x, c.y + 10.f}, (int)(11 * scale), colors::kTextDim,
                   TextAnchor::Center);
    }
}

} // namespace argus
