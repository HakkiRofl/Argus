#pragma once
// Демо-источник: рисует синтетическую сцену (synthetic_scene) в YUV,
// кодирует JPEG и отдаёт кадры как обычная MJPEG-камера.
// Позволяет проверить ВСЮ систему (трекинг, анимации, стену людей) без камер.

#include <atomic>
#include <thread>

#include "sentinel/i_camera_source.hpp"

namespace argus::synth {
class Scene;
}

namespace argus {

class SyntheticSource final : public ICameraSource {
public:
    explicit SyntheticSource(SourceConfig cfg);
    ~SyntheticSource() override;

    void start(IFrameSink& sink) override;
    void stop() override;
    [[nodiscard]] bool isRunning() const override;
    [[nodiscard]] std::string statusLine() const override;
    [[nodiscard]] const SourceConfig& config() const override { return cfg_; }

private:
    void run();

    SourceConfig cfg_;
    std::unique_ptr<synth::Scene> scene_;
    IFrameSink* sink_ = nullptr;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<float> fps_{0.f};
    uint64_t seq_ = 0;
};

} // namespace argus