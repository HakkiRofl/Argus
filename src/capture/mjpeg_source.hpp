#pragma once
// Источник кадров из MJPEG-потока по HTTP (multipart/x-mixed-replace).
// Это «универсальный» формат: ESP32-CAM (см. esp32_cam/), IP-камеры,
// ffmpeg-трансляции и т.п. Камера определяется по URL и не требует драйверов.

#include <atomic>
#include <string>
#include <thread>

#include "sentinel/i_camera_source.hpp"

namespace argus {

class MjpegSource final : public ICameraSource {
public:
    explicit MjpegSource(SourceConfig cfg);
    ~MjpegSource() override;

    void start(IFrameSink& sink) override;
    void stop() override;
    [[nodiscard]] bool isRunning() const override;
    [[nodiscard]] std::string statusLine() const override;
    [[nodiscard]] const SourceConfig& config() const override { return cfg_; }

private:
    void run();

    SourceConfig cfg_;
    std::string host_;
    int port_ = 80;
    std::string path_;
    IFrameSink* sink_ = nullptr;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<float> fps_{0.f};
    std::atomic<int> reconnects_{0};
    uint64_t seq_ = 0;
};

} // namespace argus