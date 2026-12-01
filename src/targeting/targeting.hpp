#pragma once
// Targeting («режиссёр наведения»): превращает треки в анимационные состояния.
//   * Acquiring — рамка «захватывается»: brackets сходятся, alpha нарастает;
//   * Locked    — цель ведётся: пружинное следование, «дыхание» ретикла, хвост;
//   * Lost      — цель потеряна: расхождение brackets, затухание.
// Главная цель (primary) выбирается по близости к центру кадра + площадь,
// либо вручную кликом (держится manualHoldSec).

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "sentinel/config.hpp"
#include "sentinel/detection.hpp"
#include "util/easing.hpp"

namespace argus {

enum class TargetPhase : int { Acquiring = 0, Locked = 1, Lost = 2 };

struct TargetAnim {
    uint64_t trackId = 0;
    Rect2f box{};         ///< рамка в пикселях исходного кадра камеры
    Rect2f springBox{};   ///< пружинная (визуальная) рамка
    Rect2f springVel{};   ///< состояние пружин x/y/w/h (критич. демпфирование)
    TargetPhase phase = TargetPhase::Acquiring;
    double phaseT = 0.0;
    float alpha = 0.f;
    float conf = 0.f;
    double bornTs = 0.0;
    bool primary = false;
    std::deque<Vec2f> trail;
};

class Targeting {
public:
    explicit Targeting(TargetingConfig cfg);

    void setConfig(const TargetingConfig& cfg) { cfg_ = cfg; }

    /// Обновить анимационные состояния камеры (главный поток).
    void update(const CameraId& cam, double now, double dt,
                const std::vector<Track>& tracks, Vec2f frameSize);

    /// Ручной выбор цели (клик по человеку). id=0 — сброс.
    void manualPick(const CameraId& cam, uint64_t trackId, double now);

    /// Снимок анимаций камеры (пустой, если камеры нет).
    [[nodiscard]] std::vector<TargetAnim> anims(const CameraId& cam) const;

    /// Идентификатор трека главной цели камеры (0 = нет).
    [[nodiscard]] uint64_t primaryTrack(const CameraId& cam) const;

    /// Трек под точкой (в координатах кадра камеры), 0 если мимо.
    [[nodiscard]] uint64_t pickTrackAt(const CameraId& cam, Vec2f framePos) const;

    void removeCamera(const CameraId& cam);

private:
    struct CamState {
        std::vector<TargetAnim> anims;
        uint64_t primary = 0;
        double primarySince = 0.0;
        uint64_t manualTrack = 0;
        double manualUntil = 0.0;
    };

    TargetingConfig cfg_;
    mutable std::map<CameraId, CamState> cams_;
};

} // namespace argus