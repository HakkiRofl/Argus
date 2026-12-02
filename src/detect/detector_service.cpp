#include "detect/detector_service.hpp"

#include <chrono>

#include "capture/camera_manager.hpp"
#include "util/log.hpp"
#include "util/time.hpp"

namespace argus {

DetectorService::DetectorService(DetectorConfig cfg) : cfg_(std::move(cfg)) {}

DetectorService::~DetectorService() { stop(); }

void DetectorService::start(std::unique_ptr<IDetectorBackend> backend, CameraManager& cams) {
    backend_ = std::move(backend);
    manager_ = &cams;
    stop_ = false;
    for (const CameraId& id : cams.ids()) {
        results_[id] = std::make_unique<Mailbox<DetectionSet>>();
        cameraIds_.push_back(id);
        workers_.emplace_back(&DetectorService::workerLoop, this, id, std::ref(cams));
    }
    ARGUS_LOG_INFO("detector[%s]: started, %zu camera worker(s)",
                   backendName().c_str(), cameraIds_.size());
}


void DetectorService::addCamera(const CameraId& cam) {
    std::lock_guard<std::mutex> controlLock(controlMutex_);
    if (stop_ || !manager_ || !backend_) return;
    {
        std::lock_guard<std::mutex> resultsLock(resultsMutex_);
        if (results_.count(cam) != 0) return;
        results_[cam] = std::make_unique<Mailbox<DetectionSet>>();
    }
    cameraIds_.push_back(cam);
    workers_.emplace_back(&DetectorService::workerLoop, this, cam, std::ref(*manager_));
    ARGUS_LOG_INFO("detector: воркер добавлен для [%s]", cam.c_str());
}

void DetectorService::stop() {
    std::lock_guard<std::mutex> controlLock(controlMutex_);
    stop_ = true;
    // Разбудить воркеры (ждут в waitNewest): закрываем detect-mailbox каждой камеры.
    if (manager_) {
        for (const CameraId& id : cameraIds_) {
            if (auto* lane = manager_->lane(id)) lane->detect.close();
        }
    }
    {
        std::lock_guard<std::mutex> resultsLock(resultsMutex_);
        for (auto& [id, box] : results_) box->close();
    }
    for (auto& w : workers_) {
        if (w.joinable()) w.join();
    }
    workers_.clear();
    // Detect-mailbox'и камер переживают сервис: переоткрываем.
    if (manager_) {
        for (const CameraId& id : cameraIds_) {
            if (auto* lane = manager_->lane(id)) lane->detect.reopen();
        }
    }
    backend_.reset();
    manager_ = nullptr;
    cameraIds_.clear();
    ARGUS_LOG_INFO("detector: stopped");
}

Mailbox<DetectionSet>* DetectorService::results(const CameraId& id) {
    std::lock_guard<std::mutex> lock(resultsMutex_);
    auto it = results_.find(id);
    return it == results_.end() ? nullptr : it->second.get();
}

double DetectorService::lastOkAgeSec() const {
    const double ts = lastOkTs_.load();
    return ts > 0 ? nowSec() - ts : -1.0;
}

std::string DetectorService::lastError() const {
    std::lock_guard<std::mutex> lock(errMutex_);
    return lastError_;
}

void DetectorService::workerLoop(const CameraId cam, CameraManager& cams) {
    const double minInterval = cfg_.maxFps > 0 ? 1.0 / cfg_.maxFps : 0.0;
    double nextAllowed = 0.0;

    while (!stop_) {
        CameraManager::Lane* lane = cams.lane(cam);
        if (!lane) break;
        auto frame = lane->detect.waitNewest();
        if (!frame) break;  // mailbox закрыт
        if (stop_) break;

        const double t0 = nowSec();
        DetectResult r = backend_->detect(*frame);
        const double t1 = nowSec();

        if (r.ok) {
            lastOkTs_.store(t1);
            lastLatencyMs_.store((t1 - t0) * 1000.0);
            std::lock_guard<std::mutex> lock(errMutex_);
            lastError_.clear();
        } else {
            lastErrTs_.store(t1);
            std::lock_guard<std::mutex> lock(errMutex_);
            if (lastError_ != r.error) {
                lastError_ = r.error;
                ARGUS_LOG_WARN("detector[%s]: %s", cam.c_str(), r.error.c_str());
            }
        }

        DetectionSet set;
        set.camera = cam;
        set.frameSeq = frame->seq;
        set.frameTs = frame->ts;
        set.result = std::move(r);
        Mailbox<DetectionSet>* box = nullptr;
        {
            std::lock_guard<std::mutex> lock(resultsMutex_);
            auto it = results_.find(cam);
            if (it != results_.end()) box = it->second.get();
        }
        if (box) box->push(std::move(set));

        // Ограничение частоты запросов к серверу (берегём сеть).
        if (minInterval > 0.0) {
            nextAllowed += minInterval;
            const double now = nowSec();
            if (nextAllowed > now) {
                std::this_thread::sleep_for(
                    std::chrono::duration<double>(nextAllowed - now));
            }
        }
    }
    ARGUS_LOG_INFO("detector worker[%s]: exit", cam.c_str());
}

} // namespace argus