#pragma once
// Планарный YUV 4:2:0 (I420) и конвертации из форматов камер.
// Внутренний «пиксельный» формат Argus: в него декодируется JPEG (libjpeg-turbo)
// и в него же конвертируются несжатые форматы USB-камер (NV12/YUY2).

#include <cstdint>
#include <vector>

#include "sentinel/types.hpp"

namespace argus::yuv {

/// Планарное изображение 4:2:0: Y (w*h), U (cw*ch), V (cw*ch), cw=(w+1)/2, ch=(h+1)/2.
struct Image420 {
    int w = 0;
    int h = 0;
    std::vector<uint8_t> y, u, v;

    void alloc(int width, int height);
    [[nodiscard]] bool empty() const { return w <= 0 || h <= 0 || y.empty(); }
    [[nodiscard]] size_t bytes() const {
        return y.size() + u.size() + v.size();
    }

    /// Указатели/шаги плоскостей (для turbojpeg/SDL_UpdateTextureYUV).
    void planes(uint8_t* p[3], int st[3]) const;

    /// Плоскости как const-указатели.
    void planes(const uint8_t* p[3], int st[3]) const;
};

/// Цвет в BT.601 limited range (как в JPEG/MJPEG).
struct Color {
    uint8_t y = 16;
    uint8_t u = 128;
    uint8_t v = 128;
    [[nodiscard]] static Color fromRgb255(int r, int g, int b);
};

/// Заливка прямоугольника (координаты обрезаются по кадру).
void fillRect(Image420& img, int x, int y, int w, int h, Color c);
void fillCircle(Image420& img, float cx, float cy, float r, Color c);

/// NV12 (Y плоскость + чередованный UV) -> 4:2:0.
void nv12To420(const uint8_t* src, int srcStride, int w, int h, Image420& dst);

/// YUY2 (макропиксель [Y0 U Y1 V]) -> 4:2:0.
void yuy2To420(const uint8_t* src, int srcStride, int w, int h, Image420& dst);

/// Packed RGB (3 байта/пиксель, строка srcStride байт) -> 4:2:0.
void rgbTo420(const uint8_t* src, int srcStride, int w, int h, Image420& dst);

} // namespace argus::yuv