#pragma once
// Кривые и пружины для анимаций наведения. Чистые функции — легко тестировать.

#include "sentinel/types.hpp"

namespace argus::anim {

/// smoothstep: S-кривая, приятна для «догоняющих» переходов.
inline float smoothstep(float t) {
    t = clampf(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline float easeOutCubic(float t) {
    t = clampf(t, 0.f, 1.f);
    const float u = 1.f - t;
    return 1.f - u * u * u;
}

inline float easeInCubic(float t) {
    t = clampf(t, 0.f, 1.f);
    return t * t * t;
}

inline float easeInOutCubic(float t) {
    t = clampf(t, 0.f, 1.f);
    return t < 0.5f ? 4.f * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) * 0.5f;
}

/// Лёгкий «перелёт» и возврат — для bracket-а захвата.
inline float easeOutBack(float t) {
    constexpr float c1 = 1.70158f;
    constexpr float c3 = c1 + 1.f;
    t = clampf(t, 0.f, 1.f);
    const float u = t - 1.f;
    return 1.f + c3 * u * u * u + c1 * u * u;
}

/// Критически задемпфированная пружина скаляра (точное решение ОДУ).
/// x, v — состояние; цель — target; tau — постоянная времени (сек).
/// δ'' + 2ωδ' + ω²δ = 0, где δ = x − target, ω = 1/tau:
///   δ(t) = (δ0 + (v0 + ωδ0)·t)·e^(−ωt)
/// Никогда не осциллирует: идеально для «мушки», следящей за человеком.
inline float springStep(float x, float& v, float target, float tau, float dt) {
    const float w = 1.f / (tau > 1e-5f ? tau : 1e-5f);
    const float e = static_cast<float>(std::exp(-static_cast<double>(w) * dt));
    const float d0 = x - target;
    const float b = v + w * d0;
    const float d1 = (d0 + b * dt) * e;
    v = (b - w * (d0 + b * dt)) * e;
    return target + d1;
}

inline Vec2f springStepVec(Vec2f x, Vec2f& v, Vec2f target, float tau, float dt) {
    return {springStep(x.x, v.x, target.x, tau, dt),
            springStep(x.y, v.y, target.y, tau, dt)};
}

} // namespace argus::anim