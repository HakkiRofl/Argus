#pragma once
// Базовая 2D-математика и общие типы Argus.
// Ничего не тянем из сторонних библиотек: типы трекинга/детекций должны
// жить в стабильно ABI-ядре, чтобы модули можно было менять независимо.

#include <cstdint>
#include <cmath>
#include <string>

namespace argus {

// Уникальный идентификатор камеры: "usb:0", "synthetic:demo", "http://ip:81/stream"
using CameraId = std::string;

struct Vec2f {
    float x = 0.f;
    float y = 0.f;
};
inline Vec2f operator+(Vec2f a, Vec2f b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2f operator-(Vec2f a, Vec2f b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2f operator*(Vec2f a, float s) { return {a.x * s, a.y * s}; }

struct Rect2f {
    float x = 0.f;  // левый край
    float y = 0.f;  // верхний край
    float w = 0.f;
    float h = 0.f;

    [[nodiscard]] float left()   const { return x; }
    [[nodiscard]] float top()    const { return y; }
    [[nodiscard]] float right()  const { return x + w; }
    [[nodiscard]] float bottom() const { return y + h; }
    [[nodiscard]] Vec2f center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    [[nodiscard]] float area()   const { return w * h; }

    /// Прямоугольник, расширенный на множитель от центра (1.2 = +20%).
    [[nodiscard]] Rect2f inflate(float factor) const {
        const float dw = w * (factor - 1.f) * 0.5f;
        const float dh = h * (factor - 1.f) * 0.5f;
        return {x - dw, y - dh, w + dw * 2.f, h + dh * 2.f};
    }
};

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
inline float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}
inline Vec2f lerp(Vec2f a, Vec2f b, float t) {
    return {lerpf(a.x, b.x, t), lerpf(a.y, b.y, t)};
}
inline Rect2f lerp(Rect2f a, Rect2f b, float t) {
    return {lerpf(a.x, b.x, t), lerpf(a.y, b.y, t),
            lerpf(a.w, b.w, t), lerpf(a.h, b.h, t)};
}

/// Пересечение по площади (IoU) — основа ассоциации треков.
inline float intersectionArea(Rect2f a, Rect2f b) {
    const float x0 = a.x > b.x ? a.x : b.x;
    const float y0 = a.y > b.y ? a.y : b.y;
    const float x1 = a.right()  < b.right()  ? a.right()  : b.right();
    const float y1 = a.bottom() < b.bottom() ? a.bottom() : b.bottom();
    if (x1 <= x0 || y1 <= y0) return 0.f;
    return (x1 - x0) * (y1 - y0);
}

inline float iou(Rect2f a, Rect2f b) {
    const float inter = intersectionArea(a, b);
    const float uni = a.area() + b.area() - inter;
    return uni > 0.f ? inter / uni : 0.f;
}

/// Прямоугольник вписан в другой, сохраняя аспект (letterbox-fit).
inline Rect2f fitRectInto(Vec2f srcSize, Rect2f dst) {
    if (srcSize.x <= 0.f || srcSize.y <= 0.f) return {};
    const float sx = dst.w / srcSize.x;
    const float sy = dst.h / srcSize.y;
    const float s = sx < sy ? sx : sy;
    const float w = srcSize.x * s;
    const float h = srcSize.y * s;
    return {dst.x + (dst.w - w) * 0.5f, dst.y + (dst.h - h) * 0.5f, w, h};
}

} // namespace argus