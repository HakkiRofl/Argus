#pragma once
// USB-камеры через Media Foundation (Windows Vista+). Предпочитаем MJPEG:
// кадр проходит систему без перекодирования (как у ESP32-CAM).
// На других платформах источник не собирается — используйте HttpMjpeg.

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sentinel/i_camera_source.hpp"

namespace argus {

struct UsbCameraInfo {
    int index = 0;
    std::string name;         ///< friendly name устройства
    std::string symbolicLink; ///< стабильный идентификатор Windows
};

/// Список подключённых USB-камер (для --list-cameras и автообнаружения).
[[nodiscard]] std::vector<UsbCameraInfo> listUsbCameras();

class MfCameraSource final : public ICameraSource {
public:
    explicit MfCameraSource(SourceConfig cfg);
    ~MfCameraSource() override;

    void start(IFrameSink& sink) override;
    void stop() override;
    [[nodiscard]] bool isRunning() const override;
    [[nodiscard]] std::string statusLine() const override;
    [[nodiscard]] const SourceConfig& config() const override { return cfg_; }

private:
    void run();

    SourceConfig cfg_;
    IFrameSink* sink_ = nullptr;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<float> fps_{0.f};
    mutable std::mutex statusMutex_{};  ///< обновляется даже из const-статуса
    std::string lastError_;
    uint64_t seq_ = 0;
};

} // namespace argus