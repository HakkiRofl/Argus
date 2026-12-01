#pragma once
// Палитра Argus: «тактический» HUD. Все цвета — в одном месте.

#include <cstdint>

#include <SDL.h>

namespace argus {

struct Rgba {
    uint8_t r = 255, g = 255, b = 255, a = 255;
    constexpr Rgba() = default;
    constexpr Rgba(uint8_t rr, uint8_t gg, uint8_t bb, uint8_t aa = 255)
        : r(rr), g(gg), b(bb), a(aa) {}

    [[nodiscard]] constexpr SDL_Color toSdl() const { return SDL_Color{r, g, b, a}; }

    [[nodiscard]] constexpr Rgba withAlpha(uint8_t aa) const { return {r, g, b, aa}; }
    [[nodiscard]] constexpr Rgba mul(float f) const {
        const auto c = [](float v) {
            return static_cast<uint8_t>(v > 255.f ? 255.f : v);
        };
        return {c(r * f), c(g * f), c(b * f), a};
    }
};

namespace colors {
constexpr Rgba kAccent{64, 235, 178};       // бирюзовый «прицел»
constexpr Rgba kAccentDim{28, 110, 92};
constexpr Rgba kWarn{255, 96, 96};
constexpr Rgba kHot{255, 196, 64};
constexpr Rgba kInfo{96, 165, 255};
constexpr Rgba kText{224, 238, 247};
constexpr Rgba kTextDim{138, 154, 170};
constexpr Rgba kBg{10, 13, 18};
constexpr Rgba kFrame{34, 44, 58};
constexpr Rgba kPanelBg{12, 16, 22, 216};
constexpr Rgba kBorder{60, 78, 96};
constexpr Rgba kGrid{26, 36, 46};
constexpr Rgba kWhite{255, 255, 255};
} // namespace colors

} // namespace argus