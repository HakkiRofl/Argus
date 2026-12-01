#pragma once
// Стаб-детектор: «детекции» без сервера и без модели.
//   * синтетические камеры — точные рамки людей из synth::Scene (retикли
//     идеально лягут на нарисованных людей);
//   * прочие камеры — формульные «блуждающие» цели (демо канала данных).
// Нужен для автономной разработки/тестов UI и трекинга (ADR-007).

#include <map>
#include <string>

#include "sentinel/i_detector_backend.hpp"

namespace argus {

class StubBackend final : public IDetectorBackend {
public:
    /// synthSeeds — сид сцены для каждой синтетической камеры (из config).
    explicit StubBackend(std::map<CameraId, int> synthSeeds);

    [[nodiscard]] std::string name() const override { return "stub"; }
    [[nodiscard]] DetectResult detect(const Frame& frame) override;

private:
    std::map<CameraId, int> synthSeeds_;
};

} // namespace argus