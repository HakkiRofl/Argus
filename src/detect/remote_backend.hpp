#pragma once
// Сетевой детектор: POST /v1/detect (см. Docs/PROTOCOL.md) на Python-сервер
// с YOLO (python/inference_server). Отправляем НЕ весь кадр, а уменьшенный
// JPEG (~480px) — требование ТЗ по экономии сети (Radmin VPN).

#include "sentinel/config.hpp"
#include "sentinel/i_detector_backend.hpp"

namespace argus {

class RemoteBackend final : public IDetectorBackend {
public:
    explicit RemoteBackend(DetectorConfig cfg);

    [[nodiscard]] std::string name() const override { return "remote:" + cfg_.serverUrl; }
    [[nodiscard]] DetectResult detect(const Frame& frame) override;

    /// Проверка /v1/health (используется при старте и из панели).
    [[nodiscard]] bool health(std::string& note) const;

private:
    [[nodiscard]] std::string host() const;
    [[nodiscard]] int port() const;
    [[nodiscard]] std::string path() const;

    DetectorConfig cfg_;
};

} // namespace argus