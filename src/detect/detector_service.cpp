#include "detect/detector_service.hpp"

#include <chrono>

#include "capture/camera_manager.hpp"
#include "util/log.hpp"
#include "util/time.hpp"

namespace argus {

DetectorService::DetectorService(DetectorConfig cfg) : cfg_(std::move(cfg)) {}

DetectorService::~DetectorService() { stop(); }

void DetectorService::start(std::unique_ptr<IDetectorBackend> backend, CameraManager& cams) {
    std::lock_guard<std::mutex> controlLock(controlMutex_);
    backend_ = std::move(backend);
    manager_ = &cams;
    stop_ = false;
    for (const CameraId& id : cams.ids()) {
        auto frames = cams.detectMailbox(id);
        if (!frames) continue;
        {
            std::lock_guard<std::mutex> resultsLock(resultsMutex_);
            results_[id] = std::make_unique<Mailbox<DetectionSet>>();
        }
        Worker w;
        w.cam = id;
        w.frames = frames;
        w.thread = std::thread(&DetectorService::workerLoop, this, id, frames);
        workers_.push_back(std::move(w));
    }
    ARGUS_LOG_INFO("detector[%s]: started, %zu camera worker(s)",
                   backendName().c_str(), workers_.size());
}


void DetectorService::addCamera(const CameraId& cam) {
    std::lock_guard<std::mutex> controlLock(controlMutex_);
    if (stop_ || !manager_ || !backend_) return;
    for (const Worker& w : workers_) {
        if (w.cam == cam) return;
    }
    auto frames = manager_->detectMailbox(cam);
    if (!frames) return;
    {
        std::lock_guard<std::mutex> resultsLock(resultsMutex_);
        results_[cam] = std::make_unique<Mailbox<DetectionSet>>();
    }
    Worker w;
    w.cam = cam;
    w.frames = frames;
    w.thread = std::thread(&DetectorService::workerLoop, this, cam, frames);
    workers_.push_back(std::move(w));
    ARGUS_LOG_INFO("detector: воркер добавлен для [%s]", cam.c_str());
}

void DetectorService::stop() {
    std::lock_guard<std::mutex> controlLock(controlMutex_);
    stop_ = true;

    // 1) Будим воркеры по results-mailbox (на случай, если они в push).
    {
        std::lock_guard<std::mutex> resultsLock(resultsMutex_);
        for (auto& [id, box] : results_) box->close();
    }
    // 2) Будим воркеры в waitNewest по frame-mailbox.
    //    КРИТИЧНО: делаем через свой shared_ptr, а не через manager_->lane(id),
    //    потому что камеру могли уже удалить (lane == nullptr), а воркер
    //    всё ещё висит на её mailbox.
    for (auto& w : workers_) {
        if (w.frames) w.frames->close();
    }
    // 3) Join — теперь гарантированно конечен.
    for (auto& w : workers_) {
        if (w.thread.joinable()) w.thread.join();
    }
    // 4) Возвращаем frame-mailbox в рабочее состояние — если Lane ещё
    //    жив (камеру не удалили), следующий DetectorService его подхватит.
    //    Для удалённых камер reopen безвреден: mailbox уже осиротел и
    //    уничтожится вместе с нашим shared_ptr ниже.
    for (auto& w : workers_) {
        if (w.frames) w.frames->reopen();
    }
    workers_.clear();
    backend_.reset();
    manager_ = nullptr;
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

void DetectorService::workerLoop(const CameraId cam,
                                     std::shared_ptr<Mailbox<Frame>> frames) {
    const double minInterval = cfg_.maxFps > 0 ? 1.0 / cfg_.maxFps : 0.0;
    double nextAllowed = 0.0;

    while (!stop_) {
        auto frame = frames->waitNewest();
        if (!frame) break;                 // mailbox закрыт → выходим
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