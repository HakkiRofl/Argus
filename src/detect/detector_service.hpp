#pragma once
// DetectorService — несущая конструкция модуля распознавания:
// один поток на камеру, in-flight <= 1 запрос (нет очередей в сеть),
// результаты публикуются в per-camera Mailbox для трекера (главный поток).

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sentinel/config.hpp"
#include "sentinel/detection.hpp"
#include "sentinel/i_detector_backend.hpp"
#include "util/mailbox.hpp"

namespace argus {

class CameraManager;

/// Детекции по одному кадру, привязанные ко времени кадра.
struct DetectionSet {
    CameraId camera;
    uint64_t frameSeq = 0;
    double frameTs = 0;
    DetectResult result;
};

class DetectorService {
public:
    explicit DetectorService(DetectorConfig cfg);
    ~DetectorService();

    /// Запустить воркеры по камерам менеджера и бэкенд.
    void start(std::unique_ptr<IDetectorBackend> backend, CameraManager& cams);
    /// Дать воркер добавленной на лету камере (панель/discovery).
    void addCamera(const CameraId& cam);
    void stop();

    /// Результаты для потребления трекером (главный поток).
    [[nodiscard]] Mailbox<DetectionSet>* results(const CameraId& id);

    [[nodiscard]] std::string backendName() const { return backend_ ? backend_->name() : "none"; }

    // Статус для HUD/панели
    [[nodiscard]] double lastLatencyMs() const { return lastLatencyMs_.load(); }
    [[nodiscard]] double lastOkAgeSec() const;
    [[nodiscard]] std::string lastError() const;

private:
    void workerLoop(const CameraId cam,
                    std::shared_ptr<Mailbox<Frame>> frames);

    DetectorConfig cfg_;
    std::unique_ptr<IDetectorBackend> backend_;
    CameraManager* manager_ = nullptr;
    struct Worker {
        CameraId cam;
        std::thread thread;
        std::shared_ptr<Mailbox<Frame>> frames;  ///< держит mailbox живым
    };
    std::vector<Worker> workers_;
    std::map<CameraId, std::unique_ptr<Mailbox<DetectionSet>>> results_;
    std::atomic<bool> stop_{false};
    std::atomic<double> lastLatencyMs_{0};
    std::atomic<double> lastOkTs_{0};
    std::atomic<double> lastErrTs_{0};
    mutable std::mutex errMutex_;      // lastError_
    mutable std::mutex controlMutex_;  // start/stop/addCamera: manager_, backend_,
    // cameraIds_, workers_
    mutable std::mutex resultsMutex_;  // results_ (map read/write)
    std::string lastError_;
};

} // namespace argus